# Status

2026-12-23. Every line marked "works" was seen in the recompiled program's own frames, in a headless
run unless the line says "window".

| Stage | State |
|---|---|
| Unpacking the disc | works from a CUE, an ISO and a folder: 270 files, every stream ends on its stored size |
| Lift of `_MM2_.EXE` | 2,777 functions, 0 errors |
| Films (`.ZLO`), the Supersonic logo, the attract loop | work |
| Menus: players, controls, game type, drivers, Extra Options, the construction kit's first menus | work |
| Challenge race 1, "Training Camp" | works: three laps with player 1's own keys, 2nd place, "You have qualified!", and race 2 loads and starts |
| Speed | 59.7 frames a second over 27 s of a race on a test VM, which is the hardware's refresh |
| Two players (keys; JOY1 and JOY2) | work: each pad and each set of keys changes its own player's control byte and car, and no other |
| Three players (JOY1 and two sets of keys; JOY1, JOY2 and one; one keyboard) | the same, player 2 with [ and ] on the one-keyboard set included |
| Four players (JOY1, JOY2 and two sets; JOY1 and the keyboard) | the same |
| Set Joysticks | works, with pads 1 and 2: it stores 0, 3, 0, 3, the counts the game starts with |
| Pausing, leaving a race, leaving the game | work (exit code 0); Start pauses and A goes on, on a pad |
| Effects and music (Sound Blaster), the CD's race tracks | mixed into a WAV and measured; not listened to |
| Head to Head | works: a race played to "Winner!" and the podium |
| Super League | works: division 4's first race to its end, 4th, and the league table with the points |
| Time Trial | works: Tiny Treehouse, three laps, 1:16.04, "New race record" |
| Tournament, two players | works: race 1 won, the results page, race 2 won; not played to the last race |
| Four player teams, Party Play | start and run: drivers, course, the knockout tree, cars on the course; no race finished |
| Making, saving and racing a course of your own | works: a 32-block loop laid with the keys and the mouse, saved, listed as "5 LOOP" and raced for three laps, 0:47.60. Drawing vehicles and blocks opens; nothing was drawn |
| Saved records in a new run | work: the Time Trial record and the kit's are there after a restart |
| The smaller screen sizes | untested |
| The window (a VM's desktop, software renderer) | works: sizes, F11 and Alt+Enter, F12's five scalings, F9, F10's menu, the settings kept in `mm2.ini`, `--classic`; no real graphics card yet |
| Pads (four stand-in ones, in the window) | work: menus, a four-player race, unplugged and back, ignored while another window is in front, all four let go while F10's menu is open, buttons changed in `controller.ini`; no real pad yet |
| `Setup.cmd` | works from a fresh clone on a Windows VM, from the CUE, tools already there: 127 s; the exe it built ran the race above. Again on 2026-12-25 with the pcrecomp `main` of that day (c5ef977) and the folder holding the CUE: 114 s, then race 1 to its podium by script (4th, not qualified) at 59.7 frames a second. Installing the tools, and the launcher, are untested |
| Linux, macOS | no |
