/* CD sound: music streamed from the disc image through a read-ahead
 * buffer, and the movies' compressed audio. Three tasks meet here: the game asks,
 * a reader fills the buffer, the player empties it. The player outranks the reader,
 * which outranks the game, so each hand-over needs only one word written last. */
#include "lean.h"
#include "hw.h"
#include "host.h"
#include "disc.h"
#define RING 0x80000u                          /* 512 KB: three seconds of raw CD sound */
#define PIECE 0x10000u
static uint8_t *ring; static volatile uint32_t wr, rd, m_cmd, m_ready, m_lba; static volatile int m_play, m_eof = 1; static volatile int32_t m_gap; uint32_t music_under;
volatile uint16_t cd_mix[4] = { 0x80, 0, 0, 0x80 }; volatile int cd_quiet;
void host_music(void);                         /* wake the reader */

/* --- game */
static int16_t *xr;
#define XR 0x4000u
void music_init(void) { ring = host_alloc(RING); xr = host_alloc(XR * 4); }
void music_play(uint32_t lba) { m_lba = lba; m_play = 1; m_cmd = m_cmd + 1; host_music(); }
void music_stop(void) { if (m_play) { m_play = 0; m_cmd = m_cmd + 1; host_music(); } }

/* --- reader */
static void *mf; static char mname[108]; static uint32_t fpos, fend, seen;
static int start(uint32_t lba)
{
    int t, i; Track *k; int32_t o; for (t = 2; t <= ntrk && !(lba < trk[t].end && trk[t].audio); t++) ; if (t > ntrk) return 0; k = &trk[t];
    for (i = 0; k->file[i] && k->file[i] == mname[i]; i++) ; if (!mf || k->file[i] != mname[i]) { hf_close(mf); mf = hf_open(k->file); for (i = 0; (mname[i] = k->file[i]); i++) ; } if (!mf) return 0;
    o = (int32_t)(lba - k->lba); m_gap = 0;
    if (o < 0) { uint32_t back = -o * 2352; if (back > k->off) { m_gap = -o * 588; o = 0; } }      /* a pregap that isn't in the file is silence */
    fpos = k->off + o * 2352; fend = k->off + (k->end - k->lba) * 2352;
    return 1;
}
int music_step(void)
{
    uint32_t c = m_cmd, at; long n;
    if (c != seen) { int ok = 0; seen = c; if (m_play) ok = start(m_lba); wr = rd = 0; m_eof = !ok; if (!ok) { m_ready = c; return 1; } }
    if (m_eof || RING - (wr - rd) < PIECE) return 0;
    at = wr & (RING - 1); n = fend - fpos; if (n > (long)PIECE) n = PIECE; n = n > 0 ? hf_read(mf, fpos, ring + at, n) : 0; if (n < 0) n = 0;
    fpos += n; wr = wr + n; if (n < (long)PIECE) m_eof = 1; if (m_cmd == c) m_ready = c; return 1;
}
void music_close(void) { hf_close(mf); mf = 0; }

