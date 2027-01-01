/* PS1 GPU, 16-bit integer software renderer for RTG. No floating point.
 * 4-bit textures are unpacked once to a byte per texel, and shading goes into the
 * palette, so the inner loop (gpu68.S) is a texel fetch and one table lookup.
 * Everything unusual (texture windows, mask test, 8 and 15-bit textures) takes the
 * slower general path below, span(). */
#include "lean.h"
#include "gpu.h"
#include "host.h"
uint16_t vram[512][1024]; uint32_t gpu_npoly, gpu_npix; int gpu_nodraw, gpu_disp24; uint32_t gpu_flips;
#define NX(x) ((x) * 5 >> 3)
static int nd;                                  /* drawing is being squeezed */
/* HIGH: the picture area (x below 512) lives in a memory of its own, 640x480 or whatever is asked for (up to 1024 across) for each of the
 * two pictures, and everything drawn there is enlarged from the game's 512x256 on the way. Triangles are placed to a sixteenth of a pixel. Textures and palettes stay where they were. */
int gpu_high, gpu_hw = 640, gpu_hh = 480; static uint16_t *hi; static int hd, hon, hdirty, hself;      /* wanted; the memory; drawing goes there; in force for this display mode; drawn to since last copied back */
#define HX(x) ((x) * gpu_hw >> 9)
#define HY(y) ((y) * gpu_hh >> 8)
static uint32_t fifo[16], fn, need; static int ox, oy, cx0, cy0, cx1 = 1023, cy1 = 511, tpx, tpy, tpm, abr, twmu = 255, twmv = 255, twou, twov;
static int setmask, chkmask, dispx, dispy, disph = 240, dispw = 320, disptall, dispoff = 1; static int ix, iy, iw, ih, ip, upload, download; static uint32_t clutkey = ~0u;
static uint8_t shade[256 * 32], hclamp[96]; static uint16_t pal[256];
/* That memory holds its pixels as the screen does, so that showing a picture is a plain copy: 16 bits, RRRRRGGGGGGBBBBB, with the two bytes exchanged
 * (hswap) for the formats that want that. The sixth bit of green repeats its first. native() makes one from the PlayStation's BBBBBGGGGGRRRRR and
 * ps1() goes back. The PlayStation's 16th bit has no room there; the game never looks for it in its picture.
 * Palettes for see-through texels are in between: bytes as on a big-endian screen, and the sixth bit of green says that the texel is see-through */
static int hswap;
AINL uint32_t turn(uint32_t c) { return (c << 8 | c >> 8) & 0xFFFF; }
AINL uint32_t five(uint32_t c) { return (c << 11 & 0xF800) | (c << 1 & 0x07C0) | (c >> 10 & 0x1F); }
AINL uint32_t six(uint32_t c) { return c | (c >> 5 & 0x20); }
AINL uint32_t native(uint32_t c) { c = six(five(c)); return hswap ? turn(c) : c; }
AINL uint32_t ps1(uint32_t c) { if (hswap) c = turn(c); return c >> 11 | (c >> 1 & 0x3E0) | (c & 0x1F) << 10; }
static void area(void);
void gpu_init(void)
{
    area();
    int c, t; for (c = 0; c < 256; c++) for (t = 0; t < 32; t++) { int v = (c * t) >> 7; shade[c * 32 + t] = v > 31 ? 31 : v; }
    for (c = 0; c < 96; c++) hclamp[c] = c > 31 ? 31 : c;
}
AINL uint32_t mod(uint32_t t, uint32_t r, uint32_t g, uint32_t b)
{ return (t & 0x8000) | shade[r * 32 + (t & 31)] | shade[g * 32 + (t >> 5 & 31)] << 5 | shade[b * 32 + (t >> 10 & 31)] << 10; }
static uint16_t blend(uint32_t b, uint32_t f)
{
    uint32_t r, g, l;
    switch (abr) {
    case 0: return (((b & 0x7BDE) + (f & 0x7BDE)) >> 1) + (b & f & 0x0421);
    case 1: case 3: if (abr == 3) f = f >> 2 & 0x1CE7; return hclamp[(b & 31) + (f & 31)] | hclamp[(b >> 5 & 31) + (f >> 5 & 31)] << 5 | hclamp[(b >> 10 & 31) + (f >> 10 & 31)] << 10;
    default: r = (b & 31) > (f & 31) ? (b & 31) - (f & 31) : 0; g = (b & 0x3E0) > (f & 0x3E0) ? (b & 0x3E0) - (f & 0x3E0) : 0; l = (b & 0x7C00) > (f & 0x7C00) ? (b & 0x7C00) - (f & 0x7C00) : 0; return r | g | l;
    }
}
typedef struct { int x, y; int32_t a[5]; } Vtx;              /* a: u v r g b */
typedef struct { int32_t a[5], dx[5]; uint16_t *d; int n; uint32_t rgb; } Span;
/* tex: 0 none, 1 4-bit, 2 8-bit, 3 15-bit.  sh: 0 constant (already in pal/rgb), 1 gouraud
 * gen: texture window or mask bits in use (rare), checked per pixel only then */
AINL void span(Span *s, int tex, int sh, int semi, int gen)
{
    uint16_t *d = s->d; int n = s->n; const int32_t *dx = s->dx;
    uint32_t u = s->a[0], v = s->a[1], r = s->a[2], g = s->a[3], b = s->a[4], c = s->rgb;
    uint32_t du = dx[0], dv = dx[1], dr = dx[2], dg = dx[3], db = dx[4]; const uint16_t *tp = &vram[tpy][tpx];
    const uint8_t *mr = 0, *mg = 0, *mb = 0; int flat = tex == 3 && !sh;
    if (flat) { mr = shade + (c & 255) * 32; mg = shade + (c >> 8 & 255) * 32; mb = shade + (c >> 16 & 255) * 32; }
    do {
        if (tex) {
            uint32_t uu = u, vv = v;
            if (gen) { uu = ((u >> 12 & twmu) | twou) << 12; vv = ((v >> 12 & twmv) | twov) << 12; }
            const uint16_t *row = tp + ((vv & 0xFF000) >> 2);
            if (tex == 1) c = pal[row[uu >> 14 & 63] >> (uu >> 10 & 12) & 15];
            else if (tex == 2) c = pal[row[uu >> 13 & 127] >> (uu >> 9 & 8) & 255];
            else c = row[uu >> 12 & 255];
            if (c) {
                if (sh) c = mod(c, r >> 12 & 255, g >> 12 & 255, b >> 12 & 255);
                else if (flat) c = (c & 0x8000) | mr[c & 31] | mg[c >> 5 & 31] << 5 | mb[c >> 10 & 31] << 10;
                if (!gen || !(chkmask && (*d & 0x8000))) *d = (semi && (c & 0x8000) ? blend(*d, c) | 0x8000 : c) | (gen ? setmask : 0);
            }
            u += du; v += dv;
        } else {
            if (sh) c = (r >> 15 & 31) | (g >> 10 & 0x3E0) | (b >> 5 & 0x7C00);
            if (!gen || !(chkmask && (*d & 0x8000))) *d = (semi ? blend(*d, c) : c) | (gen ? setmask : 0);
        }
        if (sh) { r += dr; g += dg; b += db; }
        d++;
    } while (--n);
}
#define SP(t, s, m) static void sp##t##s##m(Span *p) { span(p, t, s, m, 0); } static void spg##t##s##m(Span *p) { span(p, t, s, m, 1); }
SP(0,0,0) SP(0,0,1) SP(0,1,0) SP(0,1,1) SP(1,0,0) SP(1,0,1) SP(1,1,0) SP(1,1,1) SP(2,0,0) SP(2,0,1) SP(2,1,0) SP(2,1,1) SP(3,0,0) SP(3,0,1) SP(3,1,0) SP(3,1,1)
static void (*const spans[32])(Span *) = { sp000, sp001, sp010, sp011, sp100, sp101, sp110, sp111, sp200, sp201, sp210, sp211, sp300, sp301, sp310, sp311,
    spg000, spg001, spg010, spg011, spg100, spg101, spg110, spg111, spg200, spg201, spg210, spg211, spg300, spg301, spg310, spg311 };
#define GEN ((((twmu & twmv) != 255) | chkmask | (setmask != 0)) << 4)

/* --- unpacked 4-bit texture pages: row 128 comes first, so a signed 16-bit VVUU index reaches it all */
static uint8_t *page[32]; static uint32_t pagegen[32]; static uint16_t stale[32]; static uint32_t drawn;     /* stale: one bit for every 16 rows; drawn: pages under the drawing area */
static void touch(int x, int y, int w, int h)
{   /* picture memory changed: note which unpacked pages no longer match */
    int c, y1 = y + h; if (x + w > 1024) { touch(0, y, x + w - 1024, h); w = 1024 - x; } if (y1 > 512) { touch(x, 0, w, y1 - 512); y1 = 512; }
    for (c = x >> 6; c <= (x + w - 1) >> 6; c++) { int b; for (b = y >> 4; b <= (y1 - 1) >> 4; b++) stale[c + (b & 16)] |= 1u << (b & 15); }
}
static void area(void)
{   /* the drawing area moved */
    int c, r; drawn = 0; if (cx1 < cx0 || cy1 < cy0) return; for (r = cy0 >> 8; r <= cy1 >> 8; r++) for (c = cx0 >> 6; c <= cx1 >> 6; c++) { drawn |= 1u << (r * 16 + c); stale[r * 16 + c] = 0xFFFF; }
}
static const uint8_t *unpack(int k)
{
    uint8_t *p = page[k]; int b, y, x; if (!p) { p = page[k] = (uint8_t *)host_alloc(65536) + 32768; stale[k] = 0xFFFF; } pagegen[k]++;
    for (b = 0; b < 16; b++) if (stale[k] >> b & 1) for (y = b * 16; y < b * 16 + 16; y++) {
        const uint16_t *s = &vram[(k >> 4) * 256 + y][(k & 15) * 64]; uint8_t *d = p + (int16_t)(y << 8); for (x = 64; x; x--) { uint32_t t = *s++; *d++ = t & 15; *d++ = t >> 4 & 15; *d++ = t >> 8 & 15; *d++ = t >> 12; } }
    stale[k] = 0; return p;
}
/* --- shaded palettes, remembered ------------------------------------------------- */
typedef struct { uint32_t k0, k1; uint16_t c[16]; uint32_t holes; } Pal;
 static Pal pals[1024]; static uint32_t palgen = 1, palbase = 1;      /* palbase: what all keys have in common, the mask bit and how often the palettes were forgotten */
