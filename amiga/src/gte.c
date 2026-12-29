/* PS1 geometry unit in 32-bit integer maths, for 68k.
 *
 * The hardware sums TR*4096 + R.V in 44 bits. TR*4096 has 12 zero low bits, so
 *     (TR*4096 + R.V) >> 12  ==  TR + (R.V >> 12)      exactly,
 * and only R.V itself has to fit 32 bits. With the game's matrices it always
 * does: they are looked at when they change. For others the adds are checked
 * and an overflow is corrected exactly.
 * The perspective divide uses the hardware's reciprocal table and splits its
 * 17x18-bit product in two, so no 64-bit multiply (which traps on an 060). */
#include "lean.h"
typedef int16_t s16a __attribute__((may_alias));
#if SW2
#define LO(p) (((const s16a *)(p))[1])
#define HI(p) (((const s16a *)(p))[0])
#else
#define LO(p) (((const s16a *)(p))[0])
#define HI(p) (((const s16a *)(p))[1])
#endif
#define NOINL __attribute__((noinline))

/* returns (a*x+b*y+c*z)>>12, *low = the sum modulo 2^32.
 * The true sum needs at most 33 bits. If exactly one of the two adds overflows,
 * the lost sign bit is the inverse of bit 31, so flipping the top 12 bits of
 * the shifted value gives the exact answer; two overflows cancel out. */
AINL int32_t dot12(int a, int b, int c, int x, int y, int z, int32_t *low)
{
    int32_t p = (int16_t)a * (int16_t)x, q = (int16_t)b * (int16_t)y, r = (int16_t)c * (int16_t)z, s = p, h;
#ifdef __mc68000__
    __asm__("add.l %2,%0\n\tjvs 1f\n\tadd.l %3,%0\n\tjvs 2f\n\tmove.l %0,%1\n\tasr.l %4,%1\n3:\n"
            "\t.subsection 1\n1:\tadd.l %3,%0\n\tjvs 4f\n2:\tmove.l %0,%1\n\tasr.l %4,%1\n\teor.l #0xFFF00000,%1\n\tjra 3b\n"
            "4:\tmove.l %0,%1\n\tasr.l %4,%1\n\tjra 3b\n\t.previous"
            : "+&d"(s), "=&d"(h) : "dmi"(q), "dmi"(r), "d"(12) : "cc");
#else
    int o = __builtin_add_overflow(s, q, &s); o ^= __builtin_add_overflow(s, r, &s);
    h = s >> 12; if (o) h ^= 0xFFF00000;
#endif
    *low = s; return h;
}
AINL int addo(int32_t a, int32_t b, int32_t *s) { int32_t r = (int32_t)((uint32_t)a + (uint32_t)b); *s = r; return ((a ^ r) & (b ^ r)) < 0; }
/* the same as dot12 where no sum can leave 32 bits */
AINL int32_t dot12s(int a, int b, int c, int x, int y, int z, int32_t *low)
{ int32_t s = (int16_t)a * (int16_t)x + (int16_t)b * (int16_t)y + (int16_t)c * (int16_t)z; *low = s; return s >> 12; }
int gte_rot = 1;
static int32_t am(int v) { v = (int16_t)v; return v < 0 ? -v : v; }
static NOINL void look_rot(const uint32_t *k)
{ gte_rot = am(LO(k)) + am(HI(k)) + am(LO(k + 1)) > 65535 || am(HI(k + 1)) + am(LO(k + 2)) + am(HI(k + 2)) > 65535 || am(LO(k + 3)) + am(HI(k + 3)) + am(LO(k + 4)) > 65535 ? 2 : 0; }
const uint8_t clz8[256] = { 8, 7, 6, 6, 5, 5, 5, 5, 4, 4, 4, 4, 4, 4, 4, 4,
#define X16(n) n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n
    X16(3), X16(2), X16(2), X16(1), X16(1), X16(1), X16(1), X16(0), X16(0), X16(0), X16(0), X16(0), X16(0), X16(0), X16(0) };
#define ROW1(k) LO(k), HI(k), LO((k) + 1)
#define ROW2(k) HI((k) + 1), LO((k) + 2), HI((k) + 2)
#define ROW3(k) LO((k) + 3), HI((k) + 3), LO((k) + 4)

