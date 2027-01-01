/* Disc images: reads the CUE sheet, then finds tracks, sectors and files in the BIN(s). */
#include "lean.h"
#include "hw.h"
#include "host.h"
#include "disc.h"
Track trk[100]; int ntrk; char disc_err[160]; static void *bin; static char base[108];
static uint32_t rnd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int bad(const char *m) { int i; for (i = 0; m[i] && i < 159; i++) disc_err[i] = m[i]; disc_err[i] = 0; ntrk = 0; return 0; }
static const char *word(const char *p, const char *w) { while (*p == ' ' || *p == '\t') p++; while (*w && low(*p) == *w) p++, w++; return *w || (*p > ' ') ? 0 : p; }
static uint32_t num(const char **pp) { const char *p = *pp; uint32_t v = 0; while (*p == ' ' || *p == ':' || *p == '\t') p++; while (*p >= '0' && *p <= '9') v = v * 10 + *p++ - '0'; *pp = p; return v; }
int disc_cue(const char *name)
{
    static char b[16385]; void *f = hf_open(name); long n; const char *p, *q; uint32_t flba = 0, flen = 0, gap = 0; char cur[108]; int i, t = 0, wave = 0, dir = 0; uint32_t whead = 0;
    if (!f) return bad("The CUE file would not open"); n = hf_read(f, 0, b, 16384); hf_close(f); if (n < 0) n = 0; b[n] = 0; ntrk = 0; cur[0] = 0;
    for (i = 0; name[i] && i < 100; i++) { base[i] = name[i]; if (name[i] == '/' || name[i] == ':') dir = i + 1; }
    for (p = b; *p; ) {
        if ((q = word(p, "file"))) {
            const char *s, *e; void *h; uint32_t sz; if (cur[0]) flba += flen; while (*q == ' ' || *q == '\t') q++;
            if (*q == '"') { s = ++q; while (*q && *q != '"' && *q != '\n') q++; e = q; if (*q == '"') q++; } else { s = q; while (*q > ' ') q++; e = q; }
            { const char *k; for (k = s; k < e; k++) if (*k == '/' || *k == '\\' || *k == ':') s = k + 1; }
            if (dir + (e - s) > 106) return bad("A file name in the CUE is too long");
            for (i = 0; i < dir; i++) cur[i] = base[i]; while (s < e) cur[i++] = *s++; cur[i] = 0;
            wave = word(q, "wave") != 0; h = hf_open(cur); if (!h) return bad("A BIN file named in the CUE is missing"); sz = hf_size(h); whead = 0;
            if (wave) { static uint8_t w[4096]; long m = hf_read(h, 0, w, 4096); for (whead = 12; (long)whead + 8 < m && rnd32(w + whead) != 0x61746164; ) whead += 8 + rnd32(w + whead + 4); whead += 8; sz = sz > whead ? sz - whead : 0; }
            hf_close(h); flen = sz / 2352;
        } else if ((q = word(p, "track"))) {
            Track *k; t = num(&q); if (t != ntrk + 1 || t > 99 || !cur[0]) return bad("The CUE file's tracks are out of order"); ntrk = t; k = &trk[t]; for (i = 0; i < 108; i++) k->file[i] = cur[i]; k->pre = k->lba = 0xFFFFFFFF; k->wave = wave;
            k->audio = word(q, "audio") != 0; if (!k->audio && !word(q, "mode2/2352")) return bad("The image must be a raw BIN (MODE2/2352)");
        } else if ((q = word(p, "pregap")) && t) { uint32_t m = num(&q), s = num(&q), r = num(&q); gap += (m * 60 + s) * 75 + r;
        } else if ((q = word(p, "index")) && t) {
            uint32_t ix = num(&q), m = num(&q), s = num(&q), r = num(&q), at = (m * 60 + s) * 75 + r; Track *k = &trk[t];
            if (ix == 0) k->pre = flba + at + gap; else if (ix == 1) { k->lba = flba + at + gap; k->off = whead + at * 2352; if (k->pre > k->lba) k->pre = k->lba; if (t > 1 && trk[t - 1].end > k->pre) trk[t - 1].end = k->pre; k->end = flba + flen + gap; }
        }
        while (*p && *p != '\n') p++; while (*p && (uint8_t)*p <= ' ') p++;
    }
    if (!ntrk) return bad("The CUE file has no tracks"); for (i = 1; i <= ntrk; i++) if (trk[i].lba == 0xFFFFFFFF) return bad("A track in the CUE has no INDEX 01");
    if (trk[1].audio || !(bin = hf_open(trk[1].file))) return bad("The first track must be the game's data"); return 1;
}
void disc_close(void) { hf_close(bin); bin = 0; }
int disc_raw(uint32_t l, uint8_t *raw)
{   /* reads ahead 27 sectors at a time */
    static uint8_t *c; static uint32_t lo = 1, hi; const uint8_t *s; int i; if (!bin || l >= trk[1].end) return 0; if (!c) c = host_alloc(27 * 2352);
    if (l < lo || l >= hi) { long n = hf_read(bin, trk[1].off + l * 2352, c, 27 * 2352); lo = l; hi = l + (n > 0 ? n / 2352 : 0); if (hi == lo) return 0; }
    s = c + (l - lo) * 2352; for (i = 0; i < 2352 / 4; i++) ((u32a *)raw)[i] = ((const u32a *)s)[i]; return 1;
}
int disc_find(const char *name, uint32_t *lba, uint32_t *size)
{
    static uint8_t s[2352] __attribute__((aligned(4))); uint32_t d, n, i, k; if (!disc_raw(16, s)) return 0; d = rnd32(s + 24 + 156 + 2); n = rnd32(s + 24 + 156 + 10);
    for (k = 0; k < n >> 11 && k < 16; k++) { if (!disc_raw(d + k, s)) return 0; for (i = 24; i < 24 + 2048 && s[i]; i += s[i]) { int j; for (j = 0; name[j] && low(name[j]) == low(s[i + 33 + j]); j++) ; if (!name[j] && (s[i + 33 + j] == ';' || j == s[i + 32])) { *lba = rnd32(s + i + 2); *size = rnd32(s + i + 10); return 1; } } }
    return 0;
}