static void newpals(void);
static uint16_t clutat[32];                      /* where palettes have been read from: a bit for every 64 across, a word for every 16 lines */
static void palwrite(int x, int y, int w, int h)
{   /* picture memory changed: forget the shaded palettes if it may have been a palette */
    uint32_t m = ((2u << ((w > 1024 ? 1023 : w - 1) + (x & 63) >> 6)) - 1) << (x >> 6), b, e; m |= m >> 16; clutkey = ~0u; if (w <= 0 || h <= 0) return; if (h > 512) h = 512;
    for (b = y >> 4, e = (y + h - 1) >> 4; b <= e; b++) if (clutat[b & 31] & m) { newpals(); return; }
}
static void newpals(void) { palgen++; palbase = (setmask != 0) << 14 | (palgen & 0x3FFF); }
static uint32_t rgb15(uint32_t c) { return (c >> 3 & 31) | (c >> 11 & 31) << 5 | (c >> 19 & 31) << 10; }
static __attribute__((noinline)) const Pal *newpal(Pal *p, uint32_t k0, uint32_t rgb)
{   /* semi: keep the texture's own transparency bit instead of the mask bit. nat: for the native picture */
    uint32_t clut = k0 >> 16 & 0x7FFF; int i, semi = k0 >> 15 & 1, nat = k0 >> 31;
    { const uint16_t *s = &vram[clut >> 6 & 511][(clut & 63) * 16]; const uint8_t *r = shade + (rgb & 255) * 32, *g = shade + (rgb >> 8 & 255) * 32, *b = shade + (rgb >> 16 & 255) * 32; uint32_t m = semi ? 0 : setmask; clutat[clut >> 10 & 31] |= 1u << (clut >> 2 & 15); p->k0 = k0; p->k1 = rgb; p->holes = 0;
      if (!nat || semi) { for (i = 0; i < 16; i++) { uint32_t t = s[i]; if (t) p->c[i] = (t & 0x8000) | r[t & 31] | g[t >> 5 & 31] << 5 | b[t >> 10 & 31] << 10 | m; else { p->c[i] = 0; p->holes = 1; } if (t && !p->c[i]) p->c[i] = 0x0400; }
          if (nat) for (i = 0; i < 16; i++) { uint32_t t = p->c[i]; if (t) p->c[i] = five(t) | (t >> 10 & 0x20); }
          return p; }
      /* black is 0 in the native format, and so is a clear texel. Where a palette has both, its colours are marked with a bit that by itself no
       * colour has (the sixth of green without the first), and the row loop takes the mark off again */
      { uint32_t black = 0; for (i = 0; i < 16; i++) { uint32_t t = s[i], c, q; if (!t) { p->c[i] = 0; p->holes = 1; continue; } q = g[t >> 5 & 31]; c = r[t & 31] << 11 | q << 6 | (q << 1 & 0x20) | b[t >> 10 & 31]; if (!c) { if (!(t & 0x8000) && !m) c = 1; else black = 1; } p->c[i] = hswap ? turn(c) : c; }
        if (black && p->holes) { uint32_t mark = hswap ? 0x2000 : 0x20; for (i = 0; i < 16; i++) if (s[i]) p->c[i] ^= mark; p->holes = hswap ? 3 : 2; } } }
    return p;
}
AINL const Pal *pal4(uint32_t clut, uint32_t rgb, int semi, const int nat)
{
    uint32_t k0 = ((uint32_t)nat << 31 | clut << 16 | semi << 15) + palbase, h = ((rgb ^ clut << 7) + nat) * 0x9E3779B1u; Pal *p = &pals[h >> 22];
    return p->k0 == k0 && p->k1 == rgb ? p : newpal(p, k0, rgb);
}
static void loadpal(int tex, uint32_t clut, uint32_t rgb, int shadeit)
{
    uint32_t key = clut << 16 ^ rgb ^ (uint32_t)tex << 30 ^ (uint32_t)shadeit << 29; int i, n = tex == 1 ? 16 : 256; const uint16_t *s = &vram[clut >> 6 & 511][(clut & 63) * 16];
    if (key == clutkey) return;
    clutkey = key;
    if (!shadeit) for (i = 0; i < n; i++) pal[i] = s[i];
    else for (i = 0; i < n; i++) { uint32_t t = s[i]; if (t && !(t = mod(t, rgb & 255, rgb >> 8 & 255, rgb >> 16 & 255))) t = 0x0400; pal[i] = t; }      /* shaded to black is not the same as see-through */
}
/* --- rows of a 4-bit textured triangle -------------------------------------------- */
typedef struct {
    uint16_t *row; int32_t rows, xl, xr, dxl, dxr, x0, x1;      /* edges in 16.16, already rounded up; clip from x0 to before x1 */
    int32_t u, v, duy, dvy, dux, dvx;                            /* 20.12, for x = 0 of the row; steps down and across */
    const uint8_t *tex; const uint16_t *pal; uint32_t holes;      /* 0: no clear texels; 1: colour 0 is clear; 2, 3: and the others are marked, see pal4() */
} Rows;
#ifdef __mc68000__
void gpu_rows4(Rows *);
#else
static void gpu_rows4(Rows *t)
{
    for (; t->rows; t->rows--, t->row += 1024, t->xl += t->dxl, t->xr += t->dxr, t->u += t->duy, t->v += t->dvy) {
        int32_t a = t->xl >> 16, b = t->xr >> 16; uint32_t u, v; uint16_t *d, *e; if (a < t->x0) a = t->x0; if (b > t->x1) b = t->x1; if (b <= a) continue;
        u = t->u + t->dux * a; v = t->v + t->dvx * a; d = t->row + a; e = t->row + b;
        do { uint32_t c = t->pal[t->tex[(int16_t)((v >> 4 & 0xFF00) | (u >> 12 & 255))]]; if (c || !t->holes) *d = t->holes > 1 ? c ^ (t->holes == 3 ? 0x2000 : 0x20) : c; d++; u += t->dux; v += t->dvx; } while (d < e);
    }
}
#endif
/* blended texels: the palette entry says whether a texel is see-through */
AINL void mixrow(uint16_t *d, int n, uint32_t u, uint32_t v, uint32_t du, uint32_t dv, const uint8_t *tex, const uint16_t *pl, int ab)
{
    uint32_t sm = setmask; do {
        uint32_t c = pl[tex[(int16_t)((v >> 4 & 0xFF00) | (u >> 12 & 255))]]; u += du; v += dv;
        if (c) { if (c & 0x8000) { uint32_t f = c & 0x7FFF, b = *d & 0x7FFF, s, m;
                if (ab == 0) c = ((b & 0x7BDE) + (f & 0x7BDE) >> 1) + (b & f & 0x0421);
                else if (ab == 2) { s = b - f + 0x8420; m = (s - ((b ^ f) & 0x8420)) & 0x8420; c = (s - m) & (m - (m >> 5)); }
                else { if (ab == 3) f = f >> 2 & 0x1CE7; s = b + f; m = (s ^ b ^ f) & 0x8420; c = (s - m) | (m - (m >> 5)); }
                c |= 0x8000; } *d = c | sm; }
        d++; } while (--n);
}
static void mix0(uint16_t *d, int n, uint32_t u, uint32_t v, uint32_t du, uint32_t dv, const uint8_t *t, const uint16_t *p) { mixrow(d, n, u, v, du, dv, t, p, 0); }
static void mix1(uint16_t *d, int n, uint32_t u, uint32_t v, uint32_t du, uint32_t dv, const uint8_t *t, const uint16_t *p) { mixrow(d, n, u, v, du, dv, t, p, 1); }
static void mix2(uint16_t *d, int n, uint32_t u, uint32_t v, uint32_t du, uint32_t dv, const uint8_t *t, const uint16_t *p) { mixrow(d, n, u, v, du, dv, t, p, 2); }
static void mix3(uint16_t *d, int n, uint32_t u, uint32_t v, uint32_t du, uint32_t dv, const uint8_t *t, const uint16_t *p) { mixrow(d, n, u, v, du, dv, t, p, 3); }
static void (*const mixes[4])(uint16_t *, int, uint32_t, uint32_t, uint32_t, uint32_t, const uint8_t *, const uint16_t *) = { mix0, mix1, mix2, mix3 };
/* the same two in the native format. There a gap lies between blue and green, but none between green and red */
AINL uint32_t over565(uint32_t b, uint32_t f, const int ab)
{
    uint32_t s, m; if (ab == 0) return ((b & 0xF79E) + (f & 0xF79E) >> 1) + (b & f & 0x0841);
    if (ab == 2) { s = b - f + 0x10820; m = (s - ((b ^ f) & 0x10820)) & 0x10820; return (s - m) & (m - (m >> 5)); }
    if (ab == 3) f = f >> 2 & 0x39C7; m = ((b & f) + (((b ^ f) & 0xF79E) >> 1) & 0x8410) << 1; return (b + f - m) | (m - (m >> 5));
}
AINL void mixrowh(uint16_t *d, int n, uint32_t u, uint32_t v, uint32_t du, uint32_t dv, const uint8_t *tex, const uint16_t *pl, const int ab, const int sw)
{
    do { uint32_t c = pl[tex[(int16_t)((v >> 4 & 0xFF00) | (u >> 12 & 255))]]; u += du; v += dv;
        if (c) { if (c & 0x20) { uint32_t b = *d; if (sw) b = turn(b); c = over565(b & 0xFFDF, c & 0xFFDF, ab); } c = six(c); *d = sw ? turn(c) : c; }
        d++; } while (--n);
}
AINL void overrowh(uint16_t *d, int n, uint32_t r, uint32_t g, uint32_t b, uint32_t dr, uint32_t dg, uint32_t db, const int ab, const int sw)
{
    do { uint32_t f = (r >> 4 & 0xF800) | (g >> 9 & 0x7C0) | (b >> 15 & 0x1F), c = *d; r += dr; g += dg; b += db;
        if (sw) c = turn(c); c = six(over565(c & 0xFFDF, f, ab)); *d++ = sw ? turn(c) : c; } while (--n);
}
#ifdef __mc68000__
void gpu_mix00(Rows *), gpu_mix10(Rows *), gpu_mix20(Rows *), gpu_mix30(Rows *), gpu_mix01(Rows *), gpu_mix11(Rows *), gpu_mix21(Rows *), gpu_mix31(Rows *);
#else
AINL void mixrows(Rows *t, const int ab, const int sw)
{
    for (; t->rows; t->rows--, t->row += 1024, t->xl += t->dxl, t->xr += t->dxr, t->u += t->duy, t->v += t->dvy) {
        int32_t a = t->xl >> 16, b = t->xr >> 16; if (a < t->x0) a = t->x0; if (b > t->x1) b = t->x1; if (b > a) mixrowh(t->row + a, b - a, t->u + t->dux * a, t->v + t->dvx * a, t->dux, t->dvx, t->tex, t->pal, ab, sw); }
}
#define MROWS(a, s) static void gpu_mix##a##s(Rows *t) { mixrows(t, a, s); }
MROWS(0,0) MROWS(1,0) MROWS(2,0) MROWS(3,0) MROWS(0,1) MROWS(1,1) MROWS(2,1) MROWS(3,1)
#endif
static void (*const hmixes[8])(Rows *) = { gpu_mix00, gpu_mix10, gpu_mix20, gpu_mix30, gpu_mix01, gpu_mix11, gpu_mix21, gpu_mix31 };
#define HROWS(a, s) static void overh##a##s(uint16_t *d, int n, uint32_t r, uint32_t g, uint32_t b, uint32_t x, uint32_t y, uint32_t z) { overrowh(d, n, r, g, b, x, y, z, a, s); }
HROWS(0,0) HROWS(1,0) HROWS(2,0) HROWS(3,0) HROWS(0,1) HROWS(1,1) HROWS(2,1) HROWS(3,1)
static void (*const hovers[8])(uint16_t *, int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) = { overh00, overh10, overh20, overh30, overh01, overh11, overh21, overh31 };
/* smooth colour: the ends of a run agree far more often than not, and then so does everything between */
#define MR 0x001F0000u
#define MG 0x03E00000u
#define MB 0x7C000000u
/* and in the native format, blue lowest */
#define HR 0x001F0000u
#define HG 0x07C00000u
#define HB 0xF8000000u
AINL void fill(uint16_t *d, int n, uint32_t c) { if ((long)d & 2) { *d++ = c; n--; } c |= c << 16; { u32a *q = (u32a *)d; int k = n >> 3; for (; k; k--) { *q++ = c; *q++ = c; *q++ = c; *q++ = c; } if (n & 4) { *q++ = c; *q++ = c; } if (n & 2) *q++ = c; if (n & 1) *(uint16_t *)q = c; } }
typedef struct {
    uint16_t *row; int32_t rows, xl, xr, dxl, dxr, x0, x1;      /* as above */
    uint32_t r, g, b, dyr, dyg, dyb, dxr_, dxg, dxb, mask;       /* colours shifted so that their top five bits sit in place in the upper half */
} Smooth;
#ifdef __mc68000__
void gpu_smooth(Smooth *), gpu_smooth565(Smooth *), gpu_smooth565s(Smooth *);
#else
AINL void smooth_(Smooth *t, const int nat, const int sw)
{   /* whole row alike: fill it. Otherwise sixteen at a time, filled if alike, or else pixel by pixel */
    for (; t->rows; t->rows--, t->row += 1024, t->xl += t->dxl, t->xr += t->dxr, t->r += t->dyr, t->g += t->dyg, t->b += t->dyb) {
        int32_t l = t->xl >> 16, e = t->xr >> 16, n, m; uint32_t r, g, b, c; uint16_t *d; if (l < t->x0) l = t->x0; if (e > t->x1) e = t->x1; n = e - l; if (n <= 0) continue;
        r = t->r + t->dxr_ * l; g = t->g + t->dxg * l; b = t->b + t->dxb * l; d = t->row + l; m = n;
        do { uint32_t k = m - 1, z; c = (r & (nat ? HR : MR)) | (g & (nat ? HG : MG)) | (b & (nat ? HB : MB)); z = ((r + t->dxr_ * k) & (nat ? HR : MR)) | ((g + t->dxg * k) & (nat ? HG : MG)) | ((b + t->dxb * k) & (nat ? HB : MB));
            if (z == c) { fill(d, m, nat ? sw ? turn(six(c >> 16)) : six(c >> 16) : c >> 16 | t->mask); d += m; r += t->dxr_ * m; g += t->dxg * m; b += t->dxb * m; n -= m; m = n < 16 ? n : 16; }
            else if (m > 16) m = 16;
            else { n -= m; do { *d++ = nat ? sw ? turn(six(c >> 16)) : six(c >> 16) : c >> 16 | t->mask; r += t->dxr_; g += t->dxg; b += t->dxb; c = (r & (nat ? HR : MR)) | (g & (nat ? HG : MG)) | (b & (nat ? HB : MB)); } while (--m); m = n < 16 ? n : 16; }
        } while (n);
    }
}
static void gpu_smooth(Smooth *t) { smooth_(t, 0, 0); } static void gpu_smooth565(Smooth *t) { smooth_(t, 1, 0); } static void gpu_smooth565s(Smooth *t) { smooth_(t, 1, 1); }
#endif
/* see-through colour, smooth or plain, over the picture: three fields added or taken away at once */
AINL void overrow(uint16_t *d, int n, uint32_t r, uint32_t g, uint32_t b, uint32_t dr, uint32_t dg, uint32_t db, int ab)
{
    uint32_t sm = setmask; do {
        uint32_t f = (r >> 15 & 31) | (g >> 10 & 0x3E0) | (b >> 5 & 0x7C00), c = *d & 0x7FFF, s, m; r += dr; g += dg; b += db;
        if (ab == 0) c = ((c & 0x7BDE) + (f & 0x7BDE) >> 1) + (c & f & 0x0421);
        else if (ab == 2) { s = c - f + 0x8420; m = (s - ((c ^ f) & 0x8420)) & 0x8420; c = (s - m) & (m - (m >> 5)); }
        else { if (ab == 3) f = f >> 2 & 0x1CE7; m = ((c & f) + (((c ^ f) & 0x7BDE) >> 1) & 0x4210) << 1; c = (c + f - m) | (m - (m >> 5)); }      /* half the sum shows which fields are too full, without one spilling into the next */
        *d++ = c | sm; } while (--n);
}
static void over0(uint16_t *d, int n, uint32_t r, uint32_t g, uint32_t b, uint32_t x, uint32_t y, uint32_t z) { overrow(d, n, r, g, b, x, y, z, 0); }
static void over1(uint16_t *d, int n, uint32_t r, uint32_t g, uint32_t b, uint32_t x, uint32_t y, uint32_t z) { overrow(d, n, r, g, b, x, y, z, 1); }
static void over2(uint16_t *d, int n, uint32_t r, uint32_t g, uint32_t b, uint32_t x, uint32_t y, uint32_t z) { overrow(d, n, r, g, b, x, y, z, 2); }
static void over3(uint16_t *d, int n, uint32_t r, uint32_t g, uint32_t b, uint32_t x, uint32_t y, uint32_t z) { overrow(d, n, r, g, b, x, y, z, 3); }
static void (*const overs[4])(uint16_t *, int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) = { over0, over1, over2, over3 };
/* one colour over a run of the picture, two pixels at a time: half and half, or added up to full */
AINL uint32_t turn2(uint32_t c)
{
#ifdef __mc68000__
    __asm__("rol.w #8,%0\n\tswap %0\n\trol.w #8,%0\n\tswap %0" : "+d"(c) : : "cc"); return c;
#else
    return (c << 8 & 0xFF00FF00u) | (c >> 8 & 0x00FF00FFu);
#endif
}
AINL void blend1(uint16_t *d, uint32_t f) { uint32_t c = *d; if (hswap) c = turn(c); c &= 0xFFDF; c = six(abr == 0 ? over565(c, f, 0) : abr == 2 ? over565(c, f, 2) : abr == 3 ? over565(c, f, 3) : over565(c, f, 1)); *d = hswap ? turn(c) : c; }
AINL void blendloop(u32a *q, int k, uint32_t f, const int add, const int sw)
{
    uint32_t h = (f & 0xF79EF79Eu) >> 1, c, m, lo = f & 0x08410841u;
    do { c = *q; if (sw) c = turn2(c);
        if (add) { c &= 0xFFDFFFDFu; m = ((c & f) + (((c ^ f) & 0xF79EF79Eu) >> 1)) & 0x84108410u; c = (c + f - (m << 1)) | ((m << 1) - (m >> 4)); } else c = ((c & 0xF79EF79Eu) >> 1) + h + (c & lo);
        c |= c >> 5 & 0x00200020u; *q++ = sw ? turn2(c) : c; } while (--k);
}
static __attribute__((noinline)) void blendrun(uint16_t *d, int n, uint32_t f)
{
    int k; if (abr == 2) { for (; n; n--) blend1(d++, f); return; } if ((long)d & 2) { blend1(d++, f); n--; } k = n >> 1;
    if (k) { uint32_t g = abr == 3 ? f >> 2 & 0x39C7 : f; g |= g << 16; if (abr == 0) { if (hswap) blendloop((u32a *)d, k, g, 0, 1); else blendloop((u32a *)d, k, g, 0, 0); } else if (hswap) blendloop((u32a *)d, k, g, 1, 1); else blendloop((u32a *)d, k, g, 1, 0); }
    if (n & 1) blend1(d + 2 * k, f);
}
/* the same in the PlayStation's own format, for the normal mode */
static __attribute__((noinline)) void blendrun15(uint16_t *d, int n, uint32_t f)
{
    uint32_t sm = setmask, c; int k; if (abr == 2 || n < 4) { for (; n; n--) { c = blend(*d, f); *d++ = c | sm; } return; } if ((long)d & 2) { c = blend(*d, f); *d++ = c | sm; n--; }
    k = n >> 1; { u32a *q = (u32a *)d; uint32_t g = abr == 3 ? f >> 2 & 0x1CE7 : f, m, h; g |= g << 16; sm |= sm << 16; h = (g & 0x7BDE7BDEu) >> 1; d += 2 * k;
        if (abr == 0) do { c = *q; *q++ = ((c & 0x7BDE7BDEu) >> 1) + h + (c & g & 0x04210421u) | sm; } while (--k);
        else do { c = *q & 0x7FFF7FFFu; m = ((c & g) + (((c ^ g) & 0x7BDE7BDEu) >> 1)) & 0x42104210u; *q++ = (c + g - (m << 1)) | ((m << 1) - (m >> 4)) | sm; } while (--k); }
    if (n & 1) { c = blend(*d, f); *d = c | sm; }
}
enum { GENERAL, SMOOTH, PLAIN, TEXTURED, MIXED, LIT, OVER, TINT };
#define ROW(y) (hi_ ? hi + ((y) << 10) : vram[y])
/* p * 65536 / q for a gradient, to 16 bits. A triangle needs up to ten with the same q, so that is turned round once: 1/q is about r * 2^-(sh + 16) */
typedef struct { uint32_t r; int sh; } Recip;
static Recip recip(int32_t q) { Recip o; uint32_t m = q < 0 ? -q : q; int n = clz(m); o.r = 0xFFFFFFFFu / (m << n >> 15); o.sh = 31 - n; return o; }
static int32_t grad(int32_t p, const Recip *q, int neg)
{
    uint32_t m = p < 0 ? -(uint32_t)p : p; int s = q->sh; if (!m) return 0; if (p < 0) neg = !neg;
    while (m > 0xFFFFF) { m >>= 4; s -= 4; } while (m > 0xFFFF) { m >>= 1; s--; } m = (uint32_t)(uint16_t)m * (uint16_t)q->r; if (s < 0) s = 0; m >>= s; return neg ? -(int32_t)m : (int32_t)m;
}
/* the general loops know the PlayStation's format only: over there and back */
static void spanh(Span *s, void (*f)(Span *)) { static uint16_t t[1024]; uint16_t *d = s->d; int i, n = s->n; for (i = 0; i < n; i++) t[i] = ps1(d[i]); s->d = t; f(s); for (i = 0; i < n; i++) d[i] = native(t[i]); }
typedef struct { int kind, tex, sh, semi; uint32_t rgb, clut; const uint8_t *t; const Pal *pal; void (*f)(Span *); } Draw;
AINL int32_t mag(int32_t v) { return v < 0 ? -v : v; }
/* one triangle; kind is known when this is compiled, so each version only sets up what it needs */
AINL void tri_(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w, const int kind, const int hi_)
{
    const Vtx *t; int32_t area, y, ye, sl, s1, s2, e; const int k0 = kind == SMOOTH || kind == PLAIN || kind == OVER || kind == TINT ? 2 : 0, k1 = kind == SMOOTH || kind == LIT || kind == GENERAL || kind == OVER ? 5 : 2; int32_t dx[5], dy[5], v0[5]; int half;
    if (b->y < a->y) { t = a; a = b; b = t; } if (c->y < a->y) { t = a; a = c; c = t; } if (c->y < b->y) { t = b; b = c; c = t; }
    int32_t x1 = b->x - a->x, y1 = b->y - a->y, x2 = c->x - a->x, y2 = c->y - a->y;
    if (hi_) {                                  /* corners in sixteenths; a pixel belongs to the triangle if its middle does */
        y = a->y + 7 >> 4; ye = c->y + 7 >> 4; if (y < cy0) y = cy0; if (ye > cy1 + 1) ye = cy1 + 1; if (y >= ye) return;
        { int l = cx0 << 4, r = (cx1 + 1) << 4; if ((a->x >= r && b->x >= r && c->x >= r) || (a->x <= l && b->x <= l && c->x <= l)) return; }
        area = x1 * y2 - x2 * y1; if (!area) return;
        gpu_npoly++; gpu_npix += (uint32_t)mag(area) >> 9;
        sl = (x2 << 16) / y2; s1 = y1 ? (x1 << 16) / y1 : 0; s2 = y2 != y1 ? ((x2 - x1) << 16) / (y2 - y1) : 0; e = (a->x << 12) + (sl * (y * 16 + 8 - a->y) >> 4) + 0x7FFF;
    } else {
    if (y2 > 511 || !y2 || x1 > 1023 || x1 < -1023 || x2 > 1023 || x2 < -1023 || x2 - x1 > 1023 || x1 - x2 > 1023) return;
    y = a->y < cy0 ? cy0 : a->y; ye = c->y > cy1 + 1 ? cy1 + 1 : c->y; if (y >= ye) return;
    if ((a->x > cx1 && b->x > cx1 && c->x > cx1) || (a->x <= cx0 && b->x <= cx0 && c->x <= cx0)) return;
    area = x1 * y2 - x2 * y1; if (!area) return;
    gpu_npoly++; gpu_npix += (uint32_t)mag(area) >> 1;                       /* near enough, for the statistics */
    sl = (x2 << 16) / y2; s1 = y1 ? (x1 << 16) / y1 : 0; s2 = y2 != y1 ? ((x2 - x1) << 16) / (y2 - y1) : 0; e = (a->x << 16) + sl * (y - a->y) + 0xFFFF;
    }
    /* attributes for x = 0 of the first row, and their steps */
    Recip rc; if (hi_ && kind != PLAIN && kind != TINT) rc = recip(area);
#define SETUP(i) if (hi_ && i >= k0 && i < k1) { int32_t p = b->a[i] - a->a[i], q = c->a[i] - a->a[i], ox_ = 8 - a->x, oy_ = y * 16 + 8 - a->y; dx[i] = p | q ? grad(p * y2 - q * y1, &rc, area < 0) : 0; dy[i] = p | q ? grad(q * x1 - p * x2, &rc, area < 0) : 0; \
        v0[i] = (a->a[i] << 12) + dx[i] * (ox_ >> 4) + (dx[i] * (ox_ & 15) >> 4) + dy[i] * (oy_ >> 4) + (dy[i] * (oy_ & 15) >> 4); if (i >= 2) v0[i] += 2048; } else \
        if (i >= k0 && i < k1) { int32_t p = b->a[i] - a->a[i], q = c->a[i] - a->a[i]; dx[i] = p | q ? (p * y2 - q * y1) * 4096 / area : 0; dy[i] = p | q ? (q * x1 - p * x2) * 4096 / area : 0; \
        v0[i] = (a->a[i] << 12) + 2048 - dx[i] * a->x + dy[i] * (y - a->y); } else dx[i] = dy[i] = v0[i] = 0;
    SETUP(0) SETUP(1) SETUP(2) SETUP(3) SETUP(4)
    for (half = 0; half < 2; half++) {
        int32_t bm = hi_ ? b->y + 7 >> 4 : b->y, yt = half ? bm : y, yb = half ? ye : bm, n, g, dg, xl, xr, dxl, dxr; if (yt < y) yt = y; if (yb > ye) yb = ye; n = yb - yt; if (n <= 0) continue;
        if (hi_) { if (half) { g = (b->x << 12) + (s2 * (yt * 16 + 8 - b->y) >> 4) + 0x7FFF; dg = s2; } else { g = (a->x << 12) + (s1 * (yt * 16 + 8 - a->y) >> 4) + 0x7FFF; dg = s1; } }
        else if (half) { g = (b->x << 16) + s2 * (yt - b->y) + 0xFFFF; dg = s2; } else { g = (a->x << 16) + s1 * (yt - a->y) + 0xFFFF; dg = s1; }
        if (area < 0) { xl = g; xr = e; dxl = dg; dxr = sl; } else { xl = e; xr = g; dxl = sl; dxr = dg; } e += sl * n;
        if (kind == TEXTURED || kind == LIT || (hi_ && kind == MIXED)) {
            Rows r; r.row = ROW(yt); r.xl = xl; r.xr = xr; r.dxl = dxl; r.dxr = dxr; r.x0 = cx0; r.x1 = cx1 + 1; r.u = v0[0]; r.v = v0[1]; r.duy = dy[0]; r.dvy = dy[1]; r.dux = dx[0]; r.dvx = dx[1]; r.tex = w->t; v0[0] += dy[0] * n; v0[1] += dy[1] * n;
            if (hi_ && kind == MIXED) { r.pal = w->pal->c; r.holes = 1; r.rows = n; hmixes[abr + 4 * hswap](&r); continue; }
            if (kind == TEXTURED) { r.pal = w->pal->c; r.holes = w->pal->holes; r.rows = n; gpu_rows4(&r); continue; }
            /* lit: one shaded palette for as many rows as the light allows, taken at their middle. Steep light across a row: a few pieces */
            { int32_t gx = mag(dx[2]), gy = mag(dy[2] + dx[2] * (dxl >> 16)), z; z = mag(dx[3]); if (z > gx) gx = z; z = mag(dx[4]); if (z > gx) gx = z; z = mag(dy[3] + dx[3] * (dxl >> 16)); if (z > gy) gy = z; z = mag(dy[4] + dx[4] * (dxl >> 16)); if (z > gy) gy = z;
              gy = gy ? 6 * 4096 / gy : n; if (gy < 1) gy = 1;
              while (n) {
                int32_t k = gy, l, h, m; if (k > n) k = n; n -= k;
                z = k >> 1; l = r.xl + dxl * z >> 16; h = r.xr + dxr * z >> 16; if (l < cx0) l = cx0; if (h > cx1 + 1) h = cx1 + 1; m = h - l; if (m < 1) m = 1;
                { int32_t pieces = 1, i, wd = m, x = l, cr = v0[2] + dy[2] * z, cg = v0[3] + dy[3] * z, cb = v0[4] + dy[4] * z; if (gx * m > 14 * 4096) { while (gx * wd > 14 * 4096 && wd > 6) { wd = (wd + 1) >> 1; pieces <<= 1; } }
                  if (pieces > 1) { int32_t u = r.u, v = r.v, el = r.xl, er = r.xr; uint16_t *row = r.row; for (i = 0; i < pieces; i++, x += wd) {
                        int32_t md = x + (wd >> 1); const Pal *p = pal4(w->clut, (cr + dx[2] * md >> 15 & 31) << 3 | (cg + dx[3] * md >> 15 & 31) << 11 | (cb + dx[4] * md >> 15 & 31) << 19 | 0x040404, 0, hi_);
                        r.row = row; r.xl = el; r.xr = er; r.u = u; r.v = v; r.rows = k; r.x0 = i ? x : cx0; r.x1 = i < pieces - 1 ? x + wd : cx1 + 1; if (r.x1 > cx1 + 1) r.x1 = cx1 + 1; r.pal = p->c; r.holes = p->holes; gpu_rows4(&r); } }
                  else { int32_t md = l + (m >> 1); const Pal *p = pal4(w->clut, (cr + dx[2] * md >> 15 & 31) << 3 | (cg + dx[3] * md >> 15 & 31) << 11 | (cb + dx[4] * md >> 15 & 31) << 19 | 0x040404, 0, hi_); r.x0 = cx0; r.x1 = cx1 + 1; r.pal = p->c; r.holes = p->holes; r.rows = k; gpu_rows4(&r); } }
                v0[2] += dy[2] * k; v0[3] += dy[3] * k; v0[4] += dy[4] * k;
              } }
            continue;
        }
        if (kind == SMOOTH) {
            Smooth r; r.row = ROW(yt); r.rows = n; r.xl = xl; r.xr = xr; r.dxl = dxl; r.dxr = dxr; r.x0 = cx0; r.x1 = cx1 + 1; r.mask = setmask;
            if (hi_) { r.r = v0[4] << 1; r.g = v0[3] << 7; r.b = (uint32_t)v0[2] << 12; r.dyr = dy[4] << 1; r.dyg = dy[3] << 7; r.dyb = (uint32_t)dy[2] << 12; r.dxr_ = dx[4] << 1; r.dxg = dx[3] << 7; r.dxb = (uint32_t)dx[2] << 12; }
            else { r.r = v0[2] << 1; r.g = v0[3] << 6; r.b = v0[4] << 11; r.dyr = dy[2] << 1; r.dyg = dy[3] << 6; r.dyb = dy[4] << 11; r.dxr_ = dx[2] << 1; r.dxg = dx[3] << 6; r.dxb = dx[4] << 11; }
            v0[2] += dy[2] * n; v0[3] += dy[3] * n; v0[4] += dy[4] * n; if (!hi_) gpu_smooth(&r); else if (hswap) gpu_smooth565s(&r); else gpu_smooth565(&r); continue;
        }
        { uint16_t *row = ROW(yt); Span s; int i; if (kind == GENERAL) { s.rgb = w->rgb; for (i = 0; i < 5; i++) s.dx[i] = dx[i]; }
          for (; n; n--, row += 1024, xl += dxl, xr += dxr) {
            int32_t l = xl >> 16, r = xr >> 16; if (l < cx0) l = cx0; if (r > cx1 + 1) r = cx1 + 1;
            if (r > l) {
                if (kind == GENERAL) { s.d = row + l; s.n = r - l; for (i = 0; i < 5; i++) s.a[i] = v0[i] + dx[i] * l; if (hi_) spanh(&s, w->f); else w->f(&s); }
                else if (kind == OVER) (hi_ ? hovers[abr + 4 * hswap] : overs[abr])(row + l, r - l, v0[2] + dx[2] * l, v0[3] + dx[3] * l, v0[4] + dx[4] * l, dx[2], dx[3], dx[4]);
                else if (kind == PLAIN) fill(row + l, r - l, hi_ ? w->rgb : w->rgb | setmask);
                else if (kind == TINT) (hi_ ? blendrun : blendrun15)(row + l, r - l, w->rgb);
                else mixes[abr](row + l, r - l, v0[0] + dx[0] * l, v0[1] + dx[1] * l, dx[0], dx[1], w->t, w->pal->c);
            }
            if (kind != PLAIN && kind != OVER && kind != TINT) { v0[0] += dy[0]; v0[1] += dy[1]; } if (kind == GENERAL || kind == OVER) { v0[2] += dy[2]; v0[3] += dy[3]; v0[4] += dy[4]; }
          } }
    }
}
static void t_general(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, GENERAL, 0); }
static void h_general(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, GENERAL, 1); }
static void t_smooth(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, SMOOTH, 0); }
static void h_smooth(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, SMOOTH, 1); }
static void t_plain(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, PLAIN, 0); }
static void h_plain(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, PLAIN, 1); }
static void t_textured(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, TEXTURED, 0); }
static void h_textured(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, TEXTURED, 1); }
static void t_mixed(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, MIXED, 0); }
static void h_mixed(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, MIXED, 1); }
static void t_lit(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, LIT, 0); }
static void h_lit(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, LIT, 1); }
static void t_over(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, OVER, 0); }
static void h_over(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, OVER, 1); }
static void t_tint(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, TINT, 0); }
static void h_tint(const Vtx *a, const Vtx *b, const Vtx *c, const Draw *w) { tri_(a, b, c, w, TINT, 1); }
static void (*const tris[8])(const Vtx *, const Vtx *, const Vtx *, const Draw *) = { t_general, t_smooth, t_plain, t_textured, t_mixed, t_lit, t_over, t_tint },
    (*const htris[8])(const Vtx *, const Vtx *, const Vtx *, const Draw *) = { h_general, h_smooth, h_plain, h_textured, h_mixed, h_lit, h_over, h_tint };
