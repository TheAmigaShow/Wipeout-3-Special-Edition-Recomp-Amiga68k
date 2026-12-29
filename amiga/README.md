# WipEout 3 Special Edition for fast Amigas

```
 ##   ##   ##   ############   ############   ############   ############
 ##:  ##:  ##:  ##::::::::##:   :::::::::##:  ##:::::::::::  ##:::::::###:
 ##:  ##:  ##:  ##:       ##:  ############:  ############   ##:    ###:::
 ##:  ##:  ##:  ##:       ##:   :::::::::##:   :::::::::##:  ##:  ###:::
 ##:  ##:  ##:  ##:       ##:            ##:            ##:  ##:###:::
 ############:  ############:  ############:  ############:  ############
  ::::::::::::   ::::::::::::   ::::::::::::   ::::::::::::   ::::::::::::
```

A port of the PlayStation game to 68k Amigas with a graphics card (RTG) and AHI sound, meant for PiStorms and other very fast machines. The game's
code is recompiled ahead of time with [psxrecomp](https://github.com/mstan/psxrecomp) and runs on a small runtime written for the 68k: integer maths
only, a 16-bit software renderer, and its hot loops in assembly.

**There is no game in here**, and no ready-made program either, because that would contain the game's code. You build W3 from your own disc, for
yourself. Please don't pass the result on.

## State

- The whole game is there: menus, all game modes, two players on one screen, saving, movies, CD music.
- Pictures from 320x256 to 1024x768. `HIGH` draws a true 640x480. 25, 30 or uncapped pictures a second, with the race always at its real speed.
- Starts from Workbench, with the options in the icon's tooltypes. Keyboard, CD32 pad or joystick.
- Run on WinUAE with RTG and AHI. On one such set-up it made 59 pictures a second at 512x256 stretched to a 60 Hz screen, and 36 in `HIGH`.
- **Not run yet: a real Amiga or PiStorm, and a real AmiGUS card** (there is a mode for its hardware voices). Reports are very welcome.

## Building it

You need an image of the **European** disc (SCES-02845) as BIN/CUE, and Linux or WSL with these. On Debian or Ubuntu:

```bash
sudo apt install git build-essential cmake ninja-build python3 python3-pyelftools gcc-m68k-linux-gnu
```

Then, from the top of this repository:

```bash
bash amiga/make_game.sh /path/to/your/disc.cue
```

It takes a few minutes and leaves a drawer in `amiga/out`: `WO3SE` with its icon, W3 and a guide. Copy it to the Amiga, put your BIN/CUE in it and
double-click W3. [drawer/ReadMe](drawer/ReadMe) is that guide: needs, options, controls and settings for WinUAE.

What comes from the game goes into `game/`, `amiga/build/` and `amiga/out/`. Git ignores all three: please keep it that way.

## What is where

| Path | |
|---|---|
| `make_game.sh` | from a disc image to the finished drawer |
| `src/` | the runtime: memory, geometry unit, renderer, sound chip, movies, disc, BIOS calls, frame pacing |
| `ami/` | the Amiga side: screen, input, sound, start-up, message window |
| `tools/` | turns psxrecomp's output into lean C, fuses the hot routines, makes Amiga executables and icons |
| `test/`, `testexe/` | the same game without a screen on a PC and under qemu, and a small PS1 test scene of our own |
| `bench060/` | a timing model of a 68060 |
| `NOTES.md` | how it works, what was checked and how |

## Credits

- **Silverstreak**: idea, direction, testing
- **Claude**, Anthropic's AI model: programming
- **Matthew Stan**: psxrecomp, whose recompiler does the translating and whose runtime was the reference for the PlayStation hardware
- [Wipeout 3 Special Edition Recompiled](https://github.com/mstan/Wipeout-3-Special-Edition-Recomp), which this is a fork of
- The game: Psygnosis, Leeds, with The Designers Republic; published by Sony Computer Entertainment Europe in 2000

## Licence

psxrecomp is Copyright (c) 2026 Matthew Stan, under the PolyForm Noncommercial License 1.0.0: see [LICENSE-psxrecomp](LICENSE-psxrecomp). Parts of the
runtime follow its source, and the build uses its output, so the same terms go for everything in this folder: no commercial use.

WipEout 3 Special Edition is copyright 1999-2000 Psygnosis Ltd. and Sony Computer Entertainment Europe, now Sony Interactive Entertainment. WipEout,
Psygnosis and PlayStation are trademarks of their owners. This is an unofficial hobby project, not made, approved or supported by any of them, by
Matthew Stan or by Anthropic. It comes with no warranty of any kind.
