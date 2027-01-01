/* PS1 sound chip, integer only: 24 ADPCM voices with envelopes, four-point
 * interpolation, reverb, and the CD input. Voices are summed at full product
 * precision and shifted down once at the end. Register writes go through a queue, so
 * the game and the sound task never touch the same state at once. */
#include "lean.h"
#include "hw.h"
#include "host.h"
#include "spu.h"
#include "spu_gauss.inc"
#define RAMH 0x40000u                          /* sound memory in 16-bit units */
typedef struct {
    int32_t lev, div; uint32_t cur, rep, pos, now, last; int16_t h1, h2; uint8_t phase, on, flags, packed, fresh; int16_t buf[32];
} Voice;
enum { ATTACK, DECAY, SUSTAIN, RELEASE };
static uint16_t ram[RAMH] __attribute__((aligned(4)));
static uint16_t R[0x100], shadow[0x100];       /* the player's registers; the game's view of them */
static Voice V[24]; static int16_t gauss[256][4]; static uint32_t xfer;
static volatile uint32_t endx, qh, qt; static uint32_t konseq[24]; int spu_on = 1, spu_voices; uint32_t spu_mixed;
#define QN 8192
static volatile uint8_t have[RAMH >> 3];        /* which blocks of sound memory a card holds, for spu_card.inc */
static uint32_t que[QN]; uint32_t spu_lost;
#define r_(o) R[(o) >> 1]
#define s_(o) ((int32_t)(int16_t)R[(o) >> 1])

/* --- the game's side ----------------------------------------------------------- */
void spu_init(void)
{
    int i; for (i = 0; i < 256; i++) { gauss[i][0] = gauss512[0xFF - i]; gauss[i][1] = gauss512[0x1FF - i]; gauss[i][2] = gauss512[0x100 + i]; gauss[i][3] = gauss512[i]; }
}
void spu_w(uint32_t o, uint32_t v)
{
    v &= 0xFFFF; shadow[o >> 1] = v;
    if (o == 0x1A6) { xfer = v << 2; return; }
    if (o == 0x1A8) { uint32_t x = xfer++ & (RAMH - 1); ram[x] = v; have[x >> 3] = 0; return; }
    if (!spu_on) return;
    if (qh - qt >= QN) { spu_lost++; return; }
    que[qh & (QN - 1)] = o << 16 | v; qh = qh + 1;
    if ((o & ~2u) == 0x188) { int i, b = o & 2 ? 16 : 0; for (i = 0; i < 16 && b + i < 24; i++) if (v >> i & 1) konseq[b + i] = qh; }
}
uint32_t spu_r(uint32_t o)
{
    if (o < 0x180 && (o & 15) == 12) { int v = o >> 4; if (!spu_on) return 0; if ((int32_t)(konseq[v] - qt) > 0) return 1; return V[v].on ? V[v].lev : 0; }   /* a voice still in the queue is not free */
    if ((o & ~2u) == 0x19C) { uint32_t e = spu_on ? endx : 0xFFFFFF; return o & 2 ? e >> 16 : e & 0xFFFF; }
    if (o == 0x1AE) { uint32_t c = shadow[0x1AA >> 1]; return (c & 0x3F) | (c >> 5 & 1) << 7; }
    if (o == 0x1B8 || o == 0x1BA) return shadow[(o - 0x38) >> 1] << 1 & 0xFFFF;
    return shadow[o >> 1];
}
void spu_dma(uint32_t a, uint32_t n, int to)
{
    while (n--) { uint32_t x = xfer & (RAMH - 2); if (to) { uint32_t w = RAMW(a); ram[x] = w; ram[x + 1] = w >> 16; have[x >> 3] = 0; } else RAMW(a) = ram[x] | (uint32_t)ram[x + 1] << 16; a += 4; xfer = x + 2; }
}