static void touch(int, int, int, int), palwrite(int, int, int, int);
/* the picture area as the game would find it: from its enlarged copy, and back */
static void pull(int x, int y, int w, int h) { int i, j; for (j = y; j < y + h; j++) for (i = x; i < x + w; i++) vram[j & 511][i] = ps1(hi[((((j & 511) * 2 + 1) * gpu_hh >> 9) << 10) + ((i * 2 + 1) * gpu_hw >> 10)]); palwrite(x, y, w, h); touch(x, y, w, h); }
static void push(int x, int y, int w, int h) { int i, j, x1 = HX(x + w), y1 = HY(y + h); if (y1 > 2 * gpu_hh) y1 = 2 * gpu_hh; for (j = HY(y); j < y1; j++) { const uint16_t *v = vram[j * 256 / gpu_hh]; uint16_t *d = hi + (j << 10); for (i = HX(x); i < x1; i++) d[i] = native(v[i * 512 / gpu_hw]); } }
static void pullpage(void)
{   /* a texture taken from the picture itself */
    int b = tpy >> 8, own = cy0 >= gpu_hh == b; if (!(hdirty >> b & 1) || (own && hself)) return; pull(0, b * 256, 512, 256); hdirty &= ~(1 << b); if (own) hself = 1;
}
static void settp(uint32_t v) { tpx = (v & 15) * 64; tpy = (v >> 4 & 1) * 256; abr = v >> 5 & 3; tpm = v >> 7 & 3; }
#define SX(w) (((int32_t)((w) << 21) >> 21) + ox)
#define SY(w) (((int32_t)((w) << 5) >> 21) + oy)
/* An upright sprite or letter squeezed to 320 across. Each pixel covers 1.6 of the original's
 * columns, up to three of them; they are averaged by how much of the pixel each one fills. */