AINL int32_t clampf(int32_t v, int32_t lo, int32_t hi, uint32_t bit, uint32_t *f)
{ if (UNLIKELY(v < lo)) { *f |= bit; return lo; } if (UNLIKELY(v > hi)) { *f |= bit; return hi; } return v; }
#define IRC(v, n, lm) clampf(v, (lm) ? 0 : -32768, 32767, 1u << (25 - (n)), &f)
#define ERR(f) (((f) & 0x7F87E000u) ? (f) | 0x80000000u : (f))
#define ADDW(a, b) ((int32_t)((uint32_t)(a) + (uint32_t)(b)))

static const uint8_t unr[257] = {
#include "unr.inc"
};
/* H/SZ in 1.16, saturated to 0x1FFFF */
AINL uint32_t persp(uint32_t h, uint32_t sz, uint32_t *f)
{
    if (UNLIKELY(sz * 2 <= h)) { *f |= 1u << 17; return 0x1FFFF; }
    int sh = sz >= 256 ? clz8[sz >> 8] : 8 + clz8[sz];
    uint32_t n = h << sh, d = (sz << sh) | 0x8000;
    int32_t x = 0x101 + unr[((d & 0x7FFF) + 0x40) >> 7];
    int32_t t = (0x80 - (int32_t)d * x) >> 8;
    uint32_t r = (uint32_t)(x * (131072 + t) + 0x80) >> 8;
    uint32_t q = (n * (r >> 8) + ((n * (r & 255) + 32768) >> 8)) >> 8;
    return q > 0x1FFFF ? 0x1FFFF : q;
}
static int32_t NOINL proj64(int32_t of, int32_t ir, uint32_t hd) { int64_t v = ((int64_t)of + (int64_t)ir * (int32_t)hd) >> 16; return v > 0x7FFF ? 0x7FFF : v < -0x7FFF ? -0x7FFF : (int32_t)v; }
AINL int32_t proj(int32_t of, int32_t ir, uint32_t hd)
{
    int32_t e = hd, base = 0, s;
    if (UNLIKELY(e & 0x10000)) { e -= 0x10000; base = ir; }
    if (UNLIKELY(addo(of, ir * e, &s))) return proj64(of, ir, hd);
    return base + (s >> 16);
}

