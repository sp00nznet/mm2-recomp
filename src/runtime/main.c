/*
 * Micro Machines 2: Special Edition recomp - the host.
 *
 * The game's lifted code runs on pcrecomp's DOS/4GW host (runtime/dos32),
 * which answers DOS, DPMI, the BIOS, the VGA, the timer, the keyboard and
 * MSCDEX. This file is the window around it (pcrecomp's presenter,
 * runtime/present: F12 scaling, F11 fullscreen, F10 settings, the pad), the
 * frame dos32 composes, the keys into it, the disc and its music, and the
 * switches test runs use.
 *
 * The game's drive C: is a data folder (default `data`) with MM2 in it as the
 * CD's installer lays it out, copied from `game\mm2` (tools/unpack.py) the
 * first time; D: is the disc's files, `game\cd`, read-only. The disc's CUE
 * and BINs in `game` are its CD audio (pcrecomp's runtime/cdda).
 *
 * The game drives a Sound Blaster itself (Karl Morton's library): pcrecomp's
 * sb.c is the card.
 *
 *   mm2 [--game DIR] [--data DIR] [--cd DIR] [--args A] [--headless]
 *          [--seconds S] [--watchdog S] [--shot S FILE]... [--keys "S:key,..."]
 *          [--mailbox FILE] [--log] [--mute] [--wav FILE]
 *          [--scale MODE] [--look natural|vivid] [--fullscreen] [--windowed] [--classic] [--gdi] [--no-pad]
 *
 * --keys presses a key at S seconds of guest time: enter space esc up down
 * left right ctrl alt shift tab f1..f10, 0..9, a..z; key+S holds it S seconds,
 * +key presses it and leaves it down, -key lets it up. --watchdog ends the process S seconds after its
 * start, whatever the game is doing.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "dos32.h"
#include "audio.h"
#include "cdda.h"
#include "sb.h"
#include "present/present.h"

extern const uint32_t recomp_image_base, recomp_image_size, recomp_image_stack, recomp_entry_va;
extern const uint8_t recomp_image[];

static dos32_config cfg;
static int headless, mute;
static const char* wav;
static double seconds;
static volatile LONG exit_code;

/* ---- test runs ------------------------------------------------------------ */

typedef struct { double at; char what[MAX_PATH]; } due_t;
static due_t shots[256], keys[1024];
static int nshots, nkeys, ishot, ikey, held_key, mouse_x, mouse_y;   /* held_key -1: the mouse button */
static double release_at;

/* The picture, taken on the game's thread at each retrace: a page that is done. Read from another
 * thread at any time (dos32_frame), a mode X page is seen while its planes are being swapped. */
#define PIC_W 400
#define PIC_H 600
static CRITICAL_SECTION pic_lock;
static uint32_t pic[PIC_W * PIC_H];
static int pic_w = 320, pic_h = 200, pic_ok;
static void take_picture(void) {
    int w, h;
    EnterCriticalSection(&pic_lock);
    if (dos32_frame(pic, PIC_W, PIC_H, &w, &h)) { pic_w = w; pic_h = h; pic_ok = 1; }
    LeaveCriticalSection(&pic_lock);
}


static int key_code(const char* k) {
    static const struct { const char* n; int sc; } t[] = {
        {"enter",0x1C},{"space",0x39},{"esc",0x01},{"up",0xE048},{"down",0xE050},
        {"left",0xE04B},{"right",0xE04D},{"ctrl",0x1D},{"alt",0x38},{"shift",0x2A},
        {"tab",0x0F},{"y",0x15},{"n",0x31},{"f1",0x3B},{"f2",0x3C},{"f3",0x3D},{"f4",0x3E},
        {"f5",0x3F},{"f6",0x40},{"f7",0x41},{"f8",0x42},{"f9",0x43},{"f10",0x44}};
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) if (!_stricmp(k, t[i].n)) return t[i].sc;
    if (k[0] == '0' && k[1] == 'x') return (int)strtol(k, NULL, 16);   /* a raw scancode */
    if (k[0] >= '1' && k[0] <= '9' && !k[1]) return 0x02 + (k[0] - '1');
    if (k[0] == '0' && !k[1]) return 0x0B;
    if (k[0] && !k[1]) {
        static const char row[] = "qwertyuiop\0\0\0\0asdfghjkl\0\0\0\0\0zxcvbnm";
        const char* p = memchr(row, k[0] | 0x20, sizeof row);
        if (p) return 0x10 + (int)(p - row);
    }
    return 0;
}