#define SPREAD(c) (((c) | (uint32_t)(c) << 16) & 0x03E07C1Fu)
static void squeezed(int x, int y, int wd, int h, int u, int v, int uw, int vh, const uint8_t *tex, const Pal *p, int semi)
{
    static struct { int16_t u[3], n; uint8_t w[4]; } t[320]; int a = NX(x), b = NX(x + wd - 1), i, j, dv = vh * 4096 / h, vv = (v << 12) + (dv >> 1);
    if (a < cx0) a = cx0; if (b > cx1) b = cx1; if (y < cy0) { vv += dv * (cy0 - y); h -= cy0 - y; y = cy0; } if (y + h > cy1 + 1) h = cy1 + 1 - y; if (b - a >= 320) return;
    for (i = a; i <= b; i++) {      /* pixel i runs from 8i to 8i + 8 in units where a column is 5 wide */
        int n = 0, bare = 8, q; for (q = i * 8 / 5; q * 5 < i * 8 + 8; q++) { int l = q * 5 > i * 8 ? q * 5 : i * 8, r = q * 5 + 5 < i * 8 + 8 ? q * 5 + 5 : i * 8 + 8, c = q - x; if (c < 0 || c >= wd || r <= l) continue; t[i - a].u[n] = (uw == wd ? u + c : u + (2 * c + 1) * uw / (2 * wd)) & 255; t[i - a].w[n++] = r - l; bare -= r - l; }
        t[i - a].n = n; t[i - a].w[3] = bare; }
    for (; h > 0; h--, y++, vv += dv) { const uint8_t *r = tex + (int16_t)((vv >> 12 & 255) << 8); uint16_t *d = &vram[y][a];
        for (i = 0; i <= b - a; i++, d++) {
            uint32_t sum = 0, bg = *d, c; int k, bare = t[i].w[3];
            for (k = 0; k < t[i].n; k++) { c = p->c[r[t[i].u[k]]]; if (!c) { bare += t[i].w[k]; continue; } if (semi && c & 0x8000) c = blend(bg, c); sum += SPREAD(c & 0x7FFF) * t[i].w[k]; }
            if (bare == 8) continue; if (bare) sum += SPREAD(bg & 0x7FFF) * bare; sum = sum >> 3 & 0x03E07C1Fu; *d = (sum | sum >> 16) & 0x7FFF | setmask; } }
}
/* blend() without its table and its three fields one by one */
AINL uint32_t mixed(uint32_t b, uint32_t f)
{
    uint32_t s, m; b &= 0x7FFF; f &= 0x7FFF; if (abr == 0) return ((b & 0x7BDE) + (f & 0x7BDE) >> 1) + (b & f & 0x0421);
    if (abr == 2) { s = b - f + 0x8420; m = (s - ((b ^ f) & 0x8420)) & 0x8420; return (s - m) & (m - (m >> 5)); }
    if (abr == 3) f = f >> 2 & 0x1CE7; m = ((b & f) + (((b ^ f) & 0x7BDE) >> 1) & 0x4210) << 1; return (b + f - m) | (m - (m >> 5));
}
/* Lettering for HIGH. Down, a texel is always a whole number of pixels. Across it depends on the size:
 * - the large letters, which the game itself draws twice as wide as their pattern, keep their true width: each column of the pattern gets two
 *   pixels or three, the same way from both ends, so that a letter's two uprights are alike
 * - in small print one pixel more or less would show. There a texel is a whole number of pixels too, and the letters of a line are set again
 *   side by side from where the line begins, as far apart as the pattern has them. For that they are held back until the line is complete
 * - if no whole number is near (800x600), small letters are averaged across */