AINL uint32_t rtp_(CPUState *c, const uint32_t *v, int sf, int lm, int last, uint32_t f, const int big)
{
    uint32_t *d = c->gte_data; const uint32_t *k = c->gte_ctrl;
    int x = LO(v), y = HI(v), z = LO(v + 1);
    int32_t s1, s2, s3;
#define DOT(r, s) (big ? dot12(r, x, y, z, s) : dot12s(r, x, y, z, s))
    int32_t m1 = ADDW(k[5], DOT(ROW1(k), &s1));
    int32_t m2 = ADDW(k[6], DOT(ROW2(k), &s2));
    int32_t m3 = ADDW(k[7], DOT(ROW3(k), &s3)), z3 = m3;
    if (!sf) { m1 = ADDW(k[5] << 12, s1); m2 = ADDW(k[6] << 12, s2); m3 = ADDW(k[7] << 12, s3); }
    int32_t i1 = IRC(m1, 1, lm), i2 = IRC(m2, 2, lm), i3;
    (void)IRC(z3, 3, 0);
    { int32_t lo = lm ? 0 : -32768; i3 = m3 < lo ? lo : m3 > 32767 ? 32767 : m3; }
    uint32_t sz = clampf(z3, 0, 0xFFFF, 1u << 18, &f);
    d[16] = d[17]; d[17] = d[18]; d[18] = d[19]; d[19] = sz;
    uint32_t hd = persp(k[26] & 0xFFFF, sz, &f);
    int32_t sx = clampf(proj(k[24], i1, hd), -0x400, 0x3FF, 1u << 14, &f);
    int32_t sy = clampf(proj(k[25], i2, hd), -0x400, 0x3FF, 1u << 13, &f);
    d[12] = d[13]; d[13] = d[14]; d[14] = ((uint32_t)sy << 16) | (sx & 0xFFFF);
    if (last) {
        int32_t q = (int16_t)k[27], m0, i0;
        d[25] = m1; d[26] = m2; d[27] = m3; d[9] = i1; d[10] = i2; d[11] = i3;
        if (UNLIKELY(hd & 0x10000) || UNLIKELY(addo(q * (int32_t)hd, (int32_t)k[28], &m0))) {
            int64_t w = (int64_t)q * (int32_t)hd + (int32_t)k[28];
            if (w > 0x7FFFFFFFLL) f |= 1u << 16;
            if (w < -0x80000000LL) f |= 1u << 15;
            m0 = (int32_t)w; i0 = (int32_t)(w >> 12);
        } else i0 = m0 >> 12;
        d[24] = m0; d[8] = clampf(i0, 0, 0x1000, 1u << 12, &f);
    }
    return f;
}
static NOINL uint32_t rtp_big(CPUState *c, const uint32_t *v, int last, uint32_t f) { return rtp_(c, v, 1, 0, last, f, 1); }
/* sf 1, lm 0: what the game uses */
AINL uint32_t rtp_std(CPUState *c, const uint32_t *v, int last, uint32_t f)
{ if (UNLIKELY(gte_rot)) { if (gte_rot == 1) look_rot(c->gte_ctrl); if (gte_rot) return rtp_big(c, v, last, f); } return rtp_(c, v, 1, 0, last, f, 0); }
AINL uint32_t rtp(CPUState *c, const uint32_t *v, int sf, int lm, int last, uint32_t f) { return rtp_(c, v, sf, lm, last, f, 1); }
void lg_rtps(CPUState *c, uint32_t cmd) { uint32_t f = rtp(c, c->gte_data, cmd >> 19 & 1, cmd >> 10 & 1, 1, 0); c->gte_ctrl[31] = ERR(f); }
void lg_rtpt(CPUState *c, uint32_t cmd)
{
    uint32_t *d = c->gte_data, f; int sf = cmd >> 19 & 1, lm = cmd >> 10 & 1;
    f = rtp(c, d, sf, lm, 0, 0); f = rtp(c, d + 2, sf, lm, 0, f); f = rtp(c, d + 4, sf, lm, 1, f); c->gte_ctrl[31] = ERR(f);
}
void lg_rtps_std(CPUState *c) { uint32_t f = rtp_std(c, c->gte_data, 1, 0); c->gte_ctrl[31] = ERR(f); }
static NOINL uint32_t rtp_mid(CPUState *c, const uint32_t *v, uint32_t f) { return rtp_std(c, v, 0, f); }
void lg_rtpt_std(CPUState *c)
{ uint32_t *d = c->gte_data, f = rtp_mid(c, d, 0); f = rtp_mid(c, d + 2, f); f = rtp_std(c, d + 4, 1, f); c->gte_ctrl[31] = ERR(f); }

static void NOINL mac0_64(CPUState *c, int64_t w)
{ c->gte_data[24] = (uint32_t)w; c->gte_ctrl[31] = w > 0x7FFFFFFFLL ? 0x80010000u : w < -0x80000000LL ? 0x80008000u : 0; }
void lg_nclip(CPUState *c)
{
    const uint32_t *d = c->gte_data + 12; int32_t x0 = LO(d), y0 = HI(d), x1 = LO(d + 1), y1 = HI(d + 1), x2 = LO(d + 2), y2 = HI(d + 2);
    int32_t a = x0 * (y1 - y2), b = x1 * (y2 - y0), e = x2 * (y0 - y1), s;
    if (UNLIKELY(addo(a, b, &s)) || UNLIKELY(addo(s, e, &s))) { mac0_64(c, (int64_t)a + b + e); return; }
    c->gte_data[24] = s; c->gte_ctrl[31] = 0;
}
AINL void avsz(CPUState *c, int32_t zsf, uint32_t sum)
{
    int32_t o; uint32_t f = 0;
    if (UNLIKELY(sum >= 65536)) { int64_t w = (int64_t)zsf * (int32_t)sum; mac0_64(c, w); f = c->gte_ctrl[31]; o = (int32_t)(w >> 12); }
    else { int32_t m = zsf * (int32_t)sum; c->gte_data[24] = m; o = m >> 12; }
    c->gte_data[7] = clampf(o, 0, 0xFFFF, 1u << 18, &f); c->gte_ctrl[31] = ERR(f);
}
void lg_avsz3(CPUState *c) { const uint32_t *d = c->gte_data; avsz(c, (int16_t)c->gte_ctrl[29], d[17] + d[18] + d[19]); }
void lg_avsz4(CPUState *c) { const uint32_t *d = c->gte_data; avsz(c, (int16_t)c->gte_ctrl[30], d[16] + d[17] + d[18] + d[19]); }