static void write_bmp(const char* path) {
    int w, h;
    static uint32_t frame[PIC_W * PIC_H];
    if (!pic_ok) { printf("[shot] no graphics mode yet (mode %02X)\n", dos32_video_mode()); return; }
    EnterCriticalSection(&pic_lock);
    memcpy(frame, pic, sizeof frame); w = pic_w; h = pic_h;
    LeaveCriticalSection(&pic_lock);
    FILE* f = fopen(path, "wb");
    if (!f) return;
    uint32_t stride = ((uint32_t)w * 3 + 3) & ~3u, size = stride * h;
    BITMAPINFOHEADER bh = { sizeof bh, w, h, 1, 24, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bh + size, 0, 0, sizeof fh + sizeof bh };
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bh, sizeof bh, 1, f);
    uint8_t* row = calloc(1, stride);
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) {
            uint32_t p = frame[y * w + x];
            row[x * 3] = (uint8_t)p; row[x * 3 + 1] = (uint8_t)(p >> 8); row[x * 3 + 2] = (uint8_t)(p >> 16);
        }
        fwrite(row, stride, 1, f);
    }
    free(row);
    fclose(f);
    printf("[shot] %dx%d mode %02X -> %s\n", w, h, dos32_video_mode(), path);
}

/* Test runs: what is due, on a thread of its own (the game waits for long stretches without
 * touching the retrace, so nothing it does can be the clock). */
static LARGE_INTEGER qpf, qp0;
static double now_s(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - qp0.QuadPart) / qpf.QuadPart;
}

/* --mailbox FILE: lines dropped into FILE while the game runs are done as they
 * arrive, 0.4 s apart: a key or mouse action as in --keys, `shot PATH`,
 * `burst N DT PREFIX`, `where` (the lifted function running and the code
 * addresses on the guest stack), `peek ADDR N`, `dump FILE`, `follow N` (drive
 * round the track after car N), `vga` or `quit`. The file is
 * deleted when read. Drives a headless run step by step. */
static char mailbox[MAX_PATH];
static int follow;                    /* the car whose trail to drive in, below */
static void read_mailbox(double t) {
    char line[MAX_PATH], mine[MAX_PATH + 4];
    snprintf(mine, sizeof mine, "%s.in", mailbox);   /* taken by renaming it: the next one can't be lost */
    if (!MoveFileExA(mailbox, mine, MOVEFILE_REPLACE_EXISTING)) return;
    FILE* f = fopen(mine, "r");
    if (!f) return;
    double at = t;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "shot ", 5)) write_bmp(line + 5);
        else if (!strncmp(line, "burst ", 6)) {   /* burst N DT PREFIX: N shots DT s apart, PREFIX00.bmp.. */
            int n; double dt; char pre[MAX_PATH];
            if (sscanf(line + 6, "%d %lf %259s", &n, &dt, pre) == 3)
                for (int k = 0; k < n && nshots < 256; k++, nshots++) {
                    shots[nshots].at = t + k * dt;
                    snprintf(shots[nshots].what, MAX_PATH, "%s%02d.bmp", pre, k);
                }
        }
        else if (!strcmp(line, "quit")) dos32_quit = 1;
        else if (sscanf(line, "follow %d", &follow) == 1) { dos32_key(0x10, follow > 0); follow = follow < 0 || follow > 3 ? 0 : follow; }
        else if (!strcmp(line, "vga")) dos32_vga_dump();
        else if (!strncmp(line, "dump ", 5)) {   /* dump FILE: the program's image and data as they are now */
            FILE* d = fopen(line + 5, "wb");
            if (d) { fwrite(dos32_mem(recomp_image_base), 1, recomp_image_size, d); fclose(d); printf("[dump] %.3fs %s\n", now_s(), line + 5); }
        }
        else if (!strncmp(line, "peek ", 5)) {   /* peek ADDR N: N guest dwords */
            unsigned a = 0, n = 1;
            sscanf(line + 5, "%x %u", &a, &n);
            printf("[peek] %.3fs %08X:", now_s(), a);
            for (unsigned k = 0; k < n && k < 64; k++) printf(" %08X", *(uint32_t*)dos32_mem(a + 4 * k));
            printf("\n");
        }
        else if (!strcmp(line, "where")) {   /* the lifted function running, and code addresses on the stack */
            extern uint32_t g_cur_func, g_esp;
            printf("[where] in 0x%08X, esp 0x%08X:", g_cur_func, g_esp);
            for (int k = 0; k < 64; k++) {
                uint32_t v = *(uint32_t*)dos32_mem(g_esp + 4 * k);
                if (v >= recomp_image_base && v < recomp_image_base + 0x6DA72) printf(" %08X", v);
            }
            printf("\n");
        }
        else if (line[0] && nkeys < 1024) {
            keys[nkeys].at = at;
            strcpy(keys[nkeys++].what, line);
            at += 0.4;
        }
    }
    fclose(f);
    remove(mine);
}

