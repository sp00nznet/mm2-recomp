# Status

2026-12-23. Every line marked "works" was seen in a headless run of the recompiled program, in its
own frames.

| Stage | State |
|---|---|
| Unpacking the disc | works from a CUE, an ISO and a folder: 270 files, every stream ends on its stored size |
| Lift of `_MM2_.EXE` | 2,777 functions, 0 errors |
| Films (`.ZLO`), the Supersonic logo, the attract loop | work |
| Menus: players, controls, game type, drivers, Extra Options, the construction kit's first menus | work |
| Challenge race 1, "Training Camp" | works: three laps with player 1's own keys, 2nd place, "You have qualified!", and race 2 loads and starts |
| Speed | 59.7 frames a second over 27 s of a race on a test VM, which is the hardware's refresh |
| Two players, one keyboard, a single race | works: each set of keys moves its own car; not played to the end |
| Three players, one keyboard, a single race | starts, three cars accelerating by themselves; the first and third sets of keys seen to steer |
| Four players, and any set with JOY1 or JOY2 | their control pages show; they need joysticks, which the host does not have yet |
| Pausing, leaving a race, leaving the game | work (exit code 0) |
| Effects and music (Sound Blaster), the CD's race tracks | mixed into a WAV and measured; not listened to |
| Head to Head, Super League, Time Trial, tournaments, teams, Party Play | untested |
| Making, saving and racing a course of your own; saved records in a new run | untested |
| The smaller screen sizes | untested |
| The window, the pad | built in (pcrecomp's presenter); untested here |
| `Setup.cmd` | works from a fresh clone on a Windows VM, from the CUE, tools already there: 127 s; the exe it built ran the race above. Installing the tools, and the launcher, are untested |
| Linux, macOS | no |