/* --- lighting and general maths ---------------------------------------- */
typedef struct { int32_t m1, m2, m3, i1, i2, i3; uint32_t f; int lm, sf; } L;
#define f (l->f)
#define SETIR(l) (l->i1 = IRC(l->m1, 1, l->lm), l->i2 = IRC(l->m2, 2, l->lm), l->i3 = IRC(l->m3, 3, l->lm))
AINL void matv(const uint32_t *k, int x, int y, int z, L *l)
{ int32_t s; l->m1 = dot12(ROW1(k), x, y, z, &s); l->m2 = dot12(ROW2(k), x, y, z, &s); l->m3 = dot12(ROW3(k), x, y, z, &s); }
static void NOINL light(CPUState *c, const uint32_t *v, L *l) { matv(c->gte_ctrl + 8, LO(v), HI(v), LO(v + 1), l); SETIR(l); }
static void NOINL colour(CPUState *c, L *l)
{ const uint32_t *k = c->gte_ctrl; matv(k + 16, l->i1, l->i2, l->i3, l); l->m1 = ADDW(l->m1, k[13]); l->m2 = ADDW(l->m2, k[14]); l->m3 = ADDW(l->m3, k[15]); SETIR(l); }
static void NOINL push(CPUState *c, L *l)
{
    uint32_t *d = c->gte_data; uint32_t r = clampf(l->m1 >> 4, 0, 255, 1u << 21, &f), g = clampf(l->m2 >> 4, 0, 255, 1u << 20, &f), b = clampf(l->m3 >> 4, 0, 255, 1u << 19, &f);
    d[20] = d[21]; d[21] = d[22]; d[22] = (d[6] & 0xFF000000u) | (b << 16) | (g << 8) | r;
}
static void NOINL modul(CPUState *c, L *l)
{ uint32_t q = c->gte_data[6]; l->m1 = (int32_t)(q & 255) * l->i1 >> 8; l->m2 = (int32_t)(q >> 8 & 255) * l->i2 >> 8; l->m3 = (int32_t)(q >> 16 & 255) * l->i3 >> 8; SETIR(l); }
static void NOINL cue(CPUState *c, L *l)
{
    const uint32_t *fc = c->gte_ctrl + 21; int32_t i0 = (int16_t)c->gte_data[8], *ir = &l->i1, *m = &l->m1; int n, sh = l->sf ? 0 : 12;
    for (n = 0; n < 3; n++) {
        int32_t st = clampf((int32_t)((fc[n] - (uint32_t)ir[n]) << sh), -32768, 32767, 1u << (24 - n), &f), p = i0 * st;
        m[n] = l->sf ? ir[n] + (p >> 12) : ir[n] * 4096 + p;
    }
    SETIR(l);
}
static void done(CPUState *c, L *l)
{ uint32_t *d = c->gte_data; d[25] = l->m1; d[26] = l->m2; d[27] = l->m3; d[9] = l->i1; d[10] = l->i2; d[11] = l->i3; c->gte_ctrl[31] = ERR(f); }
static void rgbir(uint32_t q, L *l) { l->i1 = (q & 255) << 4; l->i2 = (q >> 8 & 255) << 4; l->i3 = (q >> 16 & 255) << 4; }