/* `follow N`: drives player one round the track, with the keys (Q, O, P), in the trail of car N
 * (1-3, an opponent; 0 stops). The game keeps its cars in tables of words, one entry a car. */
#define CAR_X(n) (*(int16_t*)dos32_mem(0x470DC5 + 2 * (n)))
#define CAR_Y(n) (*(int16_t*)dos32_mem(0x470DD7 + 2 * (n)))
#define CAR_ANGLE(n) (*(uint16_t*)dos32_mem(0x470E0D + 2 * (n)))   /* 0-1023 clockwise, 0 is up */
static void drive(double t) {
    static int trail[8192][2], n, at, steer;
    static double said;
    if (!follow) {                                   /* stopped: let go of the keys, forget the trail */
        if (steer) dos32_key(steer > 0 ? 0x19 : 0x18, 0);
        steer = n = at = 0;
        return;
    }
    int x = CAR_X(follow), y = CAR_Y(follow), px = CAR_X(0), py = CAR_Y(0), want = 0;
    if (n < 8192 && (!n || abs(x - trail[n - 1][0]) + abs(y - trail[n - 1][1]) >= 8)) { trail[n][0] = x; trail[n++][1] = y; }
    int best = at, bd = 1 << 30;                     /* the nearest point of the trail, from here on */
    for (int i = at; i < n && i < at + 60; i++) {
        int dx = trail[i][0] - px, dy = trail[i][1] - py;
        if (dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = i; }
    }
    at = best;
    int k = at + 4 < n ? at + 4 : n - 1, dx = trail[k][0] - px, dy = trail[k][1] - py;
    if (dx * dx + dy * dy > 100) {
        int a = (int)(atan2(dx, -dy) * 512 / 3.14159265) - CAR_ANGLE(0);
        a = ((a + 512) & 1023) - 512;
        want = a > 40 ? 1 : a < -40 ? -1 : 0;
    }
    if (want != steer) {
        if (steer) dos32_key(steer > 0 ? 0x19 : 0x18, 0);
        if (want) dos32_key(want > 0 ? 0x19 : 0x18, 1);
        steer = want;
    }
    if (t - said >= 1) {
        said = t;
        printf("[drive] %.1fs player %d,%d angle %d; trail %d of %d, %d away\n", t, px, py, CAR_ANGLE(0), at, n, (int)sqrt(bd));
    }
}

