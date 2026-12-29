set -e
cd "$(dirname "$0")/.."; O=build/ami; mkdir -p $O out
CC="m68k-linux-gnu-gcc -m68040 -O2 -fomit-frame-pointer -ffreestanding -fno-builtin -fno-pic -fno-common -fno-asynchronous-unwind-tables -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-strict-aliasing -w -Iami -Isrc -Ibuild -Ibuild/lean"
for f in ami/bench.c ami/minilib.c src/nohw.c src/rt.c src/gpu.c src/gte.c build/lean/lean_00.c build/lean/lean_table.c; do $CC -c $f -o $O/$(basename $f .c).o; done
for f in ami/startup.S ami/stack.S src/gpu68.S; do m68k-linux-gnu-gcc -m68040 -Wa,--register-prefix-optional -c $f -o $O/$(basename $f .S).o; done
m68k-linux-gnu-ld -q -T tools/link.ld -o $O/W3Bench.elf $O/startup.o $O/bench.o $O/minilib.o $O/stack.o $O/nohw.o $O/rt.o $O/gpu.o $O/gpu68.o $O/gte.o $O/lean_00.o $O/lean_table.o $(m68k-linux-gnu-gcc -m68040 -print-libgcc-file-name)
python3 -I tools/elf2hunk.py $O/W3Bench.elf out/W3Bench; ls -la out/W3Bench
