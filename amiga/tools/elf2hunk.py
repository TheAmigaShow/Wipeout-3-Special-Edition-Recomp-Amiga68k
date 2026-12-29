#!/usr/bin/env python3
"""Convert a statically linked m68k ELF (linked with -q / --emit-relocs using
link.ld) into an AmigaOS hunk executable.

Layout produced by link.ld:
  .text  (code + rodata + data)  at 0x00000000  -> HUNK_CODE  (hunk 0)
  .bss                            at 0x40000000  -> HUNK_BSS   (hunk 1)
  .chip  (optional, chip data)    at 0x60000000  -> HUNK_DATA|MEMF_CHIP (hunk 2)

Absolute R_68K_32 relocations become HUNK_RELOC32 entries.
PC-relative relocations must stay within one hunk (checked).
"""
import struct, sys
from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

HUNK_HEADER, HUNK_CODE, HUNK_DATA, HUNK_BSS, HUNK_RELOC32, HUNK_END = 0x3F3, 0x3E9, 0x3EA, 0x3EB, 0x3EC, 0x3F2
MEMF_CHIP_FLAG = 1 << 30

R_68K_32, R_68K_16, R_68K_8 = 1, 2, 3
R_68K_PC32, R_68K_PC16, R_68K_PC8 = 4, 5, 6

def main(src, dst):
    elf = ELFFile(open(src, 'rb'))
    hunks = []  # (name, type, addr, size, bytes or None, memflag)
    for name, htype, flag in (('.text', HUNK_CODE, 0), ('.bss', HUNK_BSS, 0), ('.chip', HUNK_DATA, MEMF_CHIP_FLAG)):
        s = elf.get_section_by_name(name)
        if s is None or s['sh_size'] == 0:
            continue
        data = None if htype == HUNK_BSS else bytearray(s.data())
        hunks.append(dict(name=name, type=htype, addr=s['sh_addr'], size=s['sh_size'], data=data, flag=flag, relocs={}))

    def hunk_of(addr, size_ok=True):
        for i, h in enumerate(hunks):
            if h['addr'] <= addr <= h['addr'] + h['size']:
                return i
        return None

    symtab = elf.get_section_by_name('.symtab')
    secaddr = {i: s['sh_addr'] for i, s in enumerate(elf.iter_sections())}
    secname = {i: s.name for i, s in enumerate(elf.iter_sections())}

    nrel = 0
    for rs in elf.iter_sections():
        if not isinstance(rs, RelocationSection):
            continue
        target_sec = elf.get_section(rs['sh_info'])
        if target_sec.name not in ('.text', '.chip'):
            if rs.num_relocations():
                if target_sec['sh_flags'] & 2:  # SHF_ALLOC
                    raise SystemExit(f'relocations into unexpected section {target_sec.name}')
            continue
        for r in rs.iter_relocations():
            rtype = r['r_info_type']
            off = r['r_offset']
            sym = symtab.get_symbol(r['r_info_sym'])
            shndx = sym['st_shndx']
            S = sym['st_value']
            A = r['r_addend']
            P = off
            src_h = hunk_of(P)
            if rtype == R_68K_32:
                val = (S + A) & 0xffffffff
                if shndx == 'SHN_ABS':
                    continue
                tgt = hunk_of(val)
                if tgt is None:
                    # symbol+addend may point slightly outside; use symbol's section
                    tgt = hunk_of(S)
                if tgt is None:
                    raise SystemExit(f'cannot place reloc target {val:#x} (sym {sym.name})')
                h = hunks[src_h]
                o = P - h['addr']
                struct.pack_into('>I', h['data'], o, (val - hunks[tgt]['addr']) & 0xffffffff)
                h['relocs'].setdefault(tgt, []).append(o)
                nrel += 1
            elif rtype in (R_68K_PC32, R_68K_PC16, R_68K_PC8):
                if shndx == 'SHN_ABS' or shndx == 'SHN_UNDEF':
                    continue
                if hunk_of(S) != src_h:
                    raise SystemExit(f'cross-hunk PC-relative reloc at {P:#x} to {sym.name}')
            elif rtype in (R_68K_16, R_68K_8):
                if shndx not in ('SHN_ABS',):
                    raise SystemExit(f'16/8-bit absolute reloc at {P:#x} to {sym.name}')
            elif rtype == 0:
                pass
            else:
                raise SystemExit(f'unhandled reloc type {rtype} at {P:#x}')

    out = bytearray()
    w = lambda v: out.extend(struct.pack('>I', v))
    w(HUNK_HEADER); w(0); w(len(hunks)); w(0); w(len(hunks) - 1)
    for h in hunks:
        w(((h['size'] + 3) // 4) | h['flag'])
    for i, h in enumerate(hunks):
        nlw = (h['size'] + 3) // 4
        if h['type'] == HUNK_BSS:
            w(HUNK_BSS); w(nlw)
        else:
            w(h['type']); w(nlw)
            d = bytes(h['data']) + b'\0' * (nlw * 4 - len(h['data']))
            out.extend(d)
            if h['relocs']:
                w(HUNK_RELOC32)
                for tgt, offs in sorted(h['relocs'].items()):
                    offs = sorted(offs)         # in groups well under 65536: AmigaOS's loader counts them in 16 bits
                    for k in range(0, len(offs), 0x4000):
                        g = offs[k:k + 0x4000]; w(len(g)); w(tgt)
                        for o in g:
                            w(o)
                w(0)
        w(HUNK_END)
    open(dst, 'wb').write(out)
    print(f'{dst}: ' + ', '.join(f"{h['name']}={h['size']}" for h in hunks) + f', {nrel} relocs')

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