static void script_step(void) {
    double t = now_s();
    drive(t);
    static int tick;
    if (mailbox[0] && ++tick % 40 == 0) read_mailbox(t);
    while (ishot < nshots && t >= shots[ishot].at) write_bmp(shots[ishot++].what);
    if (held_key && t >= release_at) {
        if (held_key < 0) dos32_mouse(mouse_x, mouse_y, 0); else dos32_key(held_key, 0);
        held_key = 0;
    }
    while (!held_key && ikey < nkeys && t >= keys[ikey].at) {
        if (keys[ikey].what[0] == '+' || keys[ikey].what[0] == '-') {   /* +key goes down and stays, -key comes up */
            int sc = key_code(keys[ikey].what + 1);
            printf("[keys] %.1fs %s\n", t, keys[ikey].what);
            if (sc) dos32_key(sc, keys[ikey].what[0] == '+');
            ikey++;
            continue;
        }
        char* hold = strchr(keys[ikey].what, '+');   /* key+S: hold it S seconds */
        double dur = hold ? (*hold = 0, atof(hold + 1)) : 0.15;
        int mx, my;
        const char* w = keys[ikey].what;
        if (sscanf(w, "click@%d;%d", &mx, &my) == 2 || sscanf(w, "rclick@%d;%d", &mx, &my) == 2 ||
            sscanf(w, "move@%d;%d", &mx, &my) == 2) {
            int click = w[0] == 'c' ? 1 : w[0] == 'r' ? 2 : 0;   /* screen pixels of the 320x200 frame */
            printf("[keys] %.1fs %s\n", t, keys[ikey].what);
            ikey++;
            dos32_mouse(mx, my, click);
            if (click) { held_key = -1; release_at = t + dur; mouse_x = mx; mouse_y = my; }
            continue;
        }
        int sc = key_code(keys[ikey].what);
        printf("[keys] %.1fs %s\n", t, keys[ikey].what);
        ikey++;
        if (sc) { dos32_key(sc, 1); held_key = sc; release_at = t + dur; }
    }
    if (seconds > 0 && t >= seconds) { printf("[mm2] %.0f s: done\n", seconds); dos32_quit = 1; }
}

static DWORD WINAPI script_thread(LPVOID p) {
    (void)p;
    for (;;) { script_step(); Sleep(5); }
}

static int parse_due(const char* s, due_t* d, int n, int max) {
    while (s && *s && n < max) {
        char* end;
        d[n].at = strtod(s, &end);
        if (*end != ':') break;
        s = end + 1;
        int k = 0;
        while (*s && *s != ',' && k < MAX_PATH - 1) d[n].what[k++] = *s++;
        d[n].what[k] = 0;
        n++;
        if (*s == ',') s++;
    }
    return n;
}

static void mm_mute(int on) { audio_master(on ? 0 : 127); }

/* ---- the window: pcrecomp's presenter --------------------------------------- */

static int mm_frame(present_frame* f) {
    static uint32_t shown[PIC_W * PIC_H];   /* the presenter draws from it after we return */
    EnterCriticalSection(&pic_lock);
    memcpy(shown, pic, sizeof shown);
    int w = pic_w, h = pic_h;
    LeaveCriticalSection(&pic_lock);
    memset(f, 0, sizeof *f);
    f->px = shown; f->w = w; f->h = h; f->bpp = 32;
    f->aspect_w = w; f->aspect_h = h;    /* 320x240's timing: square pixels, at every size the game has */
    return 1;
}

/* The pad (pcrecomp's mapper, controller.ini beside the exe). */
/* Player 1's keys. Stick and d-pad left/right are O/P in a race and also what the menus' arrows need,
   so the d-pad drives the menus and the stick steers. */
#define PAD_KEYS "; Micro Machines 2's Xbox controller (pcrecomp's mapper): player 1's own keys\r\n" \
    "stick_left = O\r\nstick_right = P\r\n" \
    "dpad_up = UPARROW\r\ndpad_down = DOWNARROW\r\ndpad_left = LEFTARROW\r\ndpad_right = RIGHTARROW\r\n" \
    "a = Q\r\nb = A\r\nrt = Q\r\nlt = A\r\nx = ENTER\r\nstart = ENTER\r\nback = ESCAPE\r\n"

