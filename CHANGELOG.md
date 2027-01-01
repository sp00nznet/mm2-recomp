# Changelog

## [Unreleased]

### Fixed
- `build.cmd`, which Setup runs, takes a pcrecomp path with a space in it.

## [0.1.0] - 2026-12-25

- `tools/unpack.py` lays out the CD (a CUE with its BINs, an ISO, a drive or a folder) as the game's
  own installer would, unpacking its `.SHR` archives.
- `_MM2_.EXE` lifted whole with 0 errors.
- The host: the installed folder as `C:\MM2`, your copy of the disc as `D:`, a Sound Blaster, the
  disc's music, pcrecomp's window, headless runs with a mailbox.
- From the opening film to a race: a whole race driven by script to its finish and the next one
  started; two players racing on one keyboard.
- `Setup.cmd` and the launcher's files.
- Joysticks: two on the game port, from the first two pads, so JOY1 and JOY2 and the game's own
  calibration work.
- A pad for each player, up to four, in every control layout, the menus and the pause; buttons in
  `controller.ini`. `--classic` leaves them as plain joysticks.
- F10's menu lets every pad go, so no car drives on behind it.
- The mouse works the construction kit in the window, on its map too.
- Played by script: Head to Head, Super League, Time Trial, a two-player tournament, teams, Party Play,
  and a course made, saved and raced.
- The view stays 320x224: the rules put a car out by the view's size.
- What F9, F11 and F12 change in `--classic` is no longer saved over your own settings.