typedef struct { int x, y, w, h, u, v, uw, vh; } Letter; static Letter line_[96]; static int nline, lsemi, labr, lpg; static Pal lpal; static uint32_t lclut, lcol;
/* Lettering, signs and panels are the same from picture to picture. Each is worked out once, as a list of runs, and kept: rows of
 *   times the row is repeated, its length here, then for each run
 *   how many pixels to skip | 0 << 12, how many, the colour                in one colour
 *                           | 1 << 12, how many, the colour                see-through, in one colour
 *                           | 2 << 12, four shares and four colours        one pixel at an edge: each share is in 1/32, and its top bits say
 *                                                                          what it is a share of: 0 the picture, 1 the colour, 2 that see-through
 * A piece that is too large, or is there once only, is drawn row by row as it is worked out. */
typedef struct { uint32_t k[5]; uint16_t c[16]; uint16_t *p; int rows; } Piece; static Piece pieces[512]; static uint16_t pool[262144], rowbuf[8192]; static uint32_t pooln; uint32_t gpu_pieces, gpu_piecenew;
static uint16_t *rp, *rowp, *prevp; static int rt, rs, rn, rx, rrows, keep_, px0, py0; static uint32_t rc;
static void play(const uint16_t *p, int rows, int x0, int y);
static void flushrun(void) { if (rn) { *rp++ = (rs - rx) | rt << 12; *rp++ = rn; *rp++ = rc; rx = rs + rn; rn = 0; } }
AINL void put(int i, int t, uint32_t c) { if (rn && rt == t && rc == c && rs + rn == i) rn++; else { flushrun(); rt = t; rs = i; rn = 1; rc = c; } }
AINL void putn(int i, int n, int t, uint32_t c) { if (n > 0) { flushrun(); rt = t; rs = i; rn = n; rc = c; } }
/* a texel's colour, as the palette has it: in full, or see-through */
AINL void texel(int i, uint32_t c, int semi) { if (semi && c & 0x8000) put(i, 1, five(c & 0x7FFF)); else put(i, 0, native(c & 0x7FFF)); }
static void edge(int i, const uint32_t *c, const int *w, int semi) { int k; flushrun(); *rp++ = (i - rx) | 2 << 12; for (k = 0; k < 4; k += 2) *rp++ = (w[k] | (!c[k] ? 0 : semi && c[k] & 0x8000 ? 128 : 64)) << 8 | (w[k + 1] | (!c[k + 1] ? 0 : semi && c[k + 1] & 0x8000 ? 128 : 64)); for (k = 0; k < 4; k++) *rp++ = c[k]; rx = i + 1; }
static void rowbegin(void) { rowp = rp; rp += 2; rx = rn = 0; }
static void rowend(int times)
{
    int n, i; flushrun(); n = rp - rowp; rowp[0] = times; rowp[1] = n; if (!keep_) { play(rowp, 1, px0, py0); py0 += times; rp = rowp; return; }
    if (prevp && prevp[1] == n) { for (i = 2; i < n && prevp[i] == rowp[i]; i++); if (i == n) { prevp[0] += times; rp = rowp; return; } }
    prevp = rowp; rrows++;
}
/* is this piece there already? Then draw it. If not, get ready to take it down. size: how many pixels at most */
static Piece *newpiece; static int o_rows, piecenext; static int oldpiece(int kind, int pg, int u, int v, int uw, int vh, int w, int h, int at, const uint16_t *pl, int x, int y)
{
    uint32_t k0 = kind | pg << 24, k1 = u | v << 8 | uw << 16 | (uint32_t)vh << 24, k2 = w | (uint32_t)h << 16, q = k0 ^ k1 ^ k2 * 5 ^ at; const u32a *a = (const u32a *)pl; Piece *o, *z = 0; int i, n; gpu_pieces++; px0 = x; py0 = y; prevp = 0; rrows = 0;
    if (w * h > 6000) { keep_ = 0; newpiece = 0; rp = rowbuf; gpu_piecenew++; return 0; }
    for (i = 0; i < 8; i++) q = (q << 5 | q >> 27) ^ a[i]; q = q * 0x9E3779B1u >> 23;
    for (n = 0; n < 4; n++) { const u32a *b; o = &pieces[q ^ n]; if (!o->p) { z = o; continue; } if (o->k[0] != k0 || o->k[1] != k1 || o->k[2] != k2 || o->k[3] != pagegen[pg] || o->k[4] != (uint32_t)at) continue;
        b = (const u32a *)o->c; for (i = 0; i < 8 && a[i] == b[i]; i++); if (i == 8) { o_rows = o->rows; if (o_rows > 0) play(o->p, o_rows, x, y); return 1; } }
    gpu_piecenew++; if (pooln + h * 2 + w * h * 7 > sizeof pool / 2) { for (i = 0; i < 512; i++) pieces[i].p = 0; pooln = 0; }
    if (!z) { z = &pieces[q ^ (++piecenext & 3)]; } newpiece = o = z;
    keep_ = 1; rp = pool + pooln; o->p = 0; o->k[0] = k0; o->k[1] = k1; o->k[2] = k2; o->k[3] = pagegen[pg]; o->k[4] = at; for (i = 0; i < 16; i++) o->c[i] = pl[i]; return 0;
}
static void donepiece(void) { if (!keep_) return; newpiece->p = pool + pooln; newpiece->rows = rrows; pooln = rp - pool; play(newpiece->p, rrows, px0, py0); }
static void edgepixel(uint16_t *d, const uint16_t *p)
{
    uint32_t bg = ps1(*d), sum = 0; int k; for (k = 0; k < 4; k++) { int w = p[k >> 1] >> (k & 1 ? 0 : 8) & 255; uint32_t f = p[2 + k]; if (w < 64) f = bg; else if (w >= 128) f = mixed(bg, f); sum += SPREAD(f & 0x7FFF) * (w & 63); }
    sum = sum >> 5 & 0x03E07C1Fu; *d = native((sum | sum >> 16) & 0x7FFF);
}
static void play(const uint16_t *p, int rows, int x0, int y)
{
    for (; rows; rows--, p += p[1]) { int times = p[0]; const uint16_t *e = p + p[1];
        for (; times; times--, y++) { const uint16_t *q = p + 2; uint16_t *d; int x = x0; if (y < cy0 || y > cy1) continue; d = hi + (y << 10);
            while (q < e) { int t = q[0] >> 12, n, a, b; x += q[0] & 0xFFF; if (t == 2) { if (x >= cx0 && x <= cx1) edgepixel(d + x, q + 1); x++; q += 7; continue; }
                n = q[1]; a = x; b = x + n; x = b; if (a < cx0) a = cx0; if (b > cx1 + 1) b = cx1 + 1; n = b - a; if (n > 0) { if (t) blendrun(d + a, n, q[2]); else if (n > 6) fill(d + a, n, q[2]); else { uint16_t *o = d + a; uint32_t c = q[2]; do *o++ = c; while (--n); } } q += 3; } } }
}
/* which column of the pattern each of w pixels shows. The first column of a letter is empty, to keep it off the one before; the others are shared
 * out evenly from both ends, so that a letter's two uprights are alike */
static void columns(uint8_t *q, int w, int uw, int apart)
{
    int i, wi = apart ? (2 * w * (uw - 1) + uw) / (2 * uw) : w, s = w - wi, n = apart ? uw - 1 : uw, c = apart, e = n; if (w > 1024) w = 1024; for (i = 0; i < w; i++) { if (i < s) { q[i] = 0; continue; } while (e >= 2 * wi) { e -= 2 * wi; c++; } q[i] = c; e += 2 * n; }
}
static __attribute__((noinline)) void letter(int x0, int y0, int w, int u, int v, int uw, int vh, int iy, int pg, const uint16_t *pl, int semi, int soft)
{
    static uint8_t qs[1024]; const uint8_t *tex = page[pg]; int apart = uw > 1, i, j; if (w <= 0 || w > 1024 || oldpiece(1 | semi << 4 | abr << 5 | soft << 7 | iy << 8, pg, u, v, uw, vh, w, vh * iy, 0, pl, x0, y0)) return;
    if (!soft) { for (j = 0; j < vh; j++) if (pl[tex[(int16_t)(((v + j) & 255) << 8 | (u & 255))]]) apart = 0; columns(qs, w, uw, apart); }
    for (j = 0; j < vh; j++) { const uint8_t *t = tex + (int16_t)(((v + j) & 255) << 8); rowbegin();
        for (i = 0; i < w; i++) { int q = soft ? i * uw / w : qs[i], e, l = 16; uint32_t c; if (soft) { e = (q + 1) * w; if ((i + 1) * uw > e && q + 1 < uw) l = ((e - i * uw) * 32 + uw) / (2 * uw); } c = pl[t[u + q & 255]];
            if (l == 16) { if (c) texel(i, c, semi); continue; }
            { uint32_t two[4] = { c, pl[t[u + q + 1 & 255]], 0, 0 }; int part[4] = { l * 2, (16 - l) * 2, 0, 0 }; if (two[0] | two[1]) edge(i, two, part, semi); } }
        rowend(iy); }
    donepiece();
}
/* The same for letters that are the clear part of a ground: ink is colour 0, everything else is ground. The ground fills its place to the edge, and
 * reaches one texel into a clear border, so that no seam is left between it and the panel it sits in */
