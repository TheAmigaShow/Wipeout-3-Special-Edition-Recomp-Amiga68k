# How it works, and what was checked

Notes made along the way, newest facts last. Dates are 2026.

| Path | What it is |
|---|---|
| `tools/leanify.py` | turns psxrecomp-game output into lean C |
| `src/lean.h`, `src/rt.c` | guest memory (word-swapped), DMA, registers, dispatch |
| `src/gte.c`, `src/gte.h` | geometry unit in 32-bit integer maths |
| `src/gpu.c`, `src/gpu68.S` | 16-bit integer software renderer; triangle rows in 68k assembly |
| `src/spu.c`, `src/spu68.S` | PS1 sound chip, integer only; voice mixer in 68k assembly |
| `src/music.c`, `src/disc.c` | CD music and movie sound streaming, BIN/CUE reader |
| `src/blit68.S` | scales and converts a finished frame for the RTG screen |
| `ami/w3.c`, `ami/sound.c` | the Amiga program: screen, input, clock; AHI player and disc reader processes |
| `test/screens.c`, `test/screens.sh` | a make-believe graphics card that tries every screen mode and pixel format; it includes the screen part of `ami/w3.c` as `snip.inc`, and wants pictures as 1024-wide raw 15-bit files |
| `testexe/` | original PS1 test scene and its build script |
| `tools/mkicon.py` | makes the Workbench icons, lettered in the game's font out of a dump of your own running game |
| `test/` | geometry comparison, stock-code comparison, scene runner |
| `ami/` | Amiga benchmark and build script |

Test status (25 Dec 2026)
- geometry: 3,000,000 random cases on x86 and 400,000 on 68k, no differences from psxrecomp's gte.cpp
- scene: 400 frames, same pixel hash from stock psxrecomp code, lean x86 and lean 68k
- cost: about 2.4 68k instructions per PS1 instruction in the test scene's own code

Real game (SCES-02845), 26 Dec 2026
- plays movies, all front-end menus, and races (Porto Kora tested) from the disc's own files
- PC and 68k builds reach identical screen memory and RAM after 2,700 vertical blanks, including a race
- race: 25 frames a second (PAL), about 2,100 polygons and 250,000 pixels a frame, about 500,000 PS1 instructions of work
- the Amiga program runs the same race under vamos in TEST mode

How the game build goes (`make_game.sh`)
1. `tools/getexe.py` copies SCES_028.45 off the disc image
2. psxrecomp-game translates it, with the original project's seeds plus `seeds/extra.seeds` (hand-written assembly reached by computed jumps)
3. the menus' code is loaded by the game as it runs, to 0x800BF800-0x800E0C24. A first build runs up to there on the PC and writes its memory to a
   file; `tools/overlay_exe.py` makes a program of that part, which is translated too
4. `tools/leanify.py` turns both into plain C, `tools/hot.py` fuses the routines that matter most, and `ami/build_w3.sh` compiles the lot
5. `tools/mkicon.py` letters the icons from that first run's video memory

Sound and speed, 27 Dec 2026
- sound chip: 0 of 7.4 million samples of a race differed from psxrecomp's spu.c (with three hardware behaviours
  corrected in a copy of it: block carry-over, pitch 0, pitch limit); the final mixer keeps more precision and
  differs by at most 10 steps of 16 bits
- Movie audio decoder: 12 million samples of random sectors, no
  differences from psxrecomp's cdrom.c, but never run on a real disc image
- drawing: own test scene still hashes the same as stock psxrecomp (d1db08d3); in a race 98.5% of pixels match the
  exact renderer, 1.4% are one step of 32 out (lit textures use one light per run), 0.003% more than two
- a race, sound included, takes 1.8 times less processor time than before (68k build under qemu)
- `test/live.c` runs the game in real time with the sound and disc tasks as threads: no gaps

68060 study and fixes, 27 Dec 2026
- `bench060/` runs the real-time build in a 68060 timing model: Musashi (m68k core, from the machine68k Python package, not
  included: put its sources in `bench060/cpu`) plus dual issue, register stalls, a branch cache and two 8 KB caches. Race at 100 MHz: 2.4 to 4.3 frames
  a second depending on the card. The model has not been checked against a real 68060
