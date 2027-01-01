# builds W3 from the recompiled code in ../game/lean3 (or $GAME/lean3); "all" compiles that code too. The result contains the game's code: keep it
# to yourself. make_game.sh does everything from the disc image on
cd "$(dirname "$0")/.."; G=${GAME:-../game}; O=build/w3; mkdir -p $O out
CC="m68k-linux-gnu-gcc -m68040 -mnobitfield -O2 -fomit-frame-pointer -ffreestanding -fno-builtin -fno-pic -fno-common -fno-asynchronous-unwind-tables -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-strict-aliasing -w -Iami -Isrc -Ibuild -I$G -I$G/lean3"
# the options menu's lettering, from the game's own: its video memory with the menus up is from make_game.sh
[ -f $G/menufont.h ] || python3 tools/mkfont.py $G/vram.raw $G/menufont.h || exit 1
# the routines that matter most, fused: tools/hot.txt says which
python3 tools/hot.py $G/lean3 tools/hot.txt > $O/hot.txt || exit 1
[ "$1" = all ] || tools/cc68.sh $O/lean_hot.o $G/lean3/lean_hot.c $CC
[ "$1" = all ] && ls $G/lean3/*.c | xargs -P 4 -I{} sh -c "tools/cc68.sh $O/\$(basename {} .c).o {} $CC"
for f in ami/w3.c ami/sound.c ami/minilib.c src/rt.c src/hle.c src/smooth.c src/bios.c src/card.c src/cd.c src/mdec.c src/sio.c src/spu.c src/disc.c src/music.c src/gpu.c src/gte.c src/ham8.c; do tools/cc68.sh $O/$(basename $f .c).o $f $CC 2>&1 | grep -iE "error"; done
for f in ami/startup.S ami/stack.S ami/c2p68.S src/*68.S; do m68k-linux-gnu-gcc -m68040 -Wa,--register-prefix-optional -c $f -o $O/$(basename $f .S).o; done
# a fault in GCC 13 for the 68k (see src/hot.h): stop if it has struck
python3 tools/lint68.py m68k-linux-gnu-objdump $([ "$1" = all ] && ls $O/lean_*.o | grep -v table || echo $O/lean_hot.o) $O/gpu.o $O/gte.o $O/rt.o $O/smooth.o > $O/lint.txt || exit 1; grep -q '^0 places' $O/lint.txt || { cat $O/lint.txt; exit 1; }
m68k-linux-gnu-ld -q -T tools/link.ld -o $O/W3.elf $O/startup.o $O/w3.o $O/sound.o $O/minilib.o $O/stack.o $O/rt.o $O/hle.o $O/smooth.o $O/bios.o $O/card.o $O/cd.o $O/mdec.o $O/sio.o $O/spu.o $O/*68.o $O/disc.o $O/music.o $O/gpu.o $O/gte.o $O/ham8.o $O/lean_*.o $(m68k-linux-gnu-gcc -m68040 -print-libgcc-file-name) 2>&1 | grep -vE 'warning|NOTE' | head
python3 -I tools/elf2hunk.py $O/W3.elf out/W3 && ls -la out/W3