static __attribute__((noinline)) void hole(int x0, int y0, int w, int h, int u, int v, int uw, int vh, int pg, const uint16_t *pl)
{
    static uint8_t q[1024]; const uint8_t *tex = page[pg]; int i, j, iy = (2 * h + vh) / (2 * vh), top; uint32_t g = 0; if (w <= 0 || h <= 0 || w > 1024 || oldpiece(2, pg, u, v, uw, vh, w, h, 0, pl, x0, y0)) return; if (!iy) iy = 1; top = (h - vh * iy) / 2;
#define TX(i, j) tex[(int16_t)(((v + (j)) & 255) << 8 | ((u + (i)) & 255))]
    for (j = 0; j < vh && !g; j++) for (i = 0; i < uw; i++) if ((g = pl[TX(i, j)])) break;
    columns(q, w, uw, 1);
    for (j = 0; j < h; j++) { int r = j < top ? 0 : (j - top) / iy; if (r >= vh) r = vh - 1; rowbegin();
        if (g) for (i = 0; i < w; i++) { int c = q[i], t = TX(c, r), m, n, near = t && pl[t]; if (!t) continue;
            for (n = -1; n < 2 && !near; n++) for (m = -1; m < 2; m++) if (c + m >= 0 && c + m < uw && r + n >= 0 && r + n < vh && (!(t = TX(c + m, r + n)) || pl[t])) near = 1;
            if (near) texel(i, g, 0); }
        rowend(1); }
#undef TX
    donepiece();
}
static int across(void) { int n = (gpu_hw + 256) >> 9, d = gpu_hw - n * 512; return n && d <= 128 && d >= -128 ? n : 0; }      /* pixels to a texel in small print, or 0 */
/* Boxes in the menus are straight lines and, for the notched corner, a small picture of lines. Both are drawn with the same pen, from the
 * same places, so that they run into each other. The pen is as high as the lettering's pixels, and as wide as it is high; where the game's pixels fit
 * exactly it is one of those */
static int pen_h(void) { return (gpu_hh + 128) >> 8; }
static int pen_w(void) { return gpu_hw & 511 ? pen_h() : gpu_hw >> 9; }
static void penfill(int x0, int y0, int x1, int y1, uint32_t c)
{
    if (x0 < cx0) x0 = cx0; if (x1 > cx1 + 1) x1 = cx1 + 1; if (y0 < cy0) y0 = cy0; if (y1 > cy1 + 1) y1 = cy1 + 1; c = native(c); if (x0 < x1) for (; y0 < y1; y0++) fill(hi + (y0 << 10) + x0, x1 - x0, c);
}
static __attribute__((noinline)) int drawn_with_pen(int gx, int gy, int u, int v, int uw, int vh, const uint8_t *tex, const Pal *p)
{   /* is it such a picture? One colour, and thin. Then a texel reaches as far as the pen, and on to the next one it touches, or to the picture's end, where a line goes on */
    int i, j, k, n = 0; uint32_t c = 0; const uint8_t *t;
#define INK(i, j) ((i) >= 0 && (i) < uw && (j) >= 0 && (j) < vh && p->c[tex[(int16_t)(((v + (j)) & 255) << 8 | ((u + (i)) & 255))]])
    if (uw > 32 || vh > 32) return 0;
    for (j = 0; j < vh; j++) for (i = 0; i < uw; i++) { t = tex + (int16_t)(((v + j) & 255) << 8 | ((u + i) & 255)); k = p->c[*t]; if (!k) continue; if (c && k != c) return 0; c = k; n++; if (INK(i + 1, j) && INK(i, j + 1) && INK(i + 1, j + 1)) return 0; }
    if (!n) return 0;
    if (!(c & 0x739C)) c = 0;                           /* all but black: the lines beside it are black */
    for (j = 0; j < vh; j++) for (i = 0; i < uw; i++) if (INK(i, j)) { int x = HX(gx + i), y = HY(gy + j), x1 = x + pen_w(), y1 = y + pen_h(); if (x1 < HX(gx + i + 1) && (i + 1 == uw || INK(i + 1, j) || INK(i + 1, j - 1) || INK(i + 1, j + 1))) x1 = HX(gx + i + 1); if (y1 < HY(gy + j + 1) && (j + 1 == vh || INK(i, j + 1))) y1 = HY(gy + j + 1); penfill(x, y, x1, y1, c | setmask); }
    return 1;
}
static void setline(void)
{   /* the line is complete. Between words the pattern leaves two to four pixels, too few to tell them apart: they get two more as far as the
     * room allows that the line had */
    int i, j, n = nline, x, end, gaps = 0, ix = across(), keep = abr, more; Letter t; if (!n) return; nline = 0;
    for (i = 1; i < n; i++) { t = line_[i]; for (j = i; j && line_[j - 1].x > t.x; j--) line_[j] = line_[j - 1]; line_[j] = t; }
    for (x = line_[0].uw, i = 1; i < n; i++) { j = line_[i].x - line_[i - 1].x - line_[i - 1].w; gaps += j > 0; x += j + line_[i].uw; }
    end = line_[n - 1].x + line_[n - 1].w; more = gaps ? (HX(end) - HX(line_[0].x) - x * ix) / gaps : 0; if (more < 0) more = 0; if (more > 2 * ix) more = 2 * ix;
    for (abr = labr, x = HX(line_[0].x), i = 0; i < n; i++) { const Letter *k = &line_[i]; int iy = (k->h * gpu_hh / 128 + k->vh) / (2 * k->vh), H = HY(k->y + k->h) - HY(k->y); if (!iy) iy = 1;
        if (i) { j = k->x - k[-1].x - k[-1].w; x += (k[-1].w + j) * ix + (j > 0 ? more : 0); }
        letter(x, HY(k->y) + (H - k->vh * iy) / 2, k->uw * ix, k->u, k->v, k->uw, k->vh, iy, lpg, lpal.c, lsemi, 0); }
    abr = keep;
}
/* A panel of one colour with notched corners, and holes for the digits that hole() puts there: every edge goes where that place on the screen
 * begins, sharp, so that whatever touches it there fits. The digits' pattern is enlarged by a whole number: where that was rounded up they may be a
 * line taller than the hole, and the hole begins a line sooner */
static __attribute__((noinline)) int panel(int gx, int gy, int u, int v, int uw, int vh, int pg, const Pal *p)
{
    int8_t last[256]; int i, j, a, X = HX(gx), Y = HY(gy); uint32_t c = 0, k; const uint8_t *t, *tex = page[pg];
    if (uw > 255 || vh > 127) return 0; memset(last, -1, uw);
    /* is it one? Remembered like the piece itself, with no rows if not */
    { int w = HX(gx + uw) - X, h = HY(gy + vh) - Y; newpiece = 0; if (oldpiece(3, pg, u, v, uw, vh, w, h, gx | gy << 12, p->c, X, Y)) return o_rows >= 0; }
    for (j = 0; j < vh; j++) { t = tex + (int16_t)(((v + j) & 255) << 8); for (i = 0; i < uw; i++) if ((k = p->c[t[(u + i) & 255]])) { if (k != c) { if (c) { if (keep_) { newpiece->p = pool + pooln; newpiece->rows = -1; } return 0; } c = k; } last[i] = j; } }
    c = native(c & 0x7FFF);
    for (j = 0; j < vh; j++) { int y0 = HY(gy + j), y1 = HY(gy + j + 1), odd = pen_h() * 256 > gpu_hh && j + 1 < vh, z = y1 - odd; const uint8_t *n = tex + (int16_t)(((v + j + 1) & 255) << 8); t = tex + (int16_t)(((v + j) & 255) << 8);
        if (z > y0) { rowbegin(); for (i = 0; i < uw; i++) if (p->c[t[(u + i) & 255]]) { for (a = i; i < uw && p->c[t[(u + i) & 255]]; i++); putn(HX(gx + a) - X, HX(gx + i) - HX(gx + a), 0, c); } rowend(z - y0); }
        if (odd) { rowbegin(); for (i = 0; i < uw; i++) if (p->c[t[(u + i) & 255]]) { for (a = i; i < uw && p->c[t[(u + i) & 255]] && (p->c[n[(u + i) & 255]] || j + 1 > last[i]); i++); putn(HX(gx + a) - X, HX(gx + i) - HX(gx + a), 0, c); } rowend(1); } }
    donepiece(); return 1;
}
/* Signs and panels have to meet their neighbours, so they keep their exact size: each pixel is the average of the texels it covers, and what
 * lies behind shows through where a texel is clear */
