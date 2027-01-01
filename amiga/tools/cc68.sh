#!/bin/sh
# cc68.sh OUT.o FILE.c COMPILER FLAGS...: compile for the 68k, with the shifts turned into ones that emulated processors are quick at (see shifts68.py)
o=$1; c=$2; shift 2; "$@" -S "$c" -o "$o.s" || exit 1
if [ -n "$NOSHIFTS" ]; then mv "$o.s" "$o.t"; else python3 "$(dirname "$0")/shifts68.py" "$o.s" "$o.t" > /dev/null || exit 1; fi
m68k-linux-gnu-gcc -m68060 -c -x assembler "$o.t" -o "$o" && rm -f "$o.s" "$o.t"