- fixed through it: a second disc sector could replace one still being read; a byte write to the DMA interrupt register
  acknowledged other channels; both could hang the intro movies when running behind
- `src/hle.c`: the library's wait for a vertical blank now sleeps instead of counting loops
 
- `tools/hot.py`: a second pass over the recompiled code for the routines that do most of the work. `tools/hot.txt` lists them in groups;
  each group becomes one C function with the guest registers in local variables and no range check on memory (RAM and the scratchpad sit in
  one block, 8 MB apart, see `src/hot.h`). Build the test programs with `HOT_CHECK` to have every assumption checked as it runs
- `tools/lint68.py`: GCC 13 for the 68k can use d0 after a call as if the call had kept it. This looks through object files for that; the
  build stops if it finds one
- `src/smooth.c`: races keep real time on slow machines by leaving pictures out, and at 30 or uncapped it draws
  in-between pictures by running the drawing half of a race step again with everything placed between its last two
  positions. It wraps these functions of the game: `--replace=8015FA7C,800EE9CC,800EEA44,801422FC,80134DEC,80134D24,80135DD8,801727E8,80145CE0,801461C4,800F52DC,8013D0FC,801203F0`,
  and `800C8458` in the menu overlay (`o1_`), where the Frame Rate line is
- each host supplies `host_show()`; `test/live.c` and `test/boot.c` take `RATE=25`, `30` or `0` (uncapped), and `live.c` also `LAG=`
  (a file of made-up delays). Build with `SMOOTH_TEST` to draw every step twice, at its start and at its end; the first should match the step before
- `src/cdpad.h`: a CD32 pad laid out as a PlayStation one

Memory card, second pad and split screen work too, from a real disc image.


## Screens

`W3 HIGH`, `800` and `1024` give the picture area a memory of its own (`gpu_high`, `gpu_hw`, `gpu_hh` in `src/gpu.c`): commands that draw there are enlarged from 512x256 as they are carried out, triangles to a sixteenth of a pixel, lettering by whole numbers of pixels and line by line (`letter()`, `setline()`), other flat graphics averaged by coverage; the game's own reads of the picture are answered from it. That memory is in the screen's own 16-bit format (R5G6B5 in either byte order, `gpu_bytes()`), so showing it is a plain copy; `native()` and `ps1()` convert single pixels. Lettering, signs and dials are worked out once, as runs of pixels, and kept (`Piece`, `oldpiece()`, `play()`). The test programs take `HIGH=640`, `800` or `1024`.

`W3 LOW` draws 320x256 inside the game (`gpu_narrow`: everything the game puts in a 512-wide picture is squeezed to 5/8 as it is drawn, with upright lettering averaged by coverage). `W3 WIDE` shows 512x256 pixel for pixel, `W3 TALL` doubles every second line to 384. All screens are 16-bit (5-6-5 first, then 15-bit); anything else is refused.

## AGA

`W3 AGA` (and `W3` without a graphics card) draws as `LOW` does and shows that on the Amiga's own chips, from `ami/aga.h`:

- `src/ham8.c` turns the 320x256 picture into a byte a pixel. Up to 256 colours are shown as they are, which covers the menus. Anything else becomes HAM8,
  one HAM pixel for each of the game's. The 64 base colours come from the places where a picture changes abruptly, and are chosen anew about once a second
  or when they stop fitting. On 500 race pictures it is 40 dB from the 15-bit original.
- Mikael Kalms' `c2p1x1_8_c5_040` (`ami/c2p68.S`, public domain) writes the bitplanes: 80 KB of chip memory a picture. His RGB-triplet HAM8 routines need
  a super-hires screen, 200 KB a picture and most of the chip bus, for a picture that came out no better here.
- A small screen of our own takes the keyboard. What is shown is one of two copper lists, each with its own bitplanes and colours, so the two always
  change together. A HAM8 screen from Intuition worked too, but AROS got its bitplane fetch wrong at times.