/* --- the player's side ----------------------------------------------------------- */
static int rdirty; static int32_t mlev[2]; static int down;      /* extra bits given up when many loud voices could overflow the sum */
typedef struct { int32_t *mix; const int16_t *b; uint32_t pos, pitch; int32_t n, gl, gr; const int16_t *g; } MixArg;
#ifdef __mc68000__
void spu_mix68(MixArg *);
#define spu_mixv spu_mix68
#else
static void spu_mixv(MixArg *a)
{
    int32_t i = a->n, *mix = a->mix, gl = a->gl, gr = a->gr; uint32_t pos = a->pos, pitch = a->pitch;
    do { const int16_t *p = a->b + (pos >> 12), *g = a->g + (pos >> 4 & 0xFF) * 4; int32_t s = p[0] * g[0]; s += p[1] * g[1]; s += p[2] * g[2]; s += p[3] * g[3]; s = (int16_t)(s >> 15);
        *mix++ += s * gl; *mix++ += s * gr; pos += pitch; } while (--i);
}
#endif
static void apply(void)
{
    uint32_t t = qt, e = qh; int i;
    for (; t != e; t++) {
        uint32_t w = que[t & (QN - 1)], o = w >> 16, v = w & 0xFFFF; R[o >> 1] = v;
        if (o < 0x180) { if ((o & 15) == 14) V[o >> 4].rep = v << 2; continue; }
        switch (o) {
        case 0x180: case 0x182: if (!(v & 0x8000)) mlev[o >> 1 & 1] = (int16_t)(v << 1); break;      /* a sweep holds the level it starts from */
        case 0x188: case 0x18A: for (i = o & 2 ? 16 : 0; v && i < 24; i++, v >>= 1) if (v & 1) {
                Voice *c = &V[i]; int k; c->on = 1; c->phase = ATTACK; c->lev = c->div = 0; c->h1 = c->h2 = 0; c->flags = c->packed = 0; c->fresh = 1; c->now = ~0u; for (k = 0; k < 31; k++) c->buf[k] = 0;
                c->cur = (uint32_t)R[i * 8 + 3] << 2; c->rep = (uint32_t)R[i * 8 + 7] << 2; c->pos = 28 << 12; endx &= ~(1u << i); } break;
        case 0x18C: case 0x18E: for (i = o & 2 ? 16 : 0; v && i < 24; i++, v >>= 1) if (v & 1 && V[i].on) { V[i].phase = RELEASE; V[i].div = 0; } break;
        case 0x1A2: rdirty = 2; break;
        default: if (o >= 0x1C0) rdirty |= 1;
        }
    }
    qt = t;
}
/* unpack the 28 samples at a, keeping the last three before them */
static void unpack(Voice *v, uint32_t at)
{
    static const int8_t f0[16] = { 0, 60, 115, 98, 122 }, f1[16] = { 0, 0, -52, -55, -60 };
    static int16_t steps[13][16]; const int16_t *q;     /* each of the 16 values there are, for each loudness */
    const uint16_t *s = ram + at; int16_t *d = v->buf; int32_t a = v->h1, b = v->h2, k0, k1; int sh, i = *s++;
    if (!steps[12][1]) { int j; for (sh = 0; sh < 13; sh++) for (j = 0; j < 16; j++) steps[sh][j] = (int16_t)(j << 12) >> sh; }
    sh = i & 15; if (sh > 12) sh = 12; q = steps[sh]; k0 = f0[i >> 4 & 15]; k1 = f1[i >> 4 & 15];
    d[0] = d[28]; d[1] = d[29]; d[2] = d[30]; d += 3;
#define ONE(x) { int32_t t = q[x] + ((a * k0 + b * k1 + 32) >> 6); if (t != (int16_t)t) t = t < 0 ? -32768 : 32767; b = a; *d++ = a = t; }
    for (i = 7; i; i--) { int32_t w = *s++; ONE(w & 15) ONE(w >> 4 & 15) ONE(w >> 8 & 15) ONE(w >> 12 & 15) }
    v->h1 = a; v->h2 = b;
}
/* move on to the next 28 samples; 0 = the sound has finished. A voice nobody can hear is followed through its
 * loops and end marks, which the game can see, but its samples stay packed until it is heard again. */