static __attribute__((noinline)) void enlarged(int x0, int y0, int x1, int y1, int u, int v, int uw, int vh, int ground, int pg, const Pal *p, int semi)
{
    typedef struct { uint8_t u0, u1, w0, pad; } Col; static Col t[1024]; const uint8_t *tex = page[pg]; int i, j, gr = ground, w = x1 - x0, h = y1 - y0; if (w <= 0 || h <= 0 || w > 1024) return;
    if (uw == 1 && vh == 1) {   /* a bar of one colour */
        uint32_t c = p->c[tex[(int16_t)((v & 255) << 8 | (u & 255))]]; if (!c) return; keep_ = 0; rp = rowbuf; px0 = x0; py0 = y0; rowbegin(); if (semi && c & 0x8000) putn(0, w, 1, five(c & 0x7FFF)); else putn(0, w, 0, native(c & 0x7FFF)); rowend(h); return; }
    if (oldpiece(4 | semi << 4 | abr << 5 | ground << 7, pg, u, v, uw, vh, w, h, 0, p->c, x0, y0)) return;
    if (ground) for (j = 0; j < vh; j++) if (p->c[tex[(int16_t)(((v + j) & 255) << 8 | (u & 255))]]) ground = 0;      /* an empty first column only keeps the letters apart: fill it like the second */
    /* which texels a column covers, and how much of it (in eighths) is the first one's. l and e: where the column and the texel's end lie, in units of 1/w texel */
    { int q = 0, e = w, l = 0; Col *k = t; for (i = 0; i < w; i++, l += uw) { while (l >= e) { q++; e += w; } k->u0 = k->u1 = u + q; k->w0 = 8; if (l + uw > e && q + 1 < uw) { k->u1 = u + q + 1; k->w0 = ((e - l) * 16 + uw) / (2 * uw); } if (ground && !q) k->u0 = u + 1; k++; } }
    { int q = 0, e = h, l = 0; for (j = 0; j < h; j++, l += vh) { int wy = 4; const uint8_t *r0, *r1; const Col *k; while (l >= e) { q++; e += h; } if (l + vh > e && q + 1 < vh) wy = ((e - l) * 8 + vh) / (2 * vh);
        r0 = tex + (int16_t)(((v + q) & 255) << 8); r1 = wy < 4 ? tex + (int16_t)(((v + q + 1) & 255) << 8) : r0; rowbegin();
        for (k = t, i = 0; i < w; i++, k++) {
            uint32_t c[4], o = r0[k->u0]; int n, wx, part[4];
            if (o == r0[k->u1] && (r0 == r1 || (o == r1[k->u0] && o == r1[k->u1]))) { o = p->c[o]; if (o) texel(i, o, semi); continue; }      /* all alike, as nearly everywhere */
            wx = k->w0; c[0] = p->c[o]; c[1] = p->c[r0[k->u1]]; c[2] = p->c[r1[k->u0]]; c[3] = p->c[r1[k->u1]];
            if (!(c[0] | c[1] | c[2] | c[3])) continue;
            if (gr) { o = c[0] ? c[0] : c[1] ? c[1] : c[2] ? c[2] : c[3]; if (!c[0] && r0[k->u0]) c[0] = o; if (!c[1] && r0[k->u1]) c[1] = o; if (!c[2] && r1[k->u0]) c[2] = o; if (!c[3] && r1[k->u1]) c[3] = o; }      /* clear, but not ink: ground up to its edge, or a seam shows */
            for (n = 0; n < 4; n++) part[n] = (n & 1 ? 8 - wx : wx) * (n & 2 ? 4 - wy : wy); edge(i, c, part, semi); }
        rowend(1); } }
    donepiece();
}
static void poly(const uint32_t *w)
{
    uint32_t c = w[0] >> 24, col = w[0] & 0xFFFFFF; int g = c >> 4 & 1, q = c >> 3 & 1, tx = c >> 2 & 1, semi = c >> 1 & 1, raw = c & 1, i, n = 3 + q, tex = 0, sh = g, ok[2]; Vtx v[4]; uint32_t clut = 0;
    for (i = 0; i < n; i++) {
        uint32_t chc = i == 0 || !g ? w[0] : *w; if (i == 0 || g) w++;
        v[i].x = SX(*w); v[i].y = SY(*w); w++; v[i].a[2] = chc & 255; v[i].a[3] = chc >> 8 & 255; v[i].a[4] = chc >> 16 & 255;
        if (tx) { v[i].a[0] = *w & 255; v[i].a[1] = *w >> 8 & 255; if (i == 0) clut = *w >> 16; if (i == 1) settp(*w >> 16); w++; } else v[i].a[0] = v[i].a[1] = 0;
        if (!g) w -= 0;
    }
    if (hd && tx && tpx < 512) pullpage();
    { Draw d; int pg = tpx / 64 + tpy / 16, usual = (twmu & twmv) == 255 && !chkmask, k = GENERAL;
      if (tx) { tex = tpm == 0 ? 1 : tpm == 1 ? 2 : 3; if (raw) { sh = 0; col = 0x808080; } if (usual && tex == 1 && !(drawn >> pg & 1) && !(sh && semi)) k = sh ? LIT : semi ? MIXED : TEXTURED; }
      else { if (!g) col = rgb15(col); if (usual) { if (!semi) k = g ? SMOOTH : PLAIN; else k = g ? OVER : TINT; } }
      d.rgb = col; d.clut = clut & 0x7FFF;
      if (k >= TEXTURED && k < OVER) { d.t = stale[pg] || !page[pg] ? unpack(pg) : page[pg]; if (k != LIT && !hd) d.pal = pal4(d.clut, col, semi, 0); }
      else if (k == GENERAL) { if (tex == 1 || tex == 2) loadpal(tex, d.clut, sh ? 0 : col, !sh && !raw); d.f = spans[GEN + tex * 4 + sh * 2 + semi]; }
      if (hd) { hdirty |= 1 << (cy0 >= gpu_hh);
        for (i = 0; i <= q; i++) { const Vtx *a = v + i, *b = v + i + 1, *c = v + i + 2; int x0 = a->x, x1 = x0, y0 = a->y, y1 = y0; if (b->x < x0) x0 = b->x; if (b->x > x1) x1 = b->x; if (c->x < x0) x0 = c->x; if (c->x > x1) x1 = c->x; if (b->y < y0) y0 = b->y; if (b->y > y1) y1 = b->y; if (c->y < y0) y0 = c->y; if (c->y > y1) y1 = c->y; ok[i] = x1 - x0 <= 1023 && y1 - y0 <= 511; }
        /* some flat graphics have their corners listed from the bottom up, or from the right: turn them round */
        if (q && (k == TEXTURED || k == MIXED)) { Vtx t; if (v[0].y > v[2].y && v[0].a[1] > v[2].a[1] && v[1].y == v[0].y && v[3].y == v[2].y) { t = v[0]; v[0] = v[2]; v[2] = t; t = v[1]; v[1] = v[3]; v[3] = t; } if (v[0].x > v[1].x && v[0].a[0] > v[1].a[0] && v[2].x == v[0].x && v[3].x == v[1].x) { t = v[0]; v[0] = v[1]; v[1] = t; t = v[2]; v[2] = v[3]; v[3] = t; } }
        if ((k == TEXTURED || k == MIXED) && q && v[0].x == v[2].x && v[1].x == v[3].x && v[0].y == v[1].y && v[2].y == v[3].y && v[1].x > v[0].x && v[2].y > v[0].y && v[0].a[0] == v[2].a[0] && v[0].a[1] == v[1].a[1] && v[1].a[0] == v[3].a[0] && v[2].a[1] == v[3].a[1] && v[1].a[0] > v[0].a[0] && v[2].a[1] > v[0].a[1] && ok[0]
            && HX(v[1].x) - HX(v[0].x) >= v[1].a[0] - v[0].a[0] && HY(v[2].y) - HY(v[0].y) >= v[2].a[1] - v[0].a[1] && v[1].x - v[0].x <= 512 && v[2].y - v[0].y < 400
            /* flat graphics, not scenery that happens to stand upright: lettering, a pixel to a texel, or a bar of one colour */
            && ((tpx == 576 && tpy == 256) || (v[1].x - v[0].x == v[1].a[0] - v[0].a[0] && v[2].y - v[0].y == v[2].a[1] - v[0].a[1]) || (v[1].a[0] - v[0].a[0] == 1 && v[2].a[1] - v[0].a[1] == 1))) {
            /* the lettering's own page. Colour 0 is the ink: if that is clear, the letter is a hole in a ground of its own, which has to fill its place */
            int f = tpx == 576 && tpy == 256, gr = f && !(d.pal = pal4(d.clut, col, semi, 0))->c[0], gw = v[1].x - v[0].x, gh = v[2].y - v[0].y, uw = v[1].a[0] - v[0].a[0], vh = v[2].a[1] - v[0].a[1], X = HX(v[0].x), W = HX(v[1].x) - X, Y = HY(v[0].y), H = HY(v[2].y) - Y;
            if (!f) d.pal = pal4(d.clut, col, semi, 0);
            if (f && !gr) {
                int iy = (gh * gpu_hh / 128 + vh) / (2 * vh), large = gw * 2 >= uw * 3; if (!iy) iy = 1;
                if (!large && across() && gw == uw) {      /* small print: wait for the rest of the line. It comes last letter first */
                    if (nline && (nline == 96 || lsemi != semi || labr != abr || lclut != d.clut || lcol != col || line_[0].y != v[0].y || line_[0].h != gh || v[1].x > line_[nline - 1].x + 1 || v[1].x < line_[nline - 1].x - 12)) setline();
                    if (!nline) { lpal = *d.pal; lpg = pg; lsemi = semi; labr = abr; lclut = d.clut; lcol = col; } line_[nline].x = v[0].x; line_[nline].y = v[0].y; line_[nline].w = gw; line_[nline].h = gh; line_[nline].u = v[0].a[0]; line_[nline].v = v[0].a[1]; line_[nline].uw = uw; line_[nline++].vh = vh; return;
                }
                setline(); { int w1 = (gw * gpu_hw + 256) >> 9; letter(X + (W - w1) / 2, Y + (H - vh * iy) / 2, w1, v[0].a[0], v[0].a[1], uw, vh, iy, pg, d.pal->c, semi, !large); } return; }
            if (tpy == 0 && tpx >= 512 && tpx <= 640 && semi && vh <= 9 && gw == uw && gh == vh) {      /* the menus' captions, a few words each in one piece: as small print */
                int iy = (gpu_hh + 128) >> 8, ix = across(); setline(); letter(X, Y + (H - vh * iy) / 2, ix ? uw * ix : W, v[0].a[0], v[0].a[1], uw, vh, iy, pg, d.pal->c, semi, !ix); return; }
            if (gr && !semi && gw > uw) { setline(); hole(X, Y, W, H, v[0].a[0], v[0].a[1], uw, vh, pg, d.pal->c); return; }
            setline(); if (!semi && !f && drawn_with_pen(v[0].x, v[0].y, v[0].a[0], v[0].a[1], uw, vh, d.t, d.pal)) return;
            if (!semi && !f && uw >= 32 && gw == uw && gh == vh && panel(v[0].x, v[0].y, v[0].a[0], v[0].a[1], uw, vh, pg, d.pal)) return;
            enlarged(X, Y, X + W, Y + H, v[0].a[0], v[0].a[1], uw, vh, gr, pg, d.pal, semi); return; }
        setline(); if (k == TEXTURED || k == MIXED) d.pal = pal4(d.clut, col, semi, 1); else if (k == PLAIN) d.rgb = native(col); else if (k == TINT) d.rgb = five(col);
        for (i = 0; i < n; i++) { v[i].x = v[i].x * gpu_hw >> 5; v[i].y = v[i].y * gpu_hh >> 4; }
        if (ok[0]) htris[k](&v[0], &v[1], &v[2], &d); if (q && ok[1]) htris[k](&v[1], &v[3], &v[2], &d); return; }
      if (nd) {   /* upright rectangles are lettering and dials: worth the finer path */
        if ((k == TEXTURED || k == MIXED) && q && v[0].x == v[2].x && v[1].x == v[3].x && v[0].y == v[1].y && v[2].y == v[3].y && v[1].x > v[0].x && v[2].y > v[0].y && v[0].a[0] == v[2].a[0] && v[0].a[1] == v[1].a[1] && v[1].a[0] == v[3].a[0] && v[2].a[1] == v[3].a[1] && v[1].x - v[0].x <= 512) {
            squeezed(v[0].x, v[0].y, v[1].x - v[0].x, v[2].y - v[0].y, v[0].a[0], v[0].a[1], v[1].a[0] - v[0].a[0], v[2].a[1] - v[0].a[1], d.t, d.pal, semi); return; }
        for (i = 0; i < n; i++) v[i].x = NX(v[i].x); }
      tris[k](&v[0], &v[1], &v[2], &d); if (q) tris[k](&v[1], &v[3], &v[2], &d); }
}
static void rect(const uint32_t *w)
{
    uint32_t c = w[0] >> 24, col = w[0] & 0xFFFFFF; int tx = c >> 2 & 1, semi = c >> 1 & 1, raw = c & 1, sz = c >> 3 & 3, x = SX(w[1]), y = SY(w[1]), wd, h, tex = 0, u = 0, v = 0, j; Span s; const uint32_t *p = w + 2;
    if (nd && tx && tpm == 0 && (twmu & twmv) == 255 && !chkmask && !(drawn >> (tpx / 64 + tpy / 16) & 1)) {
        int pg = tpx / 64 + tpy / 16; if (sz == 0) { wd = p[1] & 1023; h = p[1] >> 16 & 511; } else wd = h = sz == 1 ? 1 : sz == 2 ? 8 : 16; if (!wd || !h) return;
        squeezed(x, y, wd, h, *p & 255, *p >> 8 & 255, wd, h, stale[pg] || !page[pg] ? unpack(pg) : page[pg], pal4(*p >> 16 & 0x7FFF, raw ? 0x808080 : col, semi, 0), semi); return; }
    if (tx) { u = *p & 255; v = *p >> 8 & 255; tex = tpm == 0 ? 1 : tpm == 1 ? 2 : 3; if (raw) col = 0x808080; if (tex < 3) loadpal(tex, *p >> 16 & 0x7FFF, col, !raw); p++; } else col = rgb15(col);
    if (sz == 0) { wd = *p & 1023; h = *p >> 16 & 511; } else wd = h = sz == 1 ? 1 : sz == 2 ? 8 : 16;
    if (hd) {
        int x0 = HX(x), x1 = HX(x + wd), y0 = HY(y), y1 = HY(y + h), l = x0 < cx0 ? cx0 : x0, e = x1 > cx1 + 1 ? cx1 + 1 : x1; hdirty |= 1 << (cy0 >= gpu_hh); if (tx && tpx < 512) pullpage(); if (y1 > cy1 + 1) y1 = cy1 + 1; if (e <= l) return;
        for (j = 0; j < 5; j++) s.a[j] = s.dx[j] = 0;
        int sx = 4096 * 512 / gpu_hw, sy = 2048 * 256 / gpu_hh; s.dx[0] = sx; s.rgb = col; for (j = y0 < cy0 ? cy0 : y0; j < y1; j++) { s.a[0] = (u << 12) + (l - x0) * sx + (sx >> 1); s.a[1] = (v << 12) + ((j - y0) * 2 + 1) * sy; s.d = hi + (j << 10) + l; s.n = e - l; gpu_npix += e - l; spanh(&s, spans[GEN + tex * 4 + semi]); }
        return; }
    int32_t du = 4096, u0 = u << 12; if (nd && wd) { int a = NX(x), b = NX(x + wd); if (b == a) b++; du = wd * 4096 / (b - a); u0 += (du - 4096) >> 1; x = a; wd = b - a; }
    if (x < cx0) { u0 += du * (cx0 - x); wd -= cx0 - x; x = cx0; } if (y < cy0) { v += cy0 - y; h -= cy0 - y; y = cy0; } if (x + wd > cx1 + 1) wd = cx1 + 1 - x; if (y + h > cy1 + 1) h = cy1 + 1 - y; if (wd <= 0 || h <= 0) return;
    for (j = 0; j < 5; j++) s.a[j] = s.dx[j] = 0;
    s.dx[0] = du; s.rgb = col; for (j = 0; j < h; j++) { s.a[0] = u0; s.a[1] = (v + j) << 12; s.d = &vram[y + j][x]; s.n = wd; gpu_npix += wd; spans[GEN + tex * 4 + semi](&s); }
}
static void line(uint32_t c0, uint32_t p0, uint32_t c1, uint32_t p1, int semi)
{
    int x = SX(p0), y = SY(p0), x1 = SX(p1), y1 = SY(p1), dx = x1 - x, dy = y1 - y, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy), i; if (n > 1023) return;
    if (nd) { x = NX(x); x1 = NX(x1); dx = x1 - x; }
    if (hd && !semi && c0 << 8 == c1 << 8 && (!dx || !dy)) {      /* an edge of a box, or a rule */
        if (dx < 0) { i = x; x = x1; x1 = i; } if (dy < 0) { i = y; y = y1; y1 = i; } hdirty |= 1 << (cy0 >= gpu_hh); penfill(HX(x), HY(y), HX(x1) + pen_w(), HY(y1) + pen_h(), rgb15(c0) | setmask); return; }
    if (hd) { x = HX(x); x1 = HX(x1); dx = x1 - x; y = HY(y); y1 = HY(y1); dy = y1 - y; n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy); hdirty |= 1 << (cy0 >= gpu_hh); }
    int32_t fx = x * 65536 + 32768, fy = y * 65536 + 32768, sx = n ? dx * 65536 / n : 0, sy = n ? dy * 65536 / n : 0;
    for (i = 0; i <= n; i++, fx += sx, fy += sy) { int px = fx >> 16, py = fy >> 16; uint32_t c = rgb15(i * 2 > n ? c1 : c0); if (px >= cx0 && px <= cx1 && py >= cy0 && py <= cy1) { if (hd) { uint16_t *d = hi + (py << 10) + px; *d = native(semi ? blend(ps1(*d), c) : c); } else { uint16_t *d = &vram[py][px]; *d = (semi ? blend(*d, c) : c) | setmask; } } }
}
/* --- 320 across instead of 512: everything that lands in the picture area (x below 512) is
 * squeezed to five eighths as it is drawn. Textures and palettes, further right, are untouched. */
