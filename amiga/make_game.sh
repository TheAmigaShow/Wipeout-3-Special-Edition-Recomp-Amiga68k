#!/bin/bash
# make_game.sh DISC.cue
#
# From an image of your own disc to a finished drawer, out/WO3SE. It takes the European WipEout 3 Special Edition (SCES-02845) as BIN/CUE. Everything that comes from
# the game goes into ../game and ./build, which git ignores: W3 and those folders hold the game's own code, so please don't pass them on.
set -euo pipefail
CUE=$(realpath "${1:?usage: make_game.sh DISC.cue}"); cd "$(dirname "$0")"; A=$PWD; R=$(dirname "$A"); G=$R/game; J=$(nproc 2>/dev/null || echo 2)
for t in python3 gcc g++ cmake m68k-linux-gnu-gcc m68k-linux-gnu-ld m68k-linux-gnu-objdump; do command -v $t >/dev/null || { echo "missing: $t"; echo "On Debian or Ubuntu: apt install build-essential cmake ninja-build python3 python3-pyelftools gcc-m68k-linux-gnu"; exit 1; }; done
python3 -c 'import elftools' 2>/dev/null || { echo 'missing: the Python package pyelftools (apt install python3-pyelftools)'; exit 1; }
say() { echo; echo "== $*"; }
mkdir -p "$G"; cd "$G"

say "1/7 the program on the disc"
python3 "$A/tools/getexe.py" "$CUE" .

say "2/7 psxrecomp, by Matthew Stan"
E=$R/build-recompiler/psxrecomp-game
if [ ! -x "$E" ]; then [ -d "$R/psxrecomp/recompiler" ] || git -C "$R" submodule update --init psxrecomp; (cd "$R" && bash psxrecomp/tools/ci/build_emitters.sh) > emitters.log 2>&1 || { tail -20 emitters.log; exit 1; }; fi
cat "$R/seeds/ghidra_funcs.txt" "$A/seeds/extra.seeds" > main.seeds; rm -rf gen; "$E" SCES_028.45 --seeds main.seeds --out-dir gen --project-root "$R/psxrecomp" > gen.log 2>&1 || { tail gen.log; exit 1; }

# the routines that this port wraps or replaces (src/hle.c, src/smooth.c); the last one is in the menus
W=8015FA7C,800EE9CC,800EEA44,801422FC,80134DEC,80134D24,80135DD8,801727E8,80145CE0,801461C4,800F52DC,8013D0FC,801203F0
LO=800BF800 HI=800E0C24

say "3/7 a first build, to get at the menus: the game loads their code as it runs"
rm -rf lean1 obj1; python3 "$A/tools/leanify.py" gen lean1 --replace=$W; mkdir obj1; echo '#include "lean.h"
void o1_func_800C8458_ps1(CPUState *cpu) { (void)cpu; }' > lean1/lean_nomenu.c
F="-DCARD_SIM -O1 -fno-strict-aliasing -w -DSIM_TIME -I$A/src -Ilean1"; ls lean1/*.c | xargs -P "$J" -I{} sh -c "gcc $F -c {} -o obj1/\$(basename {} .c).o"
S=""; for f in rt hle smooth bios card cd mdec sio spu disc music gpu gte; do S="$S $A/src/$f.c"; done; gcc $F $S "$A/test/boot.c" "$A/test/cardsim.c" obj1/*.o -o boot1 -lm

say "4/7 running it up to the menus"
rm -f ram.bin; mkdir -p out1; DUMP=ram.bin VRAMRAW=vram.raw PAD=300:start,320:,400:start,420:,500:start,520: EVERY=100000 timeout 600 ./boot1 SCES_028.45 3000 out1 "$CUE" > boot1.log 2>&1 || true
[ -s ram.bin ] || { tail boot1.log; echo "it did not get to the menus"; exit 1; }
python3 "$A/tools/overlay_exe.py" ram.bin $LO $HI $LO SCES_028.45 NFE; rm -rf gen_nfe; "$E" NFE.EXE --seeds NFE.seeds --out-dir gen_nfe --project-root "$R/psxrecomp" > gen_nfe.log 2>&1 || { tail gen_nfe.log; exit 1; }

say "5/7 the game's code as plain C"
rm -rf lean3 lean1 obj1 boot1 ram.bin; python3 "$A/tools/leanify.py" gen lean3 gen_nfe:$LO:$HI --replace=$W,800C8458

say "6/7 compiling W3: a few minutes"
cd "$A"; bash ami/build_w3.sh all

say "7/7 the drawer, with icons in the game's own lettering"
D=out/WO3SE; rm -rf out/WO3SE out/WO3SE.info; mkdir -p $D; python3 tools/mkicon.py "$G/vram.raw" out; mv out/W3.info out/ReadMe.info $D/; cp out/W3 drawer/ReadMe LICENSE-psxrecomp $D/; ls -la out $D
echo; echo "Copy WO3SE and WO3SE.info from amiga/out to the Amiga and put your BIN/CUE into the drawer. Its ReadMe tells the rest."