static int block(Voice *v, int n, int heard)
{
    uint32_t at; int f;
    if (v->flags & 1) { v->cur = v->rep; if (!(v->flags & 2)) { v->lev = 0; v->on = 0; return 0; } }
    at = v->cur & (RAMH - 8); f = v->flags = ram[at] >> 8; if (f & 4) v->rep = v->cur; if (f & 1) endx |= 1u << n;
    if (heard) unpack(v, at); else v->packed = 1; v->last = v->now; v->now = at;
    v->cur = (v->cur + 8) & (RAMH - 1); return 1;
}
static void wake(Voice *v) { v->packed = 0; v->h1 = v->h2 = 0; if (~v->last) unpack(v, v->last); unpack(v, v->now); }      /* the block before settles the filter */
/* how far the envelope moves at its next step, and how much each sample brings that nearer */
static int32_t delta(int speed, int top, int ex, int down, int32_t lev, int32_t *dinc)
{
    int32_t inc = 7 - (speed & 3), d = 32768; if (down) inc = ~inc;
    if (speed < 0x2C) inc = (uint32_t)inc << ((0x2F - speed) >> 2);
    if (speed >= 0x30) d >>= (speed - 0x2C) >> 2;
    if (ex) { if (down) inc = (lev * inc) >> 15; else if (lev >= 0x6000) { if (speed < 0x28) inc >>= 2; else if (speed >= 0x2C) d >>= 2; else { inc >>= 1; d >>= 1; } } }
    if (!d && speed < top) d = 1; *dinc = d; return inc;
}
static void voice(int n, int32_t *mix, int frames)
{
    Voice *v = &V[n]; const uint16_t *r = R + n * 8; uint32_t lo = r[4], hi = r[5], pos = v->pos, pitch = r[2]; int32_t vl = (int16_t)(r[0] << 1), vr = (int16_t)(r[1] << 1);
    if (pitch > 0x4000) pitch = 0x4000; if (!mix) vl = vr = 0;     /* only to be followed: a card plays it */
    while (frames) {
        int32_t dinc, inc, m = frames, k, lev; const int16_t *b = v->buf;
        if (pos >= 28 << 12) { if (!block(v, n, !v->packed && (vl | vr) && (v->lev || v->phase == ATTACK))) return; pos -= 28 << 12; continue; }
        if (v->phase == RELEASE && !v->lev) { v->on = 0; return; }
        if (v->phase == ATTACK && v->lev == 0x7FFF) v->phase = DECAY;
        lev = v->lev;
        switch (v->phase) {
        case ATTACK: inc = delta(lo >> 8 & 0x7F, 0x7F, lo >> 15, 0, lev, &dinc); break;
        case DECAY: inc = delta(lo >> 2 & 0x3C, 0x7C, 1, 1, lev, &dinc); break;
        case SUSTAIN: if (lev == (hi >> 14 & 1 ? 0 : 0x7FFF)) { dinc = 0; break; }      /* arrived: nothing left to step */
            inc = delta(hi >> 6 & 0x7F, 0x7F, hi >> 15, hi >> 14 & 1, lev, &dinc); break;
        default: inc = delta((hi & 31) << 2, 0x7C, hi >> 5 & 1, 1, lev, &dinc);
        }
        if (dinc) { k = dinc == 32768 ? 1 : (uint32_t)(0x8000 - v->div + dinc - 1) / (uint32_t)dinc; if (k <= m) m = k; else k = 0; } else k = 0;
        if (pitch) { uint32_t left = (28 << 12) - pos; if (pitch * m > left) { int32_t c = (left + pitch - 1) / pitch; if (c < m) { m = c; k = 0; } } }
        frames -= m; if (!k) v->div += dinc * m;
        if (lev && (vl | vr)) { MixArg a; if (v->packed) wake(v); a.mix = mix; a.b = b; a.pos = pos; a.pitch = pitch; a.n = m; a.gl = (lev * vl) >> down; a.gr = (lev * vr) >> down; a.g = gauss[0]; spu_mixv(&a); spu_mixed += m; }
        mix += 2 * m; pos += pitch * m;
        if (k) {
            v->div = 0; lev += inc;
            if (v->phase == ATTACK) { if (lev > 0x7FFF) lev = 0x7FFF; }
            else if (lev < 0) lev = 0; else if (lev > 0x7FFF) lev = hi >> 14 & 1 ? 0 : 0x7FFF;
            if (v->phase == DECAY && lev < (int32_t)((lo & 15) + 1) << 11) v->phase = SUSTAIN;
            v->lev = lev; if (v->phase == RELEASE && !lev) { v->on = 0; v->pos = pos; return; }
        }
    }
    v->pos = pos;
}

