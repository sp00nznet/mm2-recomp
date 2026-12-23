# Testing: headless runs, the mailbox, screenshots

Never run the original program. Runs are headless (no window) and make no sound; screenshots are the
game's own framebuffer, taken at its retrace.

```
build\mm2.exe --headless --watchdog 60 --shot 5 film.bmp
```

| Flag | |
|---|---|
| `--game DIR` | your copy, as `tools/unpack.py` lays it out (default `game`) |
| `--data DIR` | the folder the game runs in, seen as `C:\` (default `data`; `MM2` is copied into it on the first run) |
| `--cd DIR` | the disc's files, seen as `D:\` (default `game\cd`) |
| `--headless`, `--seconds S`, `--watchdog S` | no window; end after S seconds of guest time; end S real seconds after the start, whatever happens |
| `--shot S FILE`, `--keys "S:key,..."` | save the screen; press keys at S seconds |
| `--mailbox FILE` | read commands from FILE as they arrive |
| `--scale MODE`, `--look natural\|vivid`, `--fullscreen`, `--windowed`, `--gdi`, `--no-pad` | the window (pcrecomp's presenter) |
| `--classic` | plain pixels and natural color, whatever the ini says |
| `--mute`, `--wav FILE` | no sound device (`PCRECOMP_MUTE=1` too); the mix into a WAV |
| `--log` | log the DOS host's calls (`SB_LOG=1`: the Sound Blaster's) |

## The mailbox

The file is taken and deleted as it is read, so write it elsewhere and rename it in place, and wait
until it is gone before the next. Lines: a key (`enter`, `esc`, `up`, `q`), `+key` and `-key` to hold
and let go, `shot PATH`, `burst N DT PREFIX` (N shots DT s apart), `peek ADDR N` (guest dwords, with
the time), `dump FILE`, `where`, `vga`, `follow 1` / `follow 0`, `quit`.

`follow N` drives player 1's car with its real keys (Q, O, P) in the trail of car N, which it records as
that car goes, so it needs a race against the computer. `follow 0` lets go.

## The route to a race

Keys pressed while a screen fades are lost: leave 4 seconds between them on a slow machine.

| Screen | Do |
|---|---|
| Codemasters film, logo, second film | `esc` leaves each |
| "Press Q/P to continue" | `q`, `p` |
| Screen size (first run only) | `enter` |
| Main menu | `up`/`down`, `enter`. `esc` here leaves the game |
| 1 Player: controls, game type, driver, name | `enter`, `enter` (Challenge), `enter`, `up` `enter` (no new name) |
| The course's card, the four drivers | `enter`, `enter` |
| Race | `follow 1`; `esc` pauses, `esc` again leaves |
| 2 Player: controls, single race, two drivers, course | `enter` through them, `up` `enter` at each "Change name?" |

## The frame rate

The game counts its frames at 0x552A44: two `peek 0x552A44 1` some seconds apart give the rate from
their own timestamps. It should be 59.7 a second.