In WinUAE with the JIT the conversion takes about 3 ms of a 10 ms picture.

## The options menu

`ami/menu.h`. It comes up if W3 is started from its icon or from a Shell without any words, on a screen of its own: 640x480 on the graphics card, in the
mode that the game uses for `NORMAL`, or else 640x256 on the Amiga's chips, where each line is shown once instead of twice. AGA as the last choice opens it
there as well. Everything is drawn with `RectFill()`, so that it works on any screen.

- The lettering is the game's own. `tools/mkfont.py` cuts it out of the video memory that `make_game.sh` saves and writes `game/menufont.h`, which is
  therefore not in this repository. The large letters are shown twice as wide. The small ones touch each other in the original, so the tool looks for the
  lightest gaps that leave the right number of letters, and makes them a fifth wider. The font has no comma or apostrophe: those are made from the full stop.
- `look_around()` asks for every screen mode, for AGA and for an AmiGUS. Whatever is missing is greyed out and can't be started.
- `W3-settings.txt` has one line for each choice. `RATE` stays first, where earlier versions look for it. The frame rate in the game's own menu is the same.
- `W3 GO`, or `MENU=OFF` in the icon, starts with what was chosen last. Other words or tooltypes then override that.

## AmiGUS

`W3 AMIGUS` plays the 24 voices on the card (`src/spu_card.inc`), written from the AmiGUS project's published register map and `amigus.library` interface. The processor only follows each voice and sends changes 50 times a second. `test/cardsim.c` is a simulated card for the PC and 68k test builds (`-DCARD_SIM`, then `CARD=1`; `JAM=n` loses one longword in n). It has not run on a real card.

## Saving

`src/card.c` answers the BIOS's memory card calls from standard 128 KB card images (`W3-card1.mcd`, and `W3-card2.mcd` if present). `test/cardtest.c` checks it on its own; `test/boot.c` also has a test autopilot that can drive a whole race: `AUTO=1 FLIP=1 AFROM=2300 ATO=10900`.

## Two players

A second pad is fitted when `host_pads` is 2 (`W3 TWO` or `W3 PADS`; `PAD2=` in the test builds).

## WinUAE's JIT

It hands bitfield instructions, divisions and branches on overflow to its interpreter. W3 is therefore compiled with `-mnobitfield`, counts leading zeros
with a table (`clz()` in `src/lean.h`), looks at the rotation matrix once when it changes instead of checking every sum (`gte_rot` in `src/gte.h`), and
uses one division for all of a triangle's gradients in `HIGH`. That took about 150,000 interpreted instructions a picture down to 19,000: 6% faster, 13% in
`HIGH`, and 2 to 4% faster on the simulated 68060. A race needs more translated code than an 8 MB JIT cache holds.

It is also very slow at anything that makes it look after the X flag or fetch flags back from memory: a shift by a count in a register, any shift to the
left, `ADDX`, `BTST`. GCC uses these in nearly every loop. `tools/shifts68.py` goes over GCC's output (by way of `tools/cc68.sh`) and puts other
instructions with the same result in their place: two shifts by a constant, `SWAP`, a rotation and a mask, an addition, an `AND` for a bit test. It
leaves a shift alone if X is settled again before the next branch, since the JIT then ignores it. `tools/shifts68.py --test` tries every replacement it
knows. The drawing loops in `src/gpu68.S` are written the same way, with few branches: each ends a block, and all registers go to memory and back there.

Before and after these changes, which came with version 1.1, the same 500 pictures of a race were drawn in turn as fast as they would go, in WinUAE with
the JIT: 72 and 108 a second in `HIGH`, 115 and 143 in `NORMAL`, 109 and 149 in `LOW`. On the simulated 68060 `HIGH` takes 10% less time.

## Icons

Black letters from the game's own font, so they are made at build time from your disc and are not in this repository. Each file has a four-colour picture
for Workbench 2 and 3 and a frameless colour one (OS 3.5 format).