/* --- reverb: one step for every two samples ------------------------------------- */
static uint32_t rcur, rbase, rsize; static uint32_t roff[28]; static int32_t rl, rr;
enum { SL, SL1, SR, SR1, DSL, DSR, XL, XL1, XR, XR1, DXL, DXR, C1L, C1R, C2L, C2R, C3L, C3R, C4L, C4R, A1L, A1LD, A1R, A1RD, A2L, A2LD, A2R, A2RD };
static void rsetup(void)
{   /* where each tap sits, in 16-bit units from the moving start of the buffer */
    static const uint8_t reg[28] = { 0xD4, 0xD4, 0xD6, 0xD6, 0xE0, 0xE2, 0xE4, 0xE4, 0xE6, 0xE6, 0xF0, 0xF2, 0xD8, 0xDA, 0xDC, 0xDE, 0xE8, 0xEA, 0xEC, 0xEE, 0xF4, 0xF4, 0xF6, 0xF6, 0xF8, 0xF8, 0xFA, 0xFA };
    int i; rbase = (uint32_t)r_(0x1A2) << 2; rsize = RAMH - rbase; if (rdirty & 2 || rcur < rbase) rcur = rbase; rdirty = 0;
    for (i = 0; i < 28; i++) {
        int32_t o = (int32_t)r_(0x100 + reg[i]) << 2; if (i == SL1 || i == SR1 || i == XL1 || i == XR1) o--;
        if (i == A1LD || i == A1RD) o -= (int32_t)r_(0x1C0) << 2; if (i == A2LD || i == A2RD) o -= (int32_t)r_(0x1C2) << 2;
        o %= (int32_t)rsize; if (o < 0) o += rsize; roff[i] = o;
    }
}
AINL int32_t sat(int32_t v) { return v == (int16_t)v ? v : v < 0 ? -32768 : 32767; }
AINL int32_t wide(int32_t vol, int32_t s) { return (vol * (s >> 3) + ((vol * (s & 7)) >> 3)) >> 12; }     /* (vol * s) >> 15 when s needs up to 18 bits */
#define M(v, s) (((v) * (s)) >> 15)
static void reverb(const int32_t *in, int32_t *out, int steps)
{
    int32_t iir = s_(0x1C4), c1 = s_(0x1C6), c2 = s_(0x1C8), c3 = s_(0x1CA), c4 = s_(0x1CC), wall = s_(0x1CE), a1 = s_(0x1D0), a2 = s_(0x1D2), il = s_(0x1FC), ir = s_(0x1FE), ol = s_(0x184), or = s_(0x186), pl = rl, pr = rr; int wr = r_(0x1AA) >> 7 & 1;
    while (steps) {
        int32_t d[28], run = steps, i; int16_t *p = (int16_t *)ram + rcur;
        for (i = 0; i < 28; i++) { int32_t left = RAMH - rcur - roff[i]; d[i] = roff[i]; if (left <= 0) { d[i] -= rsize; left += rsize; } if (left < run) run = left; }
        if ((int32_t)(RAMH - rcur) < run) run = RAMH - rcur;
        steps -= run; rcur += run; if (rcur >= RAMH) rcur = rbase;
        for (; run; run--, p++) {
            int32_t l = M(il, sat((in[0] + in[2]) >> 1)), r = M(ir, sat((in[1] + in[3]) >> 1)), q, x, y, t; in += 4;
#define PUT(k, v) if (wr) p[d[k]] = sat(v)
            q = p[d[SL1]]; x = wide(iir, l + M(wall, p[d[DSL]]) - q) + q; PUT(SL, x); q = p[d[SR1]]; x = wide(iir, r + M(wall, p[d[DSR]]) - q) + q; PUT(SR, x);
            q = p[d[XL1]]; x = wide(iir, l + M(wall, p[d[DXR]]) - q) + q; PUT(XL, x); q = p[d[XR1]]; x = wide(iir, r + M(wall, p[d[DXL]]) - q) + q; PUT(XR, x);
            x = M(c1, p[d[C1L]]) + M(c2, p[d[C2L]]) + M(c3, p[d[C3L]]) + M(c4, p[d[C4L]]); y = M(c1, p[d[C1R]]) + M(c2, p[d[C2R]]) + M(c3, p[d[C3R]]) + M(c4, p[d[C4R]]);
            t = p[d[A1LD]]; x -= M(a1, t); PUT(A1L, x); x = M(a1, sat(x)) + p[d[A1LD]]; t = p[d[A1RD]]; y -= M(a1, t); PUT(A1R, y); y = M(a1, sat(y)) + p[d[A1RD]];
            t = p[d[A2LD]]; x -= M(a2, t); PUT(A2L, x); x = M(a2, sat(x)) + p[d[A2LD]]; t = p[d[A2RD]]; y -= M(a2, t); PUT(A2R, y); y = M(a2, sat(y)) + p[d[A2RD]];
            x = M(ol, sat(x)); y = M(or, sat(y)); out[0] += pl; out[1] += pr; out[2] += (pl + x) >> 1; out[3] += (pr + y) >> 1; out += 4; pl = x; pr = y;
        }
    }
    rl = pl; rr = pr;
}
/* the finished mix: brought down to 16 bits, and the main volume. Shifting by a number known beforehand is a lot quicker on an emulated processor */
AINL void finish_(const int32_t *d, const int32_t *e, int16_t *out, int32_t ml, int32_t mr, const int sh)
{ while (d < e) { int32_t x = *d++ >> sh; x = sat(x); *out++ = (int16_t)x * (int16_t)ml >> 15; x = *d++ >> sh; x = sat(x); *out++ = (int16_t)x * (int16_t)mr >> 15; } }
AINL void bring_(int32_t *w, int32_t *d, const int32_t *e, const int sh) { while (d < e) { int32_t x = *w >> sh; *w++ = x; *d = (*d >> sh) + x; d++; } }
#define WITH(f, sh) switch (sh) { case 15: f(15); break; case 14: f(14); break; case 13: f(13); break; case 12: f(12); break; case 0: f(0); break; default: f(sh); }
void spu_render(int16_t *out, int n, const int16_t *cd)
{
    static int32_t dry[SPU_MAX * 2], wet[SPU_MAX * 2]; static int idle; uint32_t eon; int i, c, any = 0, sh, rev; int32_t ml, mr, vl = 0, vr = 0, *e = dry + 2 * n, *d;
    apply(); c = r_(0x1AA); if (rdirty) rsetup();
    if (!(c & 0x8000)) { for (i = 0; i < n; i++) ((u32a *)out)[i] = 0; return; }
    /* turned right down: leave the reverb out, and start from an empty room when it comes back */
    rev = rsize && (r_(0x184) | r_(0x186) | (uint32_t)(rl | rr)); if (rev && idle) { uint32_t k; for (k = rbase; k < RAMH; k++) ram[k] = 0; } idle = !rev;
    if (cd && c & 1) { vl = s_(0x1B0); vr = s_(0x1B2); }
    { uint32_t sl = vl < 0 ? -vl : vl, sr = vr < 0 ? -vr : vr; for (i = 0; i < 24; i++) if (V[i].on) { int32_t a = (int16_t)(R[i * 8] << 1), b = (int16_t)(R[i * 8 + 1] << 1); sl += a < 0 ? -a : a; sr += b < 0 ? -b : b; } if (sr > sl) sl = sr; for (sh = 0; sl >= 65536; sl >>= 1) sh++; } down = 15 + sh; sh = 15 - sh;
    for (d = dry; d < e; d += 4) d[0] = d[1] = d[2] = d[3] = 0; if (rev) for (d = wet; d < wet + 2 * n; d += 4) d[0] = d[1] = d[2] = d[3] = 0;
    eon = rev ? r_(0x198) | (uint32_t)r_(0x19A) << 16 : 0;
    for (i = 0; i < 24; i++) if (V[i].on) { any++; voice(i, eon >> i & 1 ? wet : dry, n); }
    spu_voices = any;
    if (vl | vr) { vl >>= down - 15; vr >>= down - 15; for (d = rev && c & 4 ? wet : dry, e = d + 2 * n; d < e; ) { *d++ += (int16_t)*cd++ * (int16_t)vl; *d++ += (int16_t)*cd++ * (int16_t)vr; } }
    ml = mlev[0]; mr = mlev[1];
    if (rev) { 
#define BRING(k) bring_(wet, dry, dry + 2 * n, k)
        WITH(BRING, sh) reverb(wet, dry, n >> 1); sh = 0; }
#define FINISH(k) finish_(dry, dry + 2 * n, out, ml, mr, k)
    WITH(FINISH, sh)
}
#include "spu_card.inc"
