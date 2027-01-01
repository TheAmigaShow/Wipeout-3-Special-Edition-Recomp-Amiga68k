/* Pictures for an AGA screen: 15-bit colour to 256 colours if that is enough, and otherwise to HAM8, one HAM pixel for
 * each of the game's.
 *
 * A HAM8 pixel is either one of 64 base colours, or the pixel to its left with its red, green or blue replaced. Of
 * those four the one nearest to what is wanted is taken, left to right, without looking ahead. What makes it look good
 * is the choice of base colours: they are picked from the places where the picture changes abruptly, since anything
 * gradual can be followed by replacing one part at a time. They are picked anew about once a second, or as soon as
 * they no longer suit the picture.
 *
 * Colours here are as the game has them: xBBBBBGGGGGRRRRR. Errors: 3, 6 and 1 times the square of what red, green and
 * blue are off, as eyes mind green most. */
#include <stdint.h>
#include "ham8.h"
#define BASES 64
#define UNKNOWN 0xFFFF
static uint8_t base[BASES][3]; static int nbase; static uint32_t ham8_serial; uint32_t ham8_err;
static uint16_t nearest[32768];                     /* for each colour: the nearest base colour, and how far off it is (times 64, at most 1023) */
static uint16_t sq_[3][63]; static uint8_t six[32]; static int16_t pick[4096 + 320]; static int npick, age, good;
#define SQ(k, d) sq_[k][(d) + 31]
static __attribute__((noinline)) uint32_t look(uint32_t t)
{
    uint32_t v = 1023, n = 0, e; int i, r = t & 31, g = t >> 5 & 31, b = t >> 10 & 31; const uint8_t *p = base[0];
    for (i = 0; i < nbase; i++, p += 3) { e = SQ(1, g - p[1]); if (e >= v) continue; e += SQ(0, r - p[0]); if (e >= v) continue; e += SQ(2, b - p[2]); if (e < v) { v = e; n = i; if (!e) break; } }
    return nearest[t] = v << 6 | n;
}
/* --- the base colours: cut the picked ones in two, and again, until there are enough heaps -------------------- */
typedef struct { int from, n, axis, size; } Heap;
static void weigh(Heap *h)
{
    static const uint8_t w[3] = { 5, 7, 3 }; int lo[3] = { 31, 31, 31 }, hi[3] = { 0, 0, 0 }, i, k; const int16_t *p = pick + h->from, *e = p + h->n;
    for (; p < e; p++) { int t = *p, r = t & 31, g = t >> 5 & 31, b = t >> 10 & 31; if (r < lo[0]) lo[0] = r; if (r > hi[0]) hi[0] = r; if (g < lo[1]) lo[1] = g; if (g > hi[1]) hi[1] = g; if (b < lo[2]) lo[2] = b; if (b > hi[2]) hi[2] = b; }
    h->size = 0; for (k = 0; k < 3; k++) if ((hi[k] - lo[k]) * w[k] > h->size) { h->size = (hi[k] - lo[k]) * w[k]; h->axis = k; }
    for (i = h->n, k = 2; i > 3; i >>= 2) k++; h->size *= k;      /* the more there are, the more they matter, but not by much */
}
static void choose(void)
{
    static Heap heap[BASES]; int n = 1, i; heap[0].from = 0; heap[0].n = npick; weigh(heap);
    while (n < BASES - 1) { Heap *h = heap, *o; int sh, sum = 0, mid, a, b; for (i = 1; i < n; i++) if (heap[i].size > h->size) h = heap + i; if (!h->size) break;
        sh = h->axis * 5; for (i = 0; i < h->n; i++) sum += pick[h->from + i] >> sh & 31; mid = sum / h->n; a = h->from; b = a + h->n - 1;      /* those up to the middle to the front */
        while (a <= b) { int t = pick[a]; if ((t >> sh & 31) <= mid) a++; else { pick[a] = pick[b]; pick[b--] = t; } }
        o = heap + n++; o->from = a; o->n = h->from + h->n - a; h->n = a - h->from; weigh(h); weigh(o); }
    base[0][0] = base[0][1] = base[0][2] = 0;      /* the border */
    for (i = 0; i < n; i++) { int r = 0, g = 0, b = 0, k, m = heap[i].n; const int16_t *p = pick + heap[i].from; if (!m) m = 1; for (k = heap[i].n; k; k--) { int t = *p++; r += t & 31; g += t >> 5 & 31; b += t >> 10 & 31; } base[i + 1][0] = (r + m / 2) / m; base[i + 1][1] = (g + m / 2) / m; base[i + 1][2] = (b + m / 2) / m; }
    nbase = n + 1; { uint32_t *q = (uint32_t *)nearest; for (i = 16384; i; i--) *q++ = 0xFFFFFFFFu; } ham8_serial++; age = 0; good = -1;
}
/* colours next to a sharp change, from every fourth line or so */
static void collect(const uint16_t *s, int pitch, int w, int h)
{
    int x, y; npick = 0; for (y = age & 3; y < h && npick < 4096; y += 5) { const uint16_t *p = s + y * pitch; uint32_t a = *p++ & 0x7FFF, b; for (x = 1; x < w; x++, a = b) { b = *p++ & 0x7FFF; if (a != b) { int r = (b & 31) - (a & 31), g = (int)(b >> 5 & 31) - (int)(a >> 5 & 31), c = (int)(b >> 10) - (int)(a >> 10); if ((r + 1u > 2) + (g + 1u > 2) + (c + 1u > 2) >= 2) pick[npick++] = b; } } }
    if (npick < 64) for (y = 0; y < h && npick < 4096; y += 9) { const uint16_t *p = s + y * pitch; for (x = 3; x < w; x += 7) pick[npick++] = p[x] & 0x7FFF; }
}
static uint32_t busy;                               /* pixels that are not just like the one before, where there is something to get wrong */
static uint32_t row(const uint16_t *s, uint8_t *d, int w)
{
    int cr = 0, cg = 0, cb = 0; uint32_t last = ~0u, same = 0, off = 0, k = w; const uint16_t *e = s + w;
    do {
        uint32_t t = *s++ & 0x7FFF, r, g, b, n, m; int tr, tg, tb; if (t == last) { *d++ = same; k--; continue; }
        tr = t & 31; tg = t >> 5 & 31; tb = t >> 10; r = SQ(0, tr - cr); g = SQ(1, tg - cg); b = SQ(2, tb - cb); n = nearest[t]; if (n == UNKNOWN) n = look(t);
        if (r >= g && r >= b) { m = g + b; if (m <= n >> 6) { cr = tr; *d++ = 0x80 | six[tr]; goto done; } }
        else if (g >= b) { m = r + b; if (m <= n >> 6) { cg = tg; *d++ = 0xC0 | six[tg]; goto done; } }
        else { m = r + g; if (m <= n >> 6) { cb = tb; *d++ = 0x40 | six[tb]; goto done; } }
        m = n >> 6; n &= 63; *d++ = n; { const uint8_t *p = base[n]; cr = p[0]; cg = p[1]; cb = p[2]; }
    done: off += m; if (!m) { last = t; same = 0x40 | six[tb]; } else last = ~0u;
    } while (s < e);
    busy += k; return off;
}
/* --- menus have few colours: up to 256 of them are shown as they are, each pixel by its colour's number --------- */
static int16_t number[32768]; static uint16_t plain[256]; static int nplain = -1; static uint32_t pserial;
static void forget(void) { uint32_t *q = (uint32_t *)number; int i; for (i = 16384; i; i--) *q++ = 0xFFFFFFFFu; number[0] = 0; plain[0] = 0; nplain = 1; }      /* 0 is black, for the border */
static int prow(const uint16_t *s, uint8_t *d, int w)
{
    uint32_t last = ~0u; int i = 0; const uint16_t *e = s + w; if (d) do { uint32_t t = *s++ & 0x7FFF; if (t != last) { last = t; i = number[t]; if (i < 0) { if (nplain == 256) return 0; plain[i = nplain++] = t; number[t] = i; } } *d++ = i; } while (s < e);
    else do { uint32_t t = *s++ & 0x7FFF; if (t != last) { last = t; if (number[t] < 0) { if (nplain == 256) return 0; plain[nplain] = t; number[t] = nplain++; } } } while (s < e);
    return 1;
}
static int few(const uint16_t *s, int pitch, uint8_t *d, int w, int h)
{
    int k, y, was = nplain; if (nplain < 0) { forget(); was = 0; }
    for (k = 0; k < 2; k++) {
        for (y = h >> 1; y < h; y += 16) if (!prow(s + y * pitch, 0, w)) goto many; for (y = 8; y < h >> 1; y += 16) if (!prow(s + y * pitch, 0, w)) goto many;      /* a few lines first: usually they tell */
        for (y = 0; y < h; y++) if (!prow(s + y * pitch, d + y * w, w)) goto many;
        if (nplain != was || k) pserial++; return 1;
    many: forget(); was = 0; }      /* too many, but perhaps only together with those of earlier pictures: once more from nothing */
    return 0;
}
int ham8_plain;
uint32_t ham8_key(void) { return ham8_plain ? pserial << 1 | 1 : ham8_serial << 1; }
static int ham_picture(const uint16_t *s, int pitch, uint8_t *d, int w, int h)
{
    uint32_t was = ham8_serial, off = 0; int y;
    if (!six[31]) for (y = 0; y < 63; y++) { int q = (y - 31) * (y - 31); sq_[0][y] = 3 * q; sq_[1][y] = 6 * q; sq_[2][y] = q; if (y < 32) six[y] = y << 1 | y >> 4; }
    if (!nbase || age >= 50 || (good >= 0 && age > 1 && (int)ham8_err > good + good / 2 + 8)) { collect(s, pitch, w, h); choose(); }
again:
    for (y = 0, off = busy = 0; y < h; y++) off += row(s + y * pitch, d + y * w, w);
    ham8_err = off / (busy / 16 + 16); if (good >= 0 && ham8_err > 3u * good + 100) { collect(s, pitch, w, h); choose(); goto again; }      /* another scene altogether */
    if (good < 0) good = ham8_err; age++; return ham8_serial != was;
}
void ham8_picture(const uint16_t *s, int pitch, uint8_t *d, int w, int h) { if (!(ham8_plain = few(s, pitch, d, w, h))) ham_picture(s, pitch, d, w, h); }
int ham8_colours(uint32_t *rgb)
{
    if (ham8_plain) { int i; for (i = 0; i < nplain; i++) { uint32_t t = plain[i], r = t & 31, g = t >> 5 & 31, b = t >> 10; rgb[i] = (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | b << 3 | b >> 2; } return nplain; }
    { int i; for (i = 0; i < BASES; i++) { uint32_t v = 0; int k; if (i < nbase) for (k = 0; k < 3; k++) v = v << 8 | base[i][k] << 3 | base[i][k] >> 2; rgb[i] = v; } return BASES; }
}
