/* Memory cards, at the level of the BIOS's file calls. Each is a plain 128 KB image (the .mcd or .mcr that emulators
 * use) held in memory and written back when the game has finished changing it. Slot 1 is made if it isn't there;
 * slot 2 only counts as fitted if its file exists. */
#include "hw.h"
#include "host.h"
#include "disc.h"
#include "card.h"
#define SIZE 131072
static const char *const fname[2] = { "W3-card1.mcd", "W3-card2.mcd" };
static uint8_t *img[2]; static uint8_t tried[2], fresh[2], dirty[2]; uint32_t card_saves; int card_none;     /* 1 = leave the slots empty */
static struct { int used, slot, first, pos, wrote, nowait; } fd[8]; static struct { int slot, at; char pat[24]; } find;
#define DIR(s, i) (img[s] + (i) * 128)          /* i = 1..15 */
static void seal(uint8_t *f) { int i, x = 0; for (i = 0; i < 127; i++) x ^= f[i]; f[127] = x; }
static uint32_t rd(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void clear(uint8_t *d) { int i; for (i = 0; i < 128; i++) d[i] = 0; d[0] = 0xA0; d[8] = d[9] = 0xFF; seal(d); }
static void format(int s)
{
    int i; uint8_t *m = img[s]; for (i = 0; i < SIZE; i++) m[i] = 0; m[0] = 'M'; m[1] = 'C'; seal(m);
    for (i = 1; i < 16; i++) clear(DIR(s, i)); for (i = 16; i < 36; i++) { uint8_t *f = m + i * 128; wr(f, 0xFFFFFFFFu); f[8] = f[9] = 0xFF; seal(f); }
    for (i = 0; i < 128; i++) m[63 * 128 + i] = m[i]; dirty[s] = 1;
}
int card_failed;
static void save(int s) { if (dirty[s]) { dirty[s] = 0; if (hf_save(fname[s], img[s], SIZE)) { card_saves++; card_failed = 0; } else card_failed = dirty[s] = 1; } }
static int fitted(int s)
{
    if (card_none) return 0;
    if (!tried[s]) {
        void *f; uint8_t *m; tried[s] = fresh[s] = 1; f = hf_open(fname[s]);
        if (f || !s) { m = host_alloc(SIZE); img[s] = m; if (!f || hf_size(f) != SIZE || hf_read(f, 0, m, SIZE) != SIZE) { if (f) { hf_close(f); if (s) img[s] = 0; else { img[s] = 0; return 0; } return 0; } format(s); dirty[s] = 0; } else hf_close(f); }
    }
    return img[s] != 0;
}
static int good(int s) { return img[s][0] == 'M' && img[s][1] == 'C'; }
/* "bu00:NAME" -> slot, and the name on its own */
static int parse(uint32_t a, char *n)
{
    int i, s; char h[5]; for (i = 0; i < 5; i++) { h[i] = RB(a + i); if (!h[i]) return -1; } if (h[0] != 'b' || h[1] != 'u' || h[4] != ':') return -1; s = h[2] - '0'; if (s < 0 || s > 1) return -1;
    for (i = 0; i < 21 && RB(a + 5 + i); i++) n[i] = RB(a + 5 + i); n[i] = 0; return fitted(s) && good(s) ? s : -1;
}
static int match(const char *p, const uint8_t *n) { for (; *p; p++, n++) { if (*p == '*') return 1; if (*p != '?' && *p != (char)*n) return 0; if (!*n) return 0; } return !*n; }
static int lookup(int s, const char *n, int from) { int i; for (i = from; i < 16; i++) if (DIR(s, i)[0] == 0x51 && match(n, DIR(s, i) + 10)) return i; return 0; }
static int nextblock(int s, int i) { const uint8_t *d = DIR(s, i); int n = d[8] | d[9] << 8; return n < 15 ? n + 1 : 0; }
static uint32_t create(int s, const char *n, int blocks)
{
    int i, k = 0, use[15]; uint8_t *d; if (blocks < 1 || blocks > 15) return 0; for (i = 1; i < 16 && k < blocks; i++) if ((DIR(s, i)[0] & 0xF0) == 0xA0) use[k++] = i; if (k < blocks) return 0;
    for (k = 0; k < blocks; k++) { d = DIR(s, use[k]); clear(d); d[0] = !k ? 0x51 : k == blocks - 1 ? 0x53 : 0x52; if (k < blocks - 1) { d[8] = use[k + 1] - 1; d[9] = 0; } if (!k) { wr(d + 4, blocks * 8192u); for (i = 0; n[i] && i < 20; i++) d[10 + i] = n[i]; } seal(d); }
    dirty[s] = 1; return use[0];
}
static uint8_t *place(int s, int first, uint32_t pos) { while (pos >= 8192) { first = nextblock(s, first); if (!first) return 0; pos -= 8192; } return img[s] + first * 8192 + pos; }
static uint32_t entry(int s, int i, uint32_t to)
{
    const uint8_t *d = DIR(s, i); int k; for (k = 0; k < 20; k++) WB(to + k, d[10 + k]); WW(to + 20, d[0]); WW(to + 24, rd(d + 4)); WW(to + 28, 0); WW(to + 32, i); WW(to + 36, 0); return to;
}
/* events: 4 = done, 0x100 = nobody there, 0x2000 = a card not seen before (or, from a load, one without a format) */
uint32_t card_bios(CPUState *cpu, uint32_t f, uint32_t a, uint32_t b, uint32_t c)
{
    char n[24]; int s = a >> 4 & 1, i, h;
    switch (f) {
    case 0xAAB: bios_deliver(cpu, 0xF4000001u, !fitted(s) ? 0x100 : fresh[s] ? 0x2000 : 4); return 1;
    case 0xAAC: bios_deliver(cpu, 0xF4000001u, !fitted(s) ? 0x100 : good(s) ? 4 : 0x2000); return 1;
    case 0xB4E: if (fitted(s)) { fresh[s] = 0; if (c && b < 1024) { for (i = 0; i < 128; i++) img[s][b * 128 + i] = RB(c + i); dirty[s] = 1; save(s); } } bios_deliver(cpu, 0xF0000011u, fitted(s) ? 4 : 0x100); return 1;
    case 0xB4F: if (fitted(s) && b < 1024) for (i = 0; i < 128; i++) WB(c + i, img[s][b * 128 + i]); bios_deliver(cpu, 0xF0000011u, fitted(s) ? 4 : 0x100); return 1;
    case 0xB32: if ((s = parse(a, n)) < 0) return ~0u; for (h = 0; h < 8 && fd[h].used; h++) ; if (h == 8) return ~0u;
        i = lookup(s, n, 1); if (b & 0x200) { if (i || !(i = create(s, n, b >> 16))) return ~0u; } if (!i) return ~0u;
        fd[h].used = 1; fd[h].slot = s; fd[h].first = i; fd[h].pos = 0; fd[h].wrote = (b & 0x200) != 0; fd[h].nowait = (b & 0x8000) != 0; return h + 2;
    case 0xB33: h = a - 2; if (h < 0 || h > 7 || !fd[h].used) return ~0u; fd[h].pos = c == 1 ? fd[h].pos + b : b; return fd[h].pos;
    case 0xB34: case 0xB35: { uint32_t k, size; h = a - 2; if (h < 0 || h > 7 || !fd[h].used) return ~0u; s = fd[h].slot; size = rd(DIR(s, fd[h].first) + 4);
        for (k = 0; k < c && fd[h].pos < (int)size; k++, fd[h].pos++) { uint8_t *p = place(s, fd[h].first, fd[h].pos); if (!p) break; if (f == 0xB34) WB(b + k, *p); else *p = RB(b + k); }
        if (f == 0xB35 && k) { dirty[s] = 1; fd[h].wrote = 1; } if (fd[h].nowait) { bios_deliver(cpu, 0xF4000001u, k == c ? 4 : 0x8000); return 0; } return k; }
    case 0xB36: h = a - 2; if (h < 0 || h > 7 || !fd[h].used) return ~0u; fd[h].used = 0; if (fd[h].wrote) save(fd[h].slot); return a;
    case 0xB41: { int k; n[0] = 0; for (k = 0; k < 4; k++) if (!RB(a + k)) return 0; s = RB(a + 2) - '0'; if (s < 0 || s > 1 || !fitted(s)) return 0; format(s); save(s); return 1; }
    case 0xB42: if ((find.slot = parse(a, n)) < 0) return 0; for (i = 0; i < 24; i++) find.pat[i] = n[i]; if (!n[0]) find.pat[0] = '*', find.pat[1] = 0; i = lookup(find.slot, find.pat, 1); find.at = i; return i ? entry(find.slot, i, b) : 0;
    case 0xB43: if (!find.at || find.slot < 0 || !(i = lookup(find.slot, find.pat, find.at + 1))) { find.at = 0; return 0; } find.at = i; return entry(find.slot, i, a);
    case 0xB45: if ((s = parse(a, n)) < 0 || !(i = lookup(s, n, 1))) return 0; while (i) { int k = nextblock(s, i); DIR(s, i)[0] = 0xA0 | (DIR(s, i)[0] & 15); seal(DIR(s, i)); i = k; } dirty[s] = 1; save(s); return 1;
    }
    return 0;
}
