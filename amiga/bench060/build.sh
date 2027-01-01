# the game for a bare 68060; "all" recompiles the game's own code too
cd "$(dirname "$0")/.."; G=${GAME:-../game}; O=build/w060; mkdir -p $O; CC="m68k-linux-gnu-gcc -m68060 -mnobitfield -O2 -fomit-frame-pointer -ffreestanding -fno-builtin -fno-pic -fno-common -fno-asynchronous-unwind-tables -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-strict-aliasing -w -Iami -Isrc -Ibuild -I$G/lean3 $X"
C=tools/cc68.sh; [ "$1" = all ] && ls $G/lean3/*.c | xargs -P 2 -I{} sh -c "$C $O/\$(basename {} .c).o {} $CC"
for f in bench060/m060.c src/rt.c src/hle.c src/smooth.c src/bios.c src/card.c src/cd.c src/mdec.c src/sio.c src/spu.c src/disc.c src/music.c src/gpu.c src/gte.c; do $C $O/$(basename $f .c).o $f $CC 2>&1 | grep -iE "error"; done
for f in src/*68.S; do m68k-linux-gnu-gcc -m68060 -Wa,--register-prefix-optional $X -c $f -o $O/$(basename $f .S).o; done
m68k-linux-gnu-ld -q -static -Ttext=0x10000 -e _start -o $O/m060.elf $O/m060.o $O/rt.o $O/hle.o $O/smooth.o $O/bios.o $O/card.o $O/cd.o $O/mdec.o $O/sio.o $O/spu.o $O/*68.o $O/disc.o $O/music.o $O/gpu.o $O/gte.o $O/lean_*.o $(m68k-linux-gnu-gcc -m68060 -print-libgcc-file-name) 2>&1 | grep -vE 'warning|NOTE' | head
python3 bench060/table.py $O/m060.elf /tmp/m060.tab | cut -c1-60
