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
static int headless, mute, classic;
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

/* The construction kit's pointer: it takes the driver's 640x200 as half pixels across and 8 lines
 * further down (4133AFh), in a picture of 320x224. */
static volatile DWORD map_at;            /* when its map last read the pointer */
static void mm_mouse(int x, int y, int buttons) {
    static int lx, ly;
    /* On the map the kit puts the pointer back each frame and takes what it moved. */
    if (map_at && GetTickCount() - map_at < 200) dos32_mouse_move(x - lx, y - ly, buttons);
    else dos32_mouse(x, y > 8 ? y - 8 : 0, buttons);
    lx = x; ly = y;
}
void mm_map(void (*lifted)(void)) { map_at = GetTickCount(); lifted(); }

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
 * `pad N X B` (a pad held so), `burst N DT PREFIX`, `where` (the lifted function running and the code
 * addresses on the guest stack), `peek ADDR N`, `dump FILE`, `follow N` (drive
 * round the track after car N), `savetrail FILE` and `loadtrail FILE` (its trail, to `follow` on a
 * course with nobody ahead), `vga` or `quit`. The file is
 * deleted when read. Drives a headless run step by step. */
static char mailbox[MAX_PATH];
static int follow, follow_pad;        /* the car whose trail to drive in, below */
static int trail[8192][2], trail_n, trail_lap;   /* trail_lap: read from a file, one lap, driven round and round */
static void trail_file(const char* path, int save) {
    FILE* f = fopen(path, save ? "w" : "r");
    if (!f) return;
    if (save) for (int i = 0; i < trail_n; i++) fprintf(f, "%d %d\n", trail[i][0], trail[i][1]);
    else {
        trail_n = 0;
        while (trail_n < 8192 && fscanf(f, "%d %d", &trail[trail_n][0], &trail[trail_n][1]) == 2) trail_n++;
        for (int i = 60; i < trail_n; i++)       /* back where it began: the lap */
            if (abs(trail[i][0] - trail[0][0]) + abs(trail[i][1] - trail[0][1]) < 40) trail_n = i;
        trail_lap = trail_n > 0;
    }
    printf("[drive] %d points %s\n", trail_n, path);
    fclose(f);
}
static void on_pad(int n, const present_pad* p, unsigned buttons);
static void test_pad(int n, double x, unsigned buttons) {   /* a pad with no pad: for headless runs */
    present_pad p = { 0 };
    p.lx = (float)x;
    on_pad(n, &p, buttons);
}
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
        else if (headless && !strncmp(line, "ptest ", 6)) present_test(line + 6);   /* the picture now, drawn at every scaling, into DIR; with a window its thread owns the device */
        else if (sscanf(line, "follow %d", &follow) == 1) {   /* follow N pad: with pad 1 instead of the keys */
            follow = follow < 0 || follow > 3 ? 0 : follow;
            if (follow) follow_pad = strstr(line, "pad") != NULL;
            if (follow_pad) test_pad(0, 0, follow > 0); else dos32_key(0x10, follow > 0);
        }
        else if (!strncmp(line, "savetrail ", 10)) trail_file(line + 10, 1);
        else if (!strncmp(line, "loadtrail ", 10)) trail_file(line + 10, 0);
        else if (!strncmp(line, "pad ", 4)) {   /* pad N X B: pad N (1-4) held at x -1..1 with buttons B (JOY1 1, JOY2 2, JOY3 4...); pad N off */
            int n = 0, b = 0; double x = 0;
            if (sscanf(line + 4, "%d %lf %i", &n, &x, &b) >= 2 && n >= 1 && n <= PRESENT_PADS) test_pad(n - 1, x, b);
            else if (n >= 1 && n <= PRESENT_PADS) on_pad(n - 1, NULL, 0);
            printf("[pad] %.3fs %s\n", now_s(), line + 4);
        }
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

/* `follow N`: drives player one round the track, with the keys (Q, O, P) or pad 1, in the trail of car N
 * (1-3, an opponent; 0 stops), or in the trail of a file. The game keeps its cars in tables of words,
 * one entry a car. */