static void mvmva(CPUState *c, uint32_t cmd, L *l)
{
    static const uint32_t zero[5]; static const uint32_t zt[3];
    const uint32_t *d = c->gte_data, *k = c->gte_ctrl; int mx = cmd >> 17 & 3, vv = cmd >> 15 & 3, tv = cmd >> 13 & 3, x, y, z, n;
    const uint32_t *m = mx == 3 ? zero : k + mx * 8, *t = tv == 0 ? k + 5 : tv == 1 ? k + 13 : tv == 2 ? k + 21 : zt;
    int32_t p[3], s[3], *o = &l->m1;
    if (vv == 3) { x = (int16_t)d[9]; y = (int16_t)d[10]; z = (int16_t)d[11]; } else { d += vv * 2; x = LO(d); y = HI(d); z = LO(d + 1); }
    p[0] = dot12(ROW1(m), x, y, z, s); p[1] = dot12(ROW2(m), x, y, z, s + 1); p[2] = dot12(ROW3(m), x, y, z, s + 2);
    for (n = 0; n < 3; n++) {
        if (l->sf) o[n] = ADDW(t[n], p[n]);
        else {
            int32_t h;
            if (__builtin_add_overflow((int32_t)t[n], p[n], &h)) h = (int32_t)t[n] < 0 ? -0x7FFFFFFF : 0x7FFFFFFF;
            if (h >= 0x800000) f |= 1u << (30 - n);
            if (h < -0x800000) f |= 1u << (27 - n);
            o[n] = ADDW(t[n] << 12, s[n]);
        }
    }
    SETIR(l);
}

void lg_other(CPUState *c, uint32_t cmd)
{
    L st, *l = &st; uint32_t *d = c->gte_data; int op = cmd & 0x3F, n, sh;
    f = 0; l->sf = cmd >> 19 & 1; l->lm = cmd >> 10 & 1; sh = l->sf ? 12 : 0;
    l->i1 = (int16_t)d[9]; l->i2 = (int16_t)d[10]; l->i3 = (int16_t)d[11];
    switch (op) {
    case 0x0C: { int32_t a = LO(c->gte_ctrl), b = LO(c->gte_ctrl + 2), e = LO(c->gte_ctrl + 4);
        l->m1 = (b * l->i3 - e * l->i2) >> sh; l->m2 = (e * l->i1 - a * l->i3) >> sh; l->m3 = (a * l->i2 - b * l->i1) >> sh; SETIR(l); break; }
    case 0x10: rgbir(d[6], l); cue(c, l); push(c, l); break;
    case 0x11: cue(c, l); push(c, l); break;
    case 0x12: mvmva(c, cmd, l); break;
    case 0x13: light(c, d, l); colour(c, l); cue(c, l); modul(c, l); push(c, l); break;
    case 0x14: colour(c, l); cue(c, l); modul(c, l); push(c, l); break;
    case 0x16: for (n = 0; n < 6; n += 2) { light(c, d + n, l); colour(c, l); cue(c, l); modul(c, l); push(c, l); } break;
    case 0x1B: light(c, d, l); colour(c, l); modul(c, l); push(c, l); break;
    case 0x1C: colour(c, l); modul(c, l); push(c, l); break;
    case 0x1E: light(c, d, l); colour(c, l); push(c, l); break;
    case 0x20: for (n = 0; n < 6; n += 2) { light(c, d + n, l); colour(c, l); push(c, l); } break;
    case 0x28: l->m1 = l->i1 * l->i1 >> sh; l->m2 = l->i2 * l->i2 >> sh; l->m3 = l->i3 * l->i3 >> sh; SETIR(l); break;
    case 0x29: modul(c, l); cue(c, l); push(c, l); break;
    case 0x2A: for (n = 0; n < 3; n++) { rgbir(d[20], l); cue(c, l); push(c, l); } break;
    case 0x3D: { int32_t q = (int16_t)d[8]; l->m1 = q * l->i1 >> sh; l->m2 = q * l->i2 >> sh; l->m3 = q * l->i3 >> sh; SETIR(l); push(c, l); break; }
    case 0x3E: { int32_t q = (int16_t)d[8]; l->m1 = ADDW(d[25], q * l->i1 >> sh); l->m2 = ADDW(d[26], q * l->i2 >> sh); l->m3 = ADDW(d[27], q * l->i3 >> sh); SETIR(l); push(c, l); break; }
    case 0x3F: for (n = 0; n < 6; n += 2) { light(c, d + n, l); colour(c, l); modul(c, l); push(c, l); } break;
    default: return;
    }
    done(c, l);
}