int gpu_narrow; static int nar, rx0, rx1 = 1023, ry0, ry1 = 511;                        /* wanted; in force for this display mode; the game's own clip edges */
static void area(void);
static void clip(void) { nar = gpu_narrow && dispw == 512; nd = nar && rx1 < 512; cx0 = nd ? NX(rx0) : rx0; cx1 = nd ? NX(rx1 + 1) - 1 : rx1; cy0 = ry0; cy1 = ry1; area();
    if (gpu_high && (dispw == 512) != hon) { if (!hi) hi = (uint16_t *)host_alloc(gpu_hh * 4096); if (hon) pull(0, 0, 512, 512); else push(0, 0, 512, 512); hon = !hon; hdirty = 0; }
    hd = hon && rx1 < 512; if (hd) { cx0 = HX(rx0); cx1 = HX(rx1 + 1) - 1; cy0 = HY(ry0); cy1 = HY(ry1 + 1) - 1; drawn = 0; hself = 0; } }
static void exec(void)
{
    const uint32_t *w = fifo; uint32_t c = w[0] >> 24; int x, y, i, j, wd, h; if (nline && c >> 5 != 1) setline();
    switch (c >> 5) {
    case 1: poly(w); break;
    case 2: if (c & 16) line(w[0], w[1], w[2], w[3], c >> 1 & 1); else line(w[0], w[1], w[0], w[2], c >> 1 & 1); break;
    case 3: rect(w); break;
    case 4: { int sx = w[1] & 1023, sy = w[1] >> 16 & 511; x = w[2] & 1023; y = w[2] >> 16 & 511; wd = ((w[3] - 1) & 1023) + 1; h = ((w[3] >> 16) - 1 & 511) + 1; if (hon && sx < 512) { if (sx == x && sy == y) break; pull(sx, sy, sx + wd > 512 ? 512 - sx : wd, h); } if (nar && sx + wd <= 512 && x + wd <= 512) { wd = NX(sx + wd) - NX(sx); sx = NX(sx); x = NX(x); }
        { int a = nar && sx + wd <= 512 && x >= 512, b = nar && x + wd <= 512 && sx >= 512; for (j = 0; j < h; j++) for (i = 0; i < wd; i++) { int q = sx + i, r = x + i; if (a) q = NX(q); if (b) r = NX(r); vram[(y + j) & 511][r & 1023] = vram[(sy + j) & 511][q & 1023] | setmask; } } palwrite(x, y, wd, h); touch(x, y, wd, h); if (hon && x < 512) push(x, y, x + wd > 512 ? 512 - x : wd, h); break; }
    case 5: case 6: ix = w[1] & 1023; iy = w[1] >> 16 & 511; iw = ((w[2] - 1) & 1023) + 1; ih = ((w[2] >> 16) - 1 & 511) + 1; ip = 0; if (c >> 5 == 5) upload = iw * ih; else download = iw * ih; if (c >> 5 == 5) { palwrite(ix, iy, iw, ih); touch(ix, iy, iw, ih); } break;
    case 7: { uint32_t v = w[0]; switch (c) {
        case 0xE1: settp(v); break;
        case 0xE2: twmu = ~((v & 31) << 3) & 255; twmv = ~((v >> 5 & 31) << 3) & 255; twou = (v >> 10 & 31 & v) << 3; twov = (v >> 15 & 31 & v >> 5) << 3; break;
        case 0xE3: rx0 = v & 1023; ry0 = v >> 10 & 511; clip(); break; case 0xE4: rx1 = v & 1023; ry1 = v >> 10 & 511; clip(); break;
        case 0xE5: ox = (int32_t)(v << 21) >> 21; oy = (int32_t)(v << 10) >> 21; break; case 0xE6: setmask = v & 1 ? 0x8000 : 0; palbase = (setmask != 0) << 14 | (palgen & 0x3FFF); chkmask = v >> 1 & 1; } break; }
    case 0: if (c == 2) { uint32_t f = rgb15(w[0]); f |= f << 16; x = w[1] & 0x3F0; y = w[1] >> 16 & 511; wd = ((w[2] & 1023) + 15) & ~15; h = w[2] >> 16 & 511; if (x + wd > 1024) wd = 1024 - x; if (wd > 0 && h > 0) { touch(x, y, wd, h); palwrite(x, y, wd, h); }
        if (hon && x < 512) { int e = HX(x + wd > 512 ? 512 : x + wd), y1 = HY(y + h); if (y1 > 2 * gpu_hh) y1 = 2 * gpu_hh; x = HX(x); hdirty |= (y < 256) | (y + h > 256) << 1; for (j = HY(y); j < y1 && e > x; j++) fill(hi + (j << 10) + x, e - x, native(f & 0x7FFF)); if (wd <= 512) break; }
        if (nar && x + wd <= 512) { wd = NX(x + wd) - NX(x); x = NX(x); for (j = 0; j < h && wd > 0; j++) fill(&vram[(y + j) & 511][x], wd, f); break; }
        for (j = 0; j < h; j++) { u32a *d = (u32a *)&vram[(y + j) & 511][x]; for (i = wd >> 3; i; i--) { *d++ = f; *d++ = f; *d++ = f; *d++ = f; } } } }
}
static int len(uint32_t c)
{
    switch (c >> 5) {
    case 1: { int n = 3 + (c >> 3 & 1); return n * (1 + (c >> 2 & 1) + (c >> 4 & 1)) + (c >> 4 & 1 ? 0 : 1); }
    case 2: return c & 16 ? 4 : 3; case 3: return 2 + (c >> 2 & 1) + ((c & 0x18) == 0); case 4: return 4; case 5: case 6: return 3; case 0: return c == 2 ? 3 : 1; } return 1;
}
/* a chain of lines, as long as it likes, up to a word like 0x55555555 in place of the next point (or the next colour, if they are shaded) */
static int chain; static uint32_t chc, chp, chn;  /* what comes next: 0 = not in one, 1 = first point, 2 = colour, 3 = point */
static void more(uint32_t v)
{
    int shaded = chc >> 28 & 1; if (chain == 1) { chp = v; chain = shaded ? 2 : 3; return; }
    if (chain == (shaded ? 2 : 3) && (v & 0xF000F000u) == 0x50005000u) { chain = 0; return; }
    if (chain == 2) { chn = v; chain = 3; return; }
    if (!shaded) chn = chc; line(chc, chp, chn, v, chc >> 25 & 1); chp = v; if (shaded) { chc = (chc & 0xFF000000u) | (chn & 0xFFFFFF); chain = 2; }
}
void gpu_gp0(const uint32_t *w, uint32_t n)
{
    if (UNLIKELY(gpu_nodraw)) return;
    if (UNLIKELY(nline && n && *w >> 29 != 1)) setline();
    while (n) {
        if (upload) { uint32_t v = *w++; int k; n--; for (k = 0; k < 2 && upload; k++, v >>= 16) { { int q = ix + ip % iw; if (nar && ix + iw <= 512) q = NX(q); vram[(iy + ip / iw) & 511][q & 1023] = v | setmask; } ip++; upload--; } if (!upload && hon && ix < 512) push(ix, iy, ix + iw > 512 ? 512 - ix : iw, iy + ih > 512 ? 512 - iy : ih); continue; }
        if (UNLIKELY(chain)) { more(*w++); n--; continue; }
        if (!fn) { need = len(*w >> 24); if ((*w >> 29) == 1 && n >= need) { poly(w); w += need; n -= need; continue; } if (UNLIKELY((*w >> 27 & 0x1D) == 9)) { chain = 1; chc = *w++; n--; continue; } }
        fifo[fn++] = *w++; n--; if (fn == need) { fn = 0; exec(); }
    }
}
void gpu_gp1(uint32_t v)
{
    if (nline) setline();
    static const uint16_t hr[] = { 256, 320, 512, 640 };
    switch (v >> 24 & 63) { case 0: fn = chain = 0; upload = download = 0; dispoff = 1; rx0 = ry0 = ox = oy = 0; clip(); break; case 1: fn = chain = 0; break; case 3: dispoff = v & 1; break;
    case 5: gpu_flips += dispy != (v >> 10 & 511); dispx = v & 1023; dispy = v >> 10 & 511; break; case 7: { int h = (v >> 10 & 1023) - (v & 1023); if (h > 0) disph = h > 256 ? 256 : h; break; } case 8: disptall = (v & 0x24) == 0x24; gpu_disp24 = v >> 4 & 1; dispw = v & 64 ? 368 : hr[v & 3]; clip(); }
}
uint32_t gpu_read(void) { uint32_t r = 0; int k; if (nline) setline(); for (k = 0; k < 32 && download; k += 16) { int q = ix + ip % iw; if (nar && ix + iw <= 512) q = NX(q); r |= (uint32_t)(hon && q < 512 ? ps1(hi[((((iy + ip / iw) & 511) * 2 + 1) * gpu_hh >> 9 << 10) + ((q * 2 + 1) * gpu_hw >> 10)]) : vram[(iy + ip / iw) & 511][q & 1023]) << k; ip++; download--; } return r; }
uint32_t gpu_stat(void) { static uint32_t odd; odd ^= 0x80000000u; return 0x1C000000u | odd | (dispoff ? 1u << 23 : 0); }
int gpu_native(void) { return hon; } uint32_t gpu_ps1(uint32_t c) { return ps1(c); }             /* does gpu_pic() give pixels as the screen wants them? */
void gpu_bytes(int swapped)                     /* the screen's order of bytes */
{ int i; if (swapped == hswap) return; hswap = swapped; newpals(); { int k; for (k = 0; k < 512; k++) pieces[k].p = 0; pooln = 0; } if (hi) for (i = 0; i < gpu_hh * 2048; i++) hi[i] = turn(hi[i]); }
uint16_t *gpu_pic(int y) { return hon ? hi + ((y >= 2 * gpu_hh ? y - 2 * gpu_hh : y) << 10) : vram[y & 511]; }      /* a line of what gpu_display() speaks of */
void gpu_display(int *x, int *y, int *w, int *h) { if (nline) setline(); if (hon) { *x = HX(dispx); *y = HY(dispy); *w = gpu_hw; *h = HY(disph); return; } *x = nar ? NX(dispx) : dispx; *y = dispy; *w = nar ? 320 : dispw; *h = disptall ? disph * 2 : disph; }      /* tall: interlaced, twice the lines */
void gpu_present(uint16_t *dst, int pitch)
{   /* two pixels at a time: BGR555 to RGB565 */
    int x, y; for (y = 0; y < disph; y++) { const u32a *s = (const u32a *)&vram[(dispy + y) & 511][dispx]; u32a *d = (u32a *)(dst + y * pitch); for (x = dispw >> 1; x; x--) { uint32_t p = *s++; *d++ = (p & 0x001F001Fu) << 11 | (p & 0x03E003E0u) << 1 | (p & 0x7C007C00u) >> 10; } }
}
