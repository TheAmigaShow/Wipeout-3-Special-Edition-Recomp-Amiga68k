/* PS1 movie decoder (MDEC), integer only. */
#include "hw.h"
#include "host.h"
static const uint8_t zag[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
static uint8_t qy[64], qc[64]; static int16_t sc[64]; static uint32_t cmdw, want, got; static uint32_t in[65536]; static uint32_t pos, end;      /* pos/end in halfwords */
static uint32_t mb[192]; static uint32_t mbn, mbp; uint32_t mdec_blocks;
static uint32_t pend_a, pend_n;
#define HW(i) ((i) & 1 ? in[(i) >> 1] >> 16 : in[(i) >> 1] & 0xFFFF)
static int block(int32_t *o, const uint8_t *qt)
{
    int32_t b[64], t[64]; int k = 0, i, x, y, q, v; uint32_t n; uint32_t rows = 0;
    for (i = 0; i < 64; i++) b[i] = 0;
    while (pos < end && HW(pos) == 0xFE00) pos++;
    if (pos >= end) return 0;
    n = HW(pos); pos++; q = n >> 10 & 63; v = ((int32_t)(n << 22) >> 22) * (q ? qt[0] : 2);
    for (;;) {
        if (v < -1024) v = -1024; if (v > 1023) v = 1023;
        i = q ? zag[k] : k; b[i] = v; if (v) rows |= 1u << (i >> 3);
        if (pos >= end) break;
        n = HW(pos); pos++; k += (n >> 10 & 63) + 1; if (k > 63) break;
        v = (int32_t)(n << 22) >> 22; v = q ? (v * qt[k] * q + 4) >> 3 : v * 2;
    }
    /* rows of coefficients that are all zero cost nothing */
    for (x = 0; x < 8; x++) for (y = 0; y < 8; y++) { int32_t s = 0; for (i = 0; i < 8; i++) if (rows >> i & 1) s += b[i * 8 + x] * (sc[i * 8 + y] >> 3); t[y * 8 + x] = (s + 0x800) >> 12; }
    for (y = 0; y < 8; y++) for (x = 0; x < 8; x++) { int32_t s = 0; for (i = 0; i < 8; i++) s += t[y * 8 + i] * (sc[i * 8 + x] >> 3); s = (s + 0x2000) >> 14; o[y * 8 + x] = s < -128 ? -128 : s > 127 ? 127 : s; }
    return 1;
}
AINL uint32_t c8(int32_t v) { return v < -128 ? 0 : v > 127 ? 255 : v + 128; }
static int macro(void)
{
    static int32_t cr[64], cb[64], yy[4][64]; int i, x, y, d = cmdw >> 27 & 3; uint8_t *o8 = (uint8_t *)mb; uint32_t flip = cmdw >> 26 & 1 ? 0x80 : 0;
    if (d < 2) { host_log("MDEC: grey mode not done\n"); pos = end; return 0; }
    if (!block(cr, qc) || !block(cb, qc)) return 0;
    for (i = 0; i < 4; i++) if (!block(yy[i], qy)) return 0;
    for (y = 0, i = 0; y < 16; y++) for (x = 0; x < 16; x++, i++) {
        int32_t l = yy[(y >> 3) * 2 + (x >> 3)][(y & 7) * 8 + (x & 7)], r = cr[(y >> 1) * 8 + (x >> 1)], b = cb[(y >> 1) * 8 + (x >> 1)];
        uint32_t R = c8(l + (359 * r >> 8)) ^ flip, G = c8(l + (-88 * b - 183 * r >> 8)) ^ flip, B = c8(l + (454 * b >> 8)) ^ flip;
        if (d == 2) { o8[(i * 3) ^ SW1] = R; o8[(i * 3 + 1) ^ SW1] = G; o8[(i * 3 + 2) ^ SW1] = B; }
        else ((u16a *)mb)[i ^ (SW2 >> 1)] = R >> 3 | G >> 3 << 5 | B >> 3 << 10 | (cmdw >> 25 & 1) << 15;
    }
    mbn = d == 2 ? 192 : 128; mbp = 0; mdec_blocks++; while (pos < end && HW(pos) == 0xFE00) pos++; return 1;
}
static int broken; static uint32_t since;                /* a frame that made no sense: hand out black rather than leave the game waiting */
static int drain(void)
{   /* serve a waiting DMA-out request; 1 = finished */
    if (!pend_n) return 0;
    while (pend_n) {
        if (mbp == mbn && !broken) { if (pos >= end) { since = ps_vblanks; return 0; } if (!macro()) { broken = 1; host_log("MDEC: damaged frame\n"); } }
        RAMW(pend_a) = broken ? 0 : mb[mbp++]; pend_a += 4; pend_n--; }
    return 1;
}
void mdec_events(void) { if (pend_n && got >= want && ps_vblanks - since > 5) { broken = 1; if (drain()) ps_dma_done(1); } }
void mdec_w(int reg, uint32_t v)
{
    if (reg) { if (v & 0x80000000u) { want = got = pos = end = mbp = mbn = pend_n = broken = 0; } return; }
    if (got < want) {
        in[got++] = v;
        if (got == want) switch (cmdw >> 29) {
        case 1: broken = 0; pos = 0; end = want * 2; mbp = mbn = 0; if (drain()) ps_dma_done(1); break;
        case 2: { int i; for (i = 0; i < 64; i++) { qy[i] = in[i >> 2] >> (i & 3) * 8; if (cmdw & 1) qc[i] = in[16 + (i >> 2)] >> (i & 3) * 8; } break; }
        case 3: { int i; for (i = 0; i < 64; i++) sc[i] = HW(i); break; } }
        return;
    }
    cmdw = v; got = 0; want = v >> 29 == 1 ? v & 0xFFFF : v >> 29 == 2 ? (v & 1 ? 32 : 16) : v >> 29 == 3 ? 32 : 0;
}
void mdec_in(uint32_t a, uint32_t n) { while (n--) { mdec_w(0, RAMW(a)); a += 4; } }
int mdec_out(uint32_t a, uint32_t n) { pend_a = a; pend_n = n; return drain(); }
uint32_t mdec_stat(void) { return (mbp == mbn && pos >= end ? 0x80000000u : 0) | (got < want || pos < end || mbp < mbn ? 0x20000000u : 0) | 0x18000000u | (cmdw >> 25 & 15) << 23; }
