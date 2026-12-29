set -e
mipsel-linux-gnu-gcc -EL -march=mips1 -mabi=32 -mfp32 -msoft-float -mno-abicalls -fno-pic -G0 -O2 -ffreestanding -fno-builtin -nostdlib -fno-toplevel-reorder -fno-strict-aliasing -w -Wl,-T,link.ld -Wl,--build-id=none test.c -o test.elf
mipsel-linux-gnu-objcopy -O binary test.elf test.bin
python3 - <<'P'
import struct,subprocess
d=open('test.bin','rb').read(); d+=b'\0'*((-len(d))%2048)
nm={l.split()[2]:int(l.split()[0],16) for l in subprocess.check_output(['mipsel-linux-gnu-nm','test.elf'],text=True).splitlines()}
h=bytearray(2048); h[0:8]=b'PS-X EXE'; struct.pack_into('<IIII',h,0x10,nm['start'],0,0x80010000,len(d)); struct.pack_into('<II',h,0x30,0x801FFF00,0)
open('TEST.EXE','wb').write(h+d)
open('seeds.txt','w').write('\n'.join('0x%08X'%nm[k] for k in('start','init','frame'))+'\n')
open('../src/test_addr.h','w').write('#define PS_INIT 0x%08Xu\n#define PS_FRAME 0x%08Xu\n#define PS_LOAD 0x80010000u\n#define PS_SIZE 0x%Xu\n'%(nm['init'],nm['frame'],len(d)))
print({k:hex(v) for k,v in nm.items() if k in('start','init','frame','ot','pkt')},len(d))
P