#define CAR_X(n) (*(int16_t*)dos32_mem(0x470DC5 + 2 * (n)))
#define CAR_Y(n) (*(int16_t*)dos32_mem(0x470DD7 + 2 * (n)))
#define CAR_ANGLE(n) (*(uint16_t*)dos32_mem(0x470E0D + 2 * (n)))   /* 0-1023 clockwise, 0 is up */
static int off_trail(int i, int px, int py) {
    int dx = trail[i][0] - px, dy = trail[i][1] - py;
    return dx * dx + dy * dy;
}
static void drive(double t) {
    static int at, steer;
    static double said;
    if (!follow) {                                   /* stopped: let go of the keys, forget the trail */
        if (steer && !follow_pad) dos32_key(steer > 0 ? 0x19 : 0x18, 0);
        steer = at = 0;
        if (!trail_lap) trail_n = 0;
        return;
    }
    int x = CAR_X(follow), y = CAR_Y(follow), px = CAR_X(0), py = CAR_Y(0), want = 0;
    if (!trail_lap && trail_n < 8192 && (!trail_n || abs(x - trail[trail_n - 1][0]) + abs(y - trail[trail_n - 1][1]) >= 8)) {
        trail[trail_n][0] = x; trail[trail_n++][1] = y;
    }
    int n = trail_n, best = at, bd = 1 << 30;        /* the nearest point of the trail, from here on */
    for (int i = 0; i < 60 && (trail_lap || at + i < n); i++) {
        int j = (at + i) % n, d = off_trail(j, px, py);
        if (d < bd) { bd = d; best = j; }
    }
    if (bd > 150 * 150)                              /* put back somewhere else: anywhere on it */
        for (int j = 0; j < n; j++) { int d = off_trail(j, px, py); if (d < bd) { bd = d; best = j; } }
    at = best;
    int k = at + 4 < n ? at + 4 : trail_lap ? (at + 4) % n : n - 1, dx = trail[k][0] - px, dy = trail[k][1] - py;
    if (dx * dx + dy * dy > 100) {
        int a = (int)(atan2(dx, -dy) * 512 / 3.14159265) - CAR_ANGLE(0);
        a = ((a + 512) & 1023) - 512;
        want = a > 40 ? 1 : a < -40 ? -1 : 0;
    }
    if (want != steer) {
        if (follow_pad) test_pad(0, want, 1);
        else {
            if (steer) dos32_key(steer > 0 ? 0x19 : 0x18, 0);
            if (want) dos32_key(want > 0 ? 0x19 : 0x18, 1);
        }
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
        if (held_key < 0) mm_mouse(mouse_x, mouse_y, 0); else dos32_key(held_key, 0);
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
            mm_mouse(mx, my, click);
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

/* ---- the pads: pad n drives player n (0-3) ----------------------------------
 *
 * Pads 0 and 1 are JOY1 and JOY2 on the emulated game port, which the game reads for the players its
 * control page gives a joystick. Where that page gives player n a set of keys instead, pad n goes into
 * his control byte beside them (mm_controls), so every pad drives its own car in every layout and no
 * pad presses another player's keys. In the menus any pad works the arrows, Enter and Esc. --classic
 * leaves only the two joysticks. */

#define G16(va) (*(uint16_t*)dos32_mem(va))
#define G8(va) (*dos32_mem(va))
enum { B_ACCEL = 0x10, B_BRAKE = 0x40, B_LEFT = 4, B_RIGHT = 8 };      /* the game's control bytes, 0x4706B6 + player */
static volatile uint8_t pad_bits[PRESENT_PADS], pad_on[PRESENT_PADS];
static volatile double race_at = -1;                           /* when a race last read the controls */

/* How many players' controls come from the joysticks (the first ones), by the layout chosen for n players. */
static int joy_players(int n) {
    int c = G16(0x488A10 + 2 * (n - 1));
    return n == 1 ? c == 1 : n == 2 ? (c == 2 ? 1 : c == 3 ? 2 : 0) : n == 3 ? (c < 2 ? 1 : c == 2 ? 2 : 0) : c < 2 ? 2 : 1;
}

/* The game's own reader of every player's controls, once a race step. */
void mm_controls(void (*lifted)(void)) {
    lifted();
    race_at = now_s();
    if (classic) return;
    if (G16(0x471711) == 1 && G16(0x472783) > 1) {             /* one at a time: whose turn it is */
        int n = (G16(0x472AFF) - 1) & 3;
        G8(0x4706B6) |= pad_bits[pad_on[n] ? n : 0];           /* one pad is handed on */
        return;
    }
    int players = G16(0x471715) == 1 || G16(0x471711) == 1 ? 1 : G16(0x47166B);
    if (players < 1 || players > 4) return;
    for (int n = joy_players(players); n < players; n++) G8(0x4706B6 + n) |= pad_bits[n];
}

/* "Press Q to continue", "Press P to continue": the page wants one of two letters. */
static volatile int ask_q;
void mm_press_q(void (*lifted)(void)) { ask_q = 1; lifted(); ask_q = 0; }

/* Pad n's state, from the mapper's thread or the mailbox. buttons, by controller.ini: JOY1 accelerate
 * (menus: choose), JOY2 brake (menus: back), JOY3 pause, JOY4 Esc. */
static void on_pad(int n, const present_pad* p, unsigned buttons) {
    enum { UP, DOWN, LT, RT, B1, B2, B3, B4, NIN };
    static int was[PRESENT_PADS][NIN], key[PRESENT_PADS][NIN];
    unsigned d = p ? p->buttons : 0;
    float x = p ? p->lx : 0, y = p ? p->ly : 0;
    int in[NIN] = { y < -0.5f || d & PRESENT_PAD_UP, y > 0.5f || d & PRESENT_PAD_DOWN,
                    x < -0.35f || d & PRESENT_PAD_LEFT, x > 0.35f || d & PRESENT_PAD_RIGHT,
                    buttons & 1, buttons >> 1 & 1, buttons >> 2 & 1, buttons >> 3 & 1 };
    int left = in[LT] && !in[RT], right = in[RT] && !in[LT];
    pad_on[n] = p != NULL;
    pad_bits[n] = (uint8_t)((in[B1] ? B_ACCEL : 0) | (in[B2] ? B_BRAKE : 0) | (left ? B_LEFT : 0) | (right ? B_RIGHT : 0));
    /* The game steers left or right, no degrees: a stick pushed past the dead zone is all the way over.
       With no pad the stick is there, in the middle: an empty port reads as hard right. */
    if (n < 2) dos32_joystick(n, 1, right - left, in[DOWN] - in[UP], in[B1] | in[B2] << 1);

    if (classic || !memcmp(in, was[n], sizeof in)) return;                /* nothing new (and maybe no game yet) */
    int paused = G16(0x471635) == 1;                           /* no race steps while it is */
    int race = paused || (now_s() - race_at < 0.25 && !G16(0x472BF5));   /* 472BF5: the game plays itself */
    int yes = ask_q ? 0x10 : 0x1C;
    int menu[NIN] = { 0xE048, 0xE050, 0xE04B, 0xE04D, yes, 0x01, yes, 0x01 };
    int racing[NIN] = { 0, 0, 0, 0, 0, 0, 0x01, 0x01 };        /* Esc pauses */
    int pause[NIN] = { 0, 0, 0, 0, 0x3B, 0x01, 0x3B, 0x01 };   /* F1 goes on, Esc leaves the race */
    for (int i = 0; i < NIN; i++) {
        if (in[i] == was[n][i]) continue;
        was[n][i] = in[i];
        if (in[i]) { if ((key[n][i] = (paused ? pause : race ? racing : menu)[i])) dos32_key(key[n][i], 1); }
        else if (key[n][i]) { dos32_key(key[n][i], 0); key[n][i] = 0; }
    }
}

#define PAD_KEYS "; Micro Machines 2: up to four Xbox controllers, one a player, all with these buttons.\r\n" \
    "; JOY1 accelerate (menus: choose), JOY2 brake (menus: back), JOY3 pause, JOY4 Esc.\r\n" \
    "; The left stick and the d-pad steer. A key's name instead (a = SPACE) is that key, first controller only.\r\n" \
    "a = JOY1\r\nrt = JOY1\r\nb = JOY2\r\nx = JOY2\r\nlt = JOY2\r\nstart = JOY3\r\nback = JOY4\r\n"

present_hooks present_title = {
    .name = "Micro Machines 2",
    .ini = "mm2.ini",
    .section = "display",
    .frame = mm_frame,
    .key = dos32_key,
    .mouse = mm_mouse,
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
            classic = 1;
            present_title.section = "classic";     /* what is changed here is saved there: the player's settings stay */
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
    for (int n = 0; n < 2; n++) dos32_joystick(n, 1, 0, 0, 0);     /* two sticks in the middle */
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
    present_pad_joysticks = on_pad;
    present_pad_keys(PAD_KEYS);
    present_run();                       /* until the window closes, or the game ends */
    dos32_quit = 1;
    WaitForSingleObject(t, 5000);
    return (int)exit_code;
}
