# Micro Machines 2: Special Edition — Static Recompilation

Static recompilation of **Micro Machines 2: Special Edition** (Codemasters / Supersonic Software, DOS
CD) to a native Windows program. The game is one 32-bit Watcom program for DOS/4GW, `_MM2_.EXE`; it is
lifted to C and built into a host of its own. No emulator, no DOSBox.

Built on the [pcrecomp](https://github.com/sp00nznet/pcrecomp) toolchain: its LE front end lifts the
program, and its DOS/4GW host (`runtime/dos32`) answers DOS, DPMI, the VGA, the timer, the keyboard,
the Sound Blaster and the CD. The lift driver and the host come from our
earlier DOS recomps, such as [Syndicate](https://github.com/sp00nznet/syndicate-recomp).

![Four bikes on the garden course](docs/screenshots/race.png)

## What it adds

- **A window of its own.** F11 or Alt+Enter is fullscreen, F12 goes through the scalings (sharp,
  smooth, CRT, nearest, integer), F9 is vivid color, F10 the settings menu. The picture keeps its 4:3
  shape, and what you choose is saved in `mm2.ini`.
- **An Xbox pad for each player**, up to four. A or RT accelerates, B, X or LT brakes, the left stick or
  the d-pad steers, Start pauses; in the menus A chooses and B goes back. Pad 1 is player 1 and so on,
  whatever the game's control page says, and the keys keep working. Two pads are also the game's own
  JOY1 and JOY2, so its layouts with joysticks work, and three or four can race.
  `controller.ini` beside the program changes the buttons (F10 opens it).
- **The mouse** works the construction kit in the window.
- `--classic` starts with plain pixels and natural color, whatever the settings say, and leaves the pads
  as plain joysticks: JOY1 and JOY2, nothing in the menus.

The race itself is untouched: the same speed, rules and 320x224 view
([why it isn't wider](docs/bringup.md#the-view-and-why-it-stays-320x224)).

## Getting Started

You need **your own copy** of *Micro Machines 2: Special Edition* for DOS: the CD, or an image of it.
Nothing from the game is in this repository or downloaded for you; everything is built on your machine
from your copy. The race music is on the disc's audio tracks, so a `.cue` with its `.bin` files is the
best image; an `.iso` or a folder of the files plays without that music.

### The setup script

Tested from a fresh clone on a Windows test VM that had Python, Git and the Build Tools: about two
minutes. It needs an up-to-date pcrecomp `main` (23 December 2026 or later), and says so if yours is older.

1. Download this repository and unzip it somewhere with 1.5 GB free.
2. Windows: double-click **`Setup.cmd`** and give it the CD or its image. Linux and macOS: not yet.
3. Play with the **`Micro Machines 2`** shortcut in that folder.

### Building by hand

1. Install Python 3.10+ with `pefile` and `capstone`, Visual Studio 2022 with clang-cl, CMake and
   Ninja.
2. Put [pcrecomp](https://github.com/sp00nznet/pcrecomp) beside this folder (or name it with
   `PCRECOMP`).
3. Lay the game out, lift and build:

   ```
   py -3 tools\unpack.py "Micro Machines 2.cue" game
   py -3 run_lift.py
   build.cmd
   ```

4. Play: `build\mm2.exe`. The first run copies the game to `data\` and plays there, so records and
   courses never touch your copy.

### Keys

Player 1 alone: **Q** accelerate, **A** brake, **O** left, **P** right. The arrows and Enter work the
menus, Esc goes back or pauses. Two to four players have their own sets, up to three on one keyboard
([the list](docs/bringup.md#several-players)).

## Status

**Playable:** driven by script, the Challenge, Head to Head, Super League, Time Trial and tournament
races and a course of our own all run to a finish, and one to four players each drive their own car.
All of this ran on our test machines; nobody has played it by hand yet, listened to
it, or tried a real pad.

| Stage | State |
|---|---|
| Lift | 2,777 functions, 0 errors |
| Films, menus, options | ✅ |
| A Challenge race, start to finish, and the next one | ✅ at 59.7 frames a second, the hardware's rate |
| Two, three and four players, on keys, pads and both | ✅ each one drives only his own car |
| Effects, music, the CD's race music | play; measured, not listened to |
| Linux, macOS | not yet |

The full table is [docs/STATUS.md](docs/STATUS.md).

## Screenshots

Real output of the recompiled program, saved from the game's own framebuffer:

| | |
|---|---|
| ![The opening film](docs/screenshots/film.png) | ![Main menu](docs/screenshots/main-menu.png) |
| ![The start of a race](docs/screenshots/race-start.png) | ![Qualified, in second place](docs/screenshots/qualified.png) |
| ![Two players on the breakfast table](docs/screenshots/two-players-start.png) | ![Red pulls away](docs/screenshots/two-players.png) |
| ![Four players at the start](docs/screenshots/four-players.png) | ![A course made in the construction kit](docs/screenshots/own-course.png) |

## Documentation

- [docs/STATUS.md](docs/STATUS.md): what works, and what nobody has tried
- [docs/bringup.md](docs/bringup.md): the disc, the program, and every wall so far and its fix
- [docs/testing.md](docs/testing.md): headless runs, the mailbox, the route to a race
- [ROADMAP.md](ROADMAP.md), [CHANGELOG.md](CHANGELOG.md)

## Contributors

See **[CONTRIBUTORS.md](CONTRIBUTORS.md)** for who did what. Thank you, all of you.

## License

MIT for this repository's own code ([LICENSE](LICENSE)). Micro Machines 2 is © Codemasters and
Supersonic Software; none of its files, and nothing generated from them, is in this repository
([NOTICE.md](NOTICE.md)).
