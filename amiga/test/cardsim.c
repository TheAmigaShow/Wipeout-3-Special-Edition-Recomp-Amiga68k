/* A make-believe AmiGUS: the wavetable registers as its published register map has them, playing at 44.1 kHz.
 * It is fussier than the card: anything the map doesn't allow, or sound that was never sent, is counted. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
void spu_card_init(void);
static uint8_t *mem, *sent; static uint32_t addr, high; static int bank, irq; static unsigned master[2], jam;
static struct { uint32_t start, loop, end, rate; unsigned ctrl, vl, vr; int on; uint64_t pos; } v[32];     /* pos: bytes << 32 from the bottom of memory */
unsigned card_writes, card_reads, card_bad, card_unsent, card_clips, card_starts; double card_playing;
static void bad(const char *w, unsigned a) { if (card_bad++ < 5) printf("card: %s (%x)\n", w, a); }
static void need(void) { if (!mem) { mem = calloc(1 << 25, 1); sent = calloc(1 << 25, 1); jam = getenv("JAM") ? atoi(getenv("JAM")) : 0; spu_card_init(); } }
static void reg(int o, uint32_t x)
{
#define HI(f) v[bank].f = (v[bank].f & 0xFFFF) | (x & 0x7FFF) << 16
#define LO(f) v[bank].f = (v[bank].f & 0xFFFF0000u) | x
    card_writes++;
    switch (o) {
    case 0: if (x & 0x8000) irq |= x & 0x7FFF; else irq &= ~x; break;
    case 0x10: high = x; break;
    case 0x12: if (addr + 4 > 1u << 25) { bad("memory address", addr); break; } if (jam && rand() % jam == 0) { irq |= 0x100; break; }     /* JAM=n: one long in n gets lost */
        mem[addr] = high >> 8; mem[addr + 1] = high; mem[addr + 2] = x >> 8; mem[addr + 3] = x; memset(sent + addr, 1, 4); addr += 4; break;
    case 0x14: if (x > 0x1FF) bad("address high", x); addr = (addr & 0xFFFF) | x << 16; break; case 0x16: if (x & 3) bad("address not on a long", x); addr = (addr & 0xFFFF0000u) | (x & 0xFFFC); break;
    case 0x18: break; case 0x1E: if (x > 31) bad("voice", x); bank = x & 31; break;
    case 0x20: if (x & 0x3FC8) bad("control bits", x); if (x & 0x8000 && !(v[bank].ctrl & 0x8000)) { v[bank].on = 1; card_starts++; if (v[bank].end < v[bank].start) bad("ends before it starts", v[bank].end); } if (!(x & 0x8000)) v[bank].on = 0; v[bank].ctrl = x; break;
    case 0x22: HI(start); break; case 0x24: LO(start); if (x & 1) bad("odd start", x); v[bank].pos = (uint64_t)v[bank].start << 32; break;
    case 0x26: HI(loop); break; case 0x28: LO(loop); if (x & 1) bad("odd loop", x); break; case 0x2A: HI(end); break; case 0x2C: LO(end); if (x & 1) bad("odd end", x); break;
    case 0x2E: HI(rate); break; case 0x30: LO(rate); if (v[bank].rate > 0x3FFFFFFF) bad("rate", v[bank].rate); break; case 0x32: v[bank].vl = x; break; case 0x34: v[bank].vr = x; break;
    case 0x40: master[0] = x; break; case 0x42: master[1] = x; break; default: bad("no such register", o); }
}
void card_w16(int o, uint32_t x) { need(); if (x > 0xFFFF) bad("16-bit write of", x); reg(o, x & 0xFFFF); }
void card_w32(int o, uint32_t x) { need(); reg(o, x >> 16); reg(o + 2, x & 0xFFFF); }
uint32_t card_r16(int o) { need(); card_reads++; if (o) bad("read of", o); return irq; }
void card_play(int16_t *out, int n)       /* adds the card's voices to the stream */
{
    int i, k; need();
    for (; n; n--, out += 2) {
        int64_t l = 0, r = 0; for (i = 0; i < 32; i++) if (v[i].on) {
            uint32_t p = v[i].pos >> 32 & ~1u, q = p + 2; int s, t, f = (v[i].pos >> 17 & 0xFFFF); if (!(v[i].ctrl & 1)) { bad("8-bit", i); continue; } if (q > v[i].end) q = v[i].ctrl & 2 ? v[i].loop : p;
            if (!sent[p] || !sent[q]) { if (v[i].vl | v[i].vr) card_unsent++; } card_playing++;
            s = (int16_t)(mem[p] << 8 | mem[p + 1]); t = (int16_t)(mem[q] << 8 | mem[q + 1]); s += (t - s) * f >> 16; l += (int64_t)s * v[i].vl >> 16; r += (int64_t)s * v[i].vr >> 16;
            v[i].pos += (uint64_t)(v[i].rate / 1073741824.0 * 192000 / 44100 * 2 * 4294967296.0);
            while (v[i].on && (uint32_t)(v[i].pos >> 32) >= v[i].end + 2) { if (v[i].ctrl & 2) v[i].pos -= (uint64_t)(v[i].end + 2 - v[i].loop) << 32; else v[i].on = 0; } }
        l = out[0] + (l * master[0] >> 16); r = out[1] + (r * master[1] >> 16); if (l != (int16_t)l || r != (int16_t)r) card_clips++;
        out[0] = l > 32767 ? 32767 : l < -32768 ? -32768 : l; out[1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r; }
}