/* --- player */
static int music(int16_t *o, int n)
{
    if (!m_play || m_ready != m_cmd) return 0;
    while (n) {
        if (m_gap) { int k = m_gap < n ? m_gap : n; m_gap = m_gap - k; n -= k; while (k--) { *(u32a *)o = 0; o += 2; } continue; }
        {
            uint32_t k = (wr - rd) >> 2, at = rd & (RING - 1); u32a *s = (u32a *)(ring + at); if (k > (uint32_t)n) k = n; if (k > (RING - at) >> 2) k = (RING - at) >> 2; if (!k) break; n -= k; rd = rd + k * 4;
            for (; k; k--) { uint32_t w = *s++;
#ifdef __mc68000__
                w = (w >> 8 & 0xFF00FF) | (w & 0xFF00FF) << 8;
#endif
                *(u32a *)o = w; o += 2; } }
    }
    if (n && !m_eof) music_under++; while (n--) { *(u32a *)o = 0; o += 2; } return 1;
}
/* movie audio: decoded by the game's task as sectors arrive, taken here */
static volatile uint32_t xw, xd; static volatile int xon; static int32_t h[4]; static uint32_t xph; static int32_t xl, xrr; static int xgo, xwait; uint32_t xa_under;
void xa_stop(void) { xon = xgo = xwait = 0; h[0] = h[1] = h[2] = h[3] = 0; xd = xw; }
static void xput(int32_t l, int32_t r, uint32_t step)
{   /* to 44.1 kHz by straight-line steps, carrying on across sectors */
    while (xph < 0x10000) { int32_t f = xph >> 2; if (xw - xd < XR) { int16_t *p = xr + (xw & (XR - 1)) * 2; p[0] = xl + (((l - xl) >> 1) * f >> 13); p[1] = xrr + (((r - xrr) >> 1) * f >> 13); xw = xw + 1; } xph += step; }
    xph -= 0x10000; xl = l; xrr = r;
}
static void xa28(const uint8_t *g, int b, int hi, int32_t *hh, int16_t *o)
{
    static const int8_t k0[4] = { 0, 60, 115, 98 }, k1[4] = { 0, 0, -52, -55 }; int e = g[4 + b * 2 + hi], sh = e & 15, i; int32_t f = k0[e >> 4 & 3], q = k1[e >> 4 & 3], x = hh[0], y = hh[1]; if (sh > 12) sh = 12;
    for (g += 16 + b, i = 28; i; i--, g += 4) { int32_t t = ((int16_t)((hi ? *g >> 4 : *g & 15) << 12) >> sh) + ((x * f + y * q + 32) >> 6); if (t != (int16_t)t) t = t < 0 ? -32768 : 32767; y = x; x = t; *o = t; o += 2; } hh[0] = x; hh[1] = y;
}
void xa_sector(const uint8_t *raw)
{
    int c = raw[19], st = c & 1, g, b, i; uint32_t step = c & 4 ? 18900 * 65536u / 44100 : 37800 * 65536u / 44100; int16_t t[56]; if (c & 0x30 || c & 8) return; if (!xgo) { xgo = 1; xph = 0; xl = xrr = 0; }
    for (raw += 24, g = 0; g < 18; g++, raw += 128) for (b = 0; b < 4; b++) {
        if (st) { xa28(raw, b, 0, h, t); xa28(raw, b, 1, h + 2, t + 1); for (i = 0; i < 56; i += 2) xput(t[i], t[i + 1], step); }
        else { int k; for (k = 0; k < 2; k++) { xa28(raw, b, k, h, t); for (i = 0; i < 56; i += 2) xput(t[i], t[i], step); } } }
}
/* A sector holds 107 ms and the next comes just as it runs out, so playing starts 60 ms late to have something in
 * hand. If it still runs dry, the same wait again gives one short gap where there would have been a crackle. */
static int movie(int16_t *o, int n)
{
    uint32_t k = xw - xd; if (!xon) { if (!k) return 0; if (++xwait < 4) { while (n--) { *(u32a *)o = 0; o += 2; } return 1; } xon = 1; }
    if (k < (uint32_t)n) { xon = xwait = 0; xa_under++; } else k = n; n -= k;
    for (; k; k--) { *(u32a *)o = ((u32a *)xr)[xd & (XR - 1)]; o += 2; xd = xd + 1; } while (n--) { *(u32a *)o = 0; o += 2; } return 1;
}
int cd_audio(int16_t *o, int n)
{
    int32_t a = cd_mix[0], b = cd_mix[1], c = cd_mix[2], d = cd_mix[3]; if (!music(o, n) && !movie(o, n)) return 0; if (cd_quiet) return 0;
    if (a != 0x80 || d != 0x80 || b || c) for (; n; n--, o += 2) { int32_t l = o[0], r = o[1], x = ((l * a) >> 7) + ((r * c) >> 7), y = ((l * b) >> 7) + ((r * d) >> 7); o[0] = x == (int16_t)x ? x : x < 0 ? -32768 : 32767; o[1] = y == (int16_t)y ? y : y < 0 ? -32768 : 32767; }
    return 1;
}