present_hooks present_title = {
    .name = "Micro Machines 2",
    .ini = "mm2.ini",
    .section = "display",
    .frame = mm_frame,
    .key = dos32_key,
    .mute = mm_mute,
};

static const char* prog_args = NULL;

/* The data folder: a copy of the unpacked game, made the first time. */
static void copy_tree(const char* from, const char* to) {
    char pat[MAX_PATH], a[MAX_PATH], b[MAX_PATH];
    WIN32_FIND_DATAA fd;
    CreateDirectoryA(to, NULL);
    snprintf(pat, MAX_PATH, "%s\\*", from);
    HANDLE f = FindFirstFileA(pat, &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == '.') continue;
        snprintf(a, MAX_PATH, "%s\\%s", from, fd.cFileName);
        snprintf(b, MAX_PATH, "%s\\%s", to, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) copy_tree(a, b);
        else CopyFileA(a, b, TRUE);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/* ---- the disc's music ------------------------------------------------------- */

static CRITICAL_SECTION cd_lock;       /* the game's thread asks, the mixer's plays */
static void cd_gen(int16_t* out, int frames, void* user) {
    (void)user;
    memset(out, 0, (size_t)frames * 4);
    EnterCriticalSection(&cd_lock);
    cdda_mix(out, frames, audio_rate());
    LeaveCriticalSection(&cd_lock);
}
static void cd_play(int track, uint32_t offset, uint32_t count) {
    EnterCriticalSection(&cd_lock);
    if (track) cdda_play(cdda_track_start(track) + offset, count); else cdda_stop();
    LeaveCriticalSection(&cd_lock);
}
static void cd_open(const char* dir) {
    static uint32_t len[99];
    InitializeCriticalSection(&cd_lock);
    if (!cdda_find(dir)) { printf("no CUE in %s: no CD music\n", dir); return; }
    int n = cdda_tracks();
    for (int t = 1; t <= n; t++) len[t - 1] = cdda_track_start(t + 1) - cdda_track_start(t);
    dos32_cd_tracks(n, len);
    dos32_cd_play = cd_play;
    audio_play_gen(cd_gen, NULL, 127);
    printf("CD audio: %d tracks\n", n);
}

static DWORD WINAPI watchdog(LPVOID s) {
    Sleep((DWORD)(uintptr_t)s * 1000);
    printf("[mm2] watchdog\n");
    TerminateProcess(GetCurrentProcess(), 124);
    return 0;
}

static DWORD WINAPI game_thread(LPVOID p) {
    (void)p;
    cfg.args = prog_args ? prog_args : "";
    exit_code = dos32_run(&cfg);
    printf("[mm2] exited (%ld)\n", exit_code);
    if (!headless) present_close();
    return 0;
}

int main(int argc, char** argv) {
    const char* game = "game";
    const char* data = "data";
    const char* cd = NULL;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);   /* the presenter's lines, in order, in a redirected log */
    present_load_settings();             /* mm2.ini; the options below override it */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (!strcmp(argv[i], "--classic")) {      /* the monitor's plain pixels, whatever the ini says */
            char* v[] = { argv[0], "--scale", "nearest", "--look", "natural" };
            for (int k = 1; k < 5; k++) present_arg(5, v, &k);
        }
        else if (present_arg(argc, argv, &i)) {}   /* --scale, --fullscreen, --gdi... */
        else if (!strcmp(argv[i], "--log")) cfg.log = 1;
        else if (!strcmp(argv[i], "--mute")) mute = 1;
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav = argv[++i];
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--data") && i + 1 < argc) data = argv[++i];
        else if (!strcmp(argv[i], "--cd") && i + 1 < argc) cd = argv[++i];
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc)
            CloseHandle(CreateThread(NULL, 0, watchdog, (LPVOID)(uintptr_t)atoi(argv[++i]), 0, NULL));
        else if (!strcmp(argv[i], "--args") && i + 1 < argc) prog_args = argv[++i];
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc && nshots < 256) {
            shots[nshots].at = atof(argv[++i]);
            GetFullPathNameA(argv[++i], MAX_PATH, shots[nshots++].what, NULL);
        } else if (!strcmp(argv[i], "--keys") && i + 1 < argc) nkeys = parse_due(argv[++i], keys, nkeys, 1024);
        else if (!strcmp(argv[i], "--mailbox") && i + 1 < argc) GetFullPathNameA(argv[++i], MAX_PATH, mailbox, NULL);
        else {
            printf("usage: mm2 [--game DIR] [--data DIR] [--cd DIR] [--args A] [--headless] [--seconds S] [--watchdog S]\n"
                   "       [--shot S FILE] [--keys \"S:key,...\"] [--mailbox FILE] [--log] [--mute] [--wav FILE]\n"
                   "       [--scale MODE] [--look natural|vivid] [--fullscreen] [--windowed] [--classic] [--gdi] [--no-pad]\n");
            return 1;
        }
    }
    static char root[MAX_PATH], src[MAX_PATH], disc[MAX_PATH], probe[MAX_PATH];
    GetFullPathNameA(data, MAX_PATH, root, NULL);
    GetFullPathNameA(game, MAX_PATH, src, NULL);
    if (cd) GetFullPathNameA(cd, MAX_PATH, disc, NULL); else snprintf(disc, MAX_PATH, "%s\\cd", src);
    snprintf(probe, MAX_PATH, "%s\\FMV\\CM.ZLO", disc);
    if (GetFileAttributesA(probe) == INVALID_FILE_ATTRIBUTES) {
        printf("Micro Machines 2 recomp: no %s. Run Setup.cmd, or tools\\unpack.py with your CD.\n", probe);
        return 1;
    }
    char from[MAX_PATH], to[MAX_PATH];
    snprintf(from, MAX_PATH, "%s\\mm2", src);
    snprintf(to, MAX_PATH, "%s\\MM2", root);
    snprintf(probe, MAX_PATH, "%s\\CONTROL.BIN", to);
    CreateDirectoryA(root, NULL);
    if (GetFileAttributesA(probe) == INVALID_FILE_ATTRIBUTES) {
        printf("Micro Machines 2 recomp: making the data folder %s from %s\n", to, from);
        copy_tree(from, to);
    }
    cfg.root = root;
    cfg.cd = disc;
    cfg.cwd = "\\MM2";
    cfg.env = "BLASTER=A220 I5 D1 T4";   /* what the CD's sound setup writes in MM2.BAT; sb_init below */
    cfg.progname = "C:\\MM2\\_MM2_.EXE";
    cfg.image = recomp_image;
    cfg.image_base = recomp_image_base;
    cfg.image_size = recomp_image_size;
    cfg.entry = recomp_entry_va;
    cfg.stack = recomp_image_stack;
    InitializeCriticalSection(&pic_lock);
    dos32_on_retrace = take_picture;
    QueryPerformanceFrequency(&qpf);
    QueryPerformanceCounter(&qp0);
    printf("Micro Machines 2 recomp: %s as C:\\, %s as D:\\\n", root, disc);

    if (getenv("PCRECOMP_MUTE") && atoi(getenv("PCRECOMP_MUTE"))) mute = 1;
    audio_init(headless || mute);        /* a sound device unless headless or muted */
    cd_open(src);
    sb_init(0x220, 5, 1);
    audio_pump(wav);                     /* without one, the mix at the clock's pace (and --wav) */

    if (mailbox[0] || nkeys || nshots || seconds > 0) CloseHandle(CreateThread(NULL, 0, script_thread, NULL, 0, NULL));
    HANDLE t = CreateThread(NULL, 256u << 20, game_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (headless) { WaitForSingleObject(t, INFINITE); return (int)exit_code; }
    present_pad_keys(PAD_KEYS);
    present_run();                       /* until the window closes, or the game ends */
    dos32_quit = 1;
    WaitForSingleObject(t, 5000);
    return (int)exit_code;
}
