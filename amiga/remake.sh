# remake.sh: the test scene, from its source to the same 400 pictures on this machine and on a 68k. Needs mipsel-linux-gnu-gcc and qemu-m68k
set -e
cd "$(dirname "$0")"; R=$(realpath ..); E=${EMIT:-$R/build-recompiler/psxrecomp-game}; mkdir -p build/lean out/h
(cd testexe; bash build.sh; rm -rf gen; $E TEST.EXE --seeds seeds.txt --out-dir gen --project-root $R/psxrecomp > ../build/gen.log 2>&1)
python3 tools/leanify.py testexe/gen build/lean; python3 -c "
d=open('testexe/TEST.EXE','rb').read()[2048:]; open('build/exe.inc','w').write(','.join(map(str,d)))"
SRC="test/scene_host.c src/nohw.c src/rt.c src/gpu.c src/gte.c build/lean/lean_00.c build/lean/lean_table.c"
gcc -O2 -w -fno-strict-aliasing -DCOUNT_GUEST -Isrc -Ibuild -Ibuild/lean $SRC -o build/scene_host
m68k-linux-gnu-gcc -m68040 -Wa,--register-prefix-optional -O2 -fomit-frame-pointer -w -static -DCOUNT_GUEST -Isrc -Ibuild -Ibuild/lean $SRC src/gpu68.S -o build/scene_68k
rm -f out/h/*; ./build/scene_host 400 out/h; qemu-m68k -cpu m68040 ./build/scene_68k 400
