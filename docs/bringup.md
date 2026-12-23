# Bring-up

## The disc

`MM2\` holds the game in three `.SHR` archives, which the CD's DOS installer unpacks into `C:\MM2`;
`CFG\` its batch files, `FMV\` the films, and tracks 2 to 6 the race music. Psycho Pinball, on the same
disc, is left alone.

A `.SHR` is 38h bytes of header (the entry count, u16, at 0Eh), then for each file 30h bytes (name[13],
attributes at 0Eh, packed size at 14h, DOS date and time at 18h and 1Ah) and one PKWARE DCL "implode"
stream, which pcrecomp's `is3extract.py` already decodes. The format stores no size or checksum, so
`tools/unpack.py` checks what there is: every stream ends on exactly its last byte, the entries end
with the file, and `DOS4GW.EXE` equals the loose copy elsewhere on the disc. 270 files pass.

## The program

`_MM2_.EXE` (605,988 bytes) is a 32-bit Watcom C/C++ program for DOS/4GW, with much of the engine in
assembly: 279 KB of code at 0x400000 and 1.2 MB of data. It lifts whole: 2,777 functions, 0 errors, in
under a minute. No function had to be named by hand.

## The walls

| Wall | Fix |
|---|---|
| It exits to DOS at once | It knows its CD by the drive having no free space (`int 21h` 36h); dos32 now says so for the CD |
| Pictures too short, and pages sliding | It runs unchained VGA at 320x240 timing, showing 320x240 for films and 320x224 down to 224x156 in the game. dos32 takes the size, the refresh and the pel panning from the registers |
| The timer drifting against the screen | It measures from its timer tick to the retrace with a latched read of the timer's counter, which dos32 answered high byte first and from the wrong start |
| Shots with half the planes new | Pictures were taken from another thread; they are now taken on the game's, at the retrace |
| A 70 Hz buzz | Its sound plays from two 14 ms blocks, shorter than the 23 ms the mixer pulls at once. `sb.c` now reads such blocks by the clock, on the game's thread |

All of these are in pcrecomp's `runtime/dos32`.

## Films

`.ZLO` is the game's own format: a 768-byte palette, then frames, each with the offset to the next one,
of tiles picked from a code book for a 320x240 unchained screen. `PRESENT\SSLOGO.FMV`, the Supersonic
logo, is a cousin with its offsets in front. The game's own lifted decoder (0x432638) plays them.

## Sound and music

The sound library is Karl Morton's "Protected Mode PC Music/FX System", which drives a Sound Blaster or
a Gravis UltraSound directly. The host puts a Sound Blaster on its bus and `BLASTER` in the environment.
Each race has one of the five CD tracks, by its number; Extra Options has the volume (Hi, Med, Low, Off).

## The manual's symbols

The program has a screen that asks for a symbol from the back of the manual (0x413473, with
`PRESENT\CODECARD.PCX`). Nothing in this edition calls it: no call, jump or stored address reaches it,
and it has never come up. It is lifted like the rest, and left alone.

## Several players

Up to four cars share one view; whoever falls off the screen loses the point. The control pages offer
these sets:

| Set | Accelerate, brake, left, right |
|---|---|
| Player 1 alone | Q, A, O, P (can be redefined) |
| Two on a keyboard | Shift, Ctrl, Z, X and O, L, [, ] (or F, C, Z, X and Shift, Ctrl, ;, @) |
| Two on a pad and the keyboard | JOY1 and Q, A, O, P |
| Two on pads | JOY1 and JOY2 (A, B, left, right) |
| Three | JOY1 with either pair above; JOY1, JOY2 and Q, A, O, P |
| Three on one keyboard | accelerate by itself; brake, left, right on Shift, Z, X; O, [, ]; keypad 4, 2, 3 |
| Four | JOY1, JOY2 and either pair; or JOY1 and the three keyboard sets, accelerating by itself |

### Joysticks and pads

The game reads the game port (201h) itself. On its timer (1,193,182 / 397 Hz, a tick every 0.33 ms) it
writes the port once a frame and counts on how many of the next ticks each axis's one-shot is still
high. Without calibration 0 is left and 3 or more is right; "Set Joysticks" in the Extra Options asks
for the four ends and keeps its own counts. pcrecomp's `dos32_joystick` answers with a 100k stick's
times (24 us, 0.57 ms, 1.12 ms), taken on the tick's own due time, which count 0, 1 and 3. The
calibration page then stores 0, 3, 0, 3, the counts the game starts with.

Pad n is player n. Pads 1 and 2 are JOY1 and JOY2 on the port, for the players the control page gives a
joystick. Where the page gives a player keys, that player's pad is added to his control byte after the
game has read the keys (`mm_controls`, around 0x4051CE), so no pad presses a key that another car
answers to. When players take turns, the pad of the player whose turn it is drives; if he has none, pad
1 does.

## The construction kit's pointer

It is int 33h's, at half pixels across and 8 lines up. On the map the kit puts the pointer back every
frame and takes what it moved, so there the window's mouse is passed on as movement (`mm_map`, around
0x41CFAA, says when). In the block page "USE" keeps the map and "QUIT" throws it away. The map is 25x25
blocks of 96 pixels, kept in `CONSTRUC\COURSnnn.DAT` by columns after a 27-byte head; a course needs a
closed road of 30 to 174 blocks with a start in a vertical piece, or the kit calls it illegal (0x41D704
walks the road upwards from the start and counts).

## The view, and why it stays 320x224

The view's size is two variables (0x472CC9, 0x472CCB: "Screen Size" sets them, 320x224 at most), but the
rules read them too. Each step the car code (0x42701A and the same for the other three cars) sets a
car's "on the screen" flag (0x470F75) from the scroll and those two sizes, and 0x423A8A takes a point
from a car whose flag is clear. The computer's cars read the flags as well. A wider view would leave
cars in the race that the original puts out, so it would change who wins: there is no such setting.

## Addresses

| | |
|---|---|
| 0x470DC5, 0x470DD7 | the cars' x and y, a word each, four cars |
| 0x470E0D | their angle, 0 to 1023, 0 is up, clockwise |
| 0x552A44 | the frame counter |
| 0x4706B6 | the players' control bytes: 0x10 accelerate, 0x40 brake, 4 left, 8 right |
| 0x488A10 | the control page's choice for one, two, three and four players, a word each |
| 0x455D27 | the joysticks' buttons (0 pressed), then their four axis counts |
| 0x472D17 | the counts that mean left and right: JOY1's two, JOY2's two |
| 0x4726A5 | the line a menu's cursor is on |
| 0x471635 | 1 while paused |
| 0x56EFC8, 0x56EFB4, 0x56EFB0 | CD found, CD music on, its volume (1 high to 3 low) |
