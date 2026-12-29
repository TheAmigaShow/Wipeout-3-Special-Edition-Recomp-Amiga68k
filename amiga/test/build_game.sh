# build_game.sh [all]: the game without a screen, for this machine (boot_host) and for a 68k under qemu (boot_68k), in ../game. "all" compiles the
# game's own code too. Pictures: test/race.sh
cd "$(dirname "$0")/.."; A=$PWD; cd ${GAME:-../game}; mkdir -p ohost3 o683
F="-DCARD_SIM -O2 -fno-strict-aliasing -w -DSIM_TIME -I$A/src -Ilean3 $X"; S="$A/test/boot.c $A/test/cardsim.c"; for f in rt hle smooth bios card cd mdec sio spu disc music gpu gte; do S="$S $A/src/$f.c"; done
[ "$1" = all ] && { ls lean3/*.c | xargs -P 4 -I{} sh -c "gcc $F -c {} -o ohost3/\$(basename {} .c).o; m68k-linux-gnu-gcc -m68040 -mnobitfield -fomit-frame-pointer $F -c {} -o o683/\$(basename {} .c).o"; }
gcc $F $S ohost3/lean_*.o -o boot_host -lm 2>&1 | grep -E 'rror|undefined' | sort -u | head; m68k-linux-gnu-gcc -m68040 -Wa,--register-prefix-optional -mnobitfield -fomit-frame-pointer -static $F $S $A/src/*68.S o683/lean_*.o -o boot_68k -lm 2>&1 | grep -E 'rror|undefined' | sort -u | head
