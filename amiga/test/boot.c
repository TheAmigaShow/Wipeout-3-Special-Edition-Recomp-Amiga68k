#include <math.h>
/* boot the real game program: boot EXE VBLANKS [OUTDIR] [DISC.bin] */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "hw.h"
#include "gpu.h"
#include "host.h"
#include "spu.h"
#include "disc.h"
extern uint32_t bios_calls[3][256], cd_reads, cd_cmds[32], cd_missing;
static int maxvb; static const char *dir; static FILE *disc; static CPUState c; static int nlog;
void *host_alloc(unsigned long n) { return calloc(1, n); }
void host_log(const char *f, ...) { va_list a; if (nlog++ > 200) return; va_start(a, f); printf("%5u ", (unsigned)ps_vblanks); vprintf(f, a); va_end(a); }
/* "-" as the disc: a valid but almost empty ISO, to see which files the game asks for */
static int fake; static void le(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; p[4] = v >> 24; p[5] = v >> 16; p[6] = v >> 8; p[7] = v; }
static int dirent(uint8_t *p, uint32_t lba, uint32_t sz, int fl, const char *n, int nl) { int len = 33 + nl + !(nl & 1); memset(p, 0, len); p[0] = len; le(p + 2, lba); le(p + 10, sz); p[25] = fl; p[28] = p[31] = 1; p[32] = nl; memcpy(p + 33, n, nl); return len; }
static int fakesec(uint32_t l, uint8_t *r)
{
    uint32_t a = l + 150; uint8_t *d = r + 24; int o = 0; static uint32_t seen[64]; static int ns; int i;
#define BCD(v) ((v) / 10 << 4 | (v) % 10)
    memset(r, 0, 2352); memset(r + 1, 255, 10); r[12] = BCD(a / 4500); r[13] = BCD(a / 75 % 60); r[14] = BCD(a % 75); r[15] = 2; r[18] = r[22] = 8;
    if (l == 16) { d[0] = 1; memcpy(d + 1, "CD001\1", 6); memcpy(d + 8, "PLAYSTATION", 11); le(d + 80, 330000); le(d + 132, 10); d[132 + 0] = 10; d[140] = 18; d[130] = 0; d[128] = 0; d[129] = 8; d[130] = 8; dirent(d + 156, 22, 2048, 2, "\0", 1); }
    else if (l == 17) { d[0] = 255; memcpy(d + 1, "CD001\1", 6); }
    else if (l == 18 || l == 19) { d[0] = 1; d[2] = 22; d[6] = 1; }
    else if (l == 22) { o += dirent(d + o, 22, 2048, 2, "\0", 1); o += dirent(d + o, 22, 2048, 2, "\1", 1); o += dirent(d + o, 23, 68, 0, "SYSTEM.CNF;1", 12); }
    for (i = 0; i < ns && seen[i] != l; i++) ; if (i == ns && ns < 64) { seen[ns++] = l; host_log("CD: first read of sector %u\n", l); }
    return 1;
}
static int cue;
/* name each disc file as the game first opens it (needs DISC.bin.map) */
static struct { uint32_t lba, n; char name[40]; int seen; } fm[256]; static int nfm;
static void loadmap(const char *disc_) { char p[300]; FILE *f; sprintf(p, "%s.map", disc_); f = fopen(p, "r"); if (!f) return; while (nfm < 256 && fscanf(f, "%u %u %39s", &fm[nfm].lba, &fm[nfm].n, fm[nfm].name) == 3) nfm++; fclose(f); }
static void track(uint32_t l) { static int last = -1; int i; for (i = 0; i < nfm; i++) if (l >= fm[i].lba && l < fm[i].lba + (fm[i].n + 2047) / 2048) { if (i != last) host_log("CD: reading %s from sector %u (%s)\n", fm[i].name, l - fm[i].lba, fm[i].seen++ ? "again" : "first time"); last = i; return; } last = -1; }
int host_sector(uint32_t l, uint8_t *r) { if (fake) return fakesec(l, r); track(l); if (cue) return disc_raw(l, r); return disc && !fseek(disc, (long)l * 2352, SEEK_SET) && fread(r, 1, 2352, disc) == 2352; }
void *hf_open(const char *n) { return fopen(n, "rb"); } long hf_read(void *f, uint32_t p, void *b, long n) { fseek(f, p, SEEK_SET); return fread(b, 1, n, f); } uint32_t hf_size(void *f) { fseek(f, 0, SEEK_END); return ftell(f); } void hf_close(void *f) { if (f) fclose(f); } int hf_save(const char *n, const void *b, long k) { FILE *f = fopen(n, "wb"); if (!f) return 0; fwrite(b, 1, k, f); fclose(f); return 1; } void host_music(void) {}
/* AUTO=address of the first ship's record: steer the player's ship along the line one of the others takes, from vblank AFROM to ATO */
#define SHIP(k, o) (*(int32_t *)(ps_ram + b + (k) * 0x16C + (o)))
static uint32_t autopilot(void)
{
    static int px[4000], pz[4000], n, at, on; static uint32_t lastv, m; static int lead = -1; char *e = getenv("AUTO"); uint32_t b, s; int k, x, z; double fx, fz, tx, tz, c, d, sp; if (!e) return 0;
    if (ps_vblanks < (uint32_t)atoi(getenv("AFROM")) || ps_vblanks > (uint32_t)atoi(getenv("ATO"))) { n = at = 0; return 0; } if (ps_vblanks == lastv) return m; lastv = ps_vblanks; b = strtoul(e, 0, 16); if (b < 16) { static int said; b = (*(uint32_t *)(ps_ram + 0x1D7038) & 0x1FFFFF) + 0x20; if (!said) { said = 1; printf("ships at %x\n", b); for (k = 0; k < 12; k++) printf("ship %d at %d,%d\n", k, SHIP(k, 0x38), SHIP(k, 0x40)); } }
    if (lead < 0) lead = getenv("LEAD") ? atoi(getenv("LEAD")) : 4; x = SHIP(lead, 0x38); z = SHIP(lead, 0x40);
    if (n < 4000 && (!n || hypot(x - px[n - 1], z - pz[n - 1]) > 1500)) { px[n] = x; pz[n++] = z; }
    x = SHIP(9, 0x38); z = SHIP(9, 0x40); fx = SHIP(9, 8); fz = SHIP(9, 0x10); sp = hypot(SHIP(9, 0x48), SHIP(9, 0x50));
    { int best = at; double bd = 1e18; for (k = at; k < n && k < at + 12; k++) { d = hypot(px[k] - x, pz[k] - z); if (d < bd) { bd = d; best = k; } } at = best; k = at + 2 + (int)(sp / 14000); if (k >= n) k = n - 1; }
    tx = px[k] - x; tz = pz[k] - z; d = hypot(tx, tz) * hypot(fx, fz); c = d > 0 ? (fx * tz - fz * tx) / d : 0; m = 0; if (d > 0 && fx * tx + fz * tz < 0) c = c < 0 ? -1 : 1;
    if (getenv("FLIP")) c = -c; if (c > 0.05) m |= 1u << 5; else if (c < -0.05) m |= 1u << 7; if (c > 0.45) m |= 1u << 9; if (c < -0.45) m |= 1u << 8; if (fabs(c) < 0.6 || sp < 15000) m |= 1u << 14;
    if (getenv("ATRACE") && ps_vblanks % 50 == 0) printf("auto %u at %d,%d point %d of %d off %.0f turn %.2f speed %.0f\n", (unsigned)ps_vblanks, x, z, at, n, hypot(px[at] - x, pz[at] - z), c, sp); return m;
}
/* PAD="800:start,830:,1200:cross" = hold those buttons from that vblank on */
#include "smooth.h"
void host_show(void) {}
#ifdef SMOOTH_TEST
/* every step is drawn twice: as the last step was, which should give the very same picture again, and as this one is */
void smooth_pic(uint32_t step, int pass, int alpha)
{
    static uint16_t a[256][512]; static uint32_t n, bad, tot; static int lim = -1; int x, y, w, h, i, j, d = 0; gpu_display(&x, &y, &w, &h); if (w > 512) w = 512; if (h > 256) h = 256;
    if (lim < 0) lim = getenv("SMV") ? 9 : 0; if (getenv("SMSEQ") && (int)(step - 200) >= atoi(getenv("SMSEQ")) && (int)(step - 200) < atoi(getenv("SMSEQ")) + 8) { char f[80]; FILE *o; sprintf(f, "/tmp/seq%d_%d.raw", (int)(step - 200) - atoi(getenv("SMSEQ")), pass); o = fopen(f, "wb"); for (i = 0; i < 256; i++) fwrite(&vram[(y + i) & 511][x], 2, 512, o); fclose(o); printf("seq step %u pass %d blank %u\n", (unsigned)step, pass, (unsigned)ps_vblanks); }
    if (getenv("SMSAME")) { if (!pass) { for (i = 0; i < h; i++) memcpy(a[i], &vram[(y + i) & 511][x], w * 2); return; } } else
    if (pass) { for (i = 0; i < h; i++) memcpy(a[i], &vram[(y + i) & 511][x], w * 2); return; }
    if (ps_vblanks > 2350) { char f[300]; uint16_t *p; for (i = 0; i < h; i++) for (p = &vram[(y + i) & 511][x], j = 0; j < w; j++) { int u = p[j], v = a[i][j], e = abs((u & 31) - (v & 31)) + abs((u >> 5 & 31) - (v >> 5 & 31)) + abs((u >> 10 & 31) - (v >> 10 & 31)); d += e > lim; } tot += d; n++; if (getenv("SMV")) printf("step %u blank %u: %d pixels differ\n", (unsigned)step, (unsigned)ps_vblanks, d);
        if (getenv("SMBIG") && d > atoi(getenv("SMBIG")) && (!getenv("SMLO") || ((int)n >= atoi(getenv("SMLO")) && (int)n <= atoi(getenv("SMHI"))))) { char f[80]; FILE *o; sprintf(f, "%s_%05u.raw", getenv("SMOUT"), (unsigned)n); o = fopen(f, "wb"); fwrite(a, 1, sizeof a, o); for (i = 0; i < 256; i++) fwrite(&vram[(y + i) & 511][x], 2, 512, o); fclose(o); }
        if (getenv("SMSTEP") && atoi(getenv("SMSTEP")) == (int)n) { FILE *o = fopen("/tmp/smt.raw", "wb"); fwrite(a, 1, sizeof a, o); for (i = 0; i < 256; i++) fwrite(&vram[(y + i) & 511][x], 2, 512, o); fclose(o); } if (n % 100 == 0) printf("smooth: %u steps, %u pixels differ on average\n", (unsigned)n, (unsigned)(tot / n)); }
}
#endif
int host_pads = 1;      /* PAD2 plugs in a second one */
uint32_t host_pad(int port)
{
    static const char *nm[] = { "select", "l3", "r3", "start", "up", "right", "down", "left", "l2", "r2", "l1", "r1", "triangle", "circle", "cross", "square" }; const char *e = getenv(port ? "PAD2" : "PAD"); uint32_t m = 0; (void)port;
    while (e && *e) { uint32_t t = strtoul(e, (char **)&e, 10), k = 0; int i; if (*e == ':') e++; while (*e && *e != ',') { for (i = 0; i < 16; i++) { int l = strlen(nm[i]); if (!strncmp(e, nm[i], l) && (e[l] == ',' || e[l] == '+' || !e[l])) { k |= 1u << i; e += l; break; } } if (i == 16) e++; else if (*e == '+') e++; } if (*e) e++; if (ps_vblanks >= t) m = k; }
    return port ? m : m | autopilot();
}
static int every = 50; static void ppm(const char *n, int X, int Y, int W, int H) { char p[300]; int x, y; FILE *f; sprintf(p, "%s/%s.ppm", dir, n); f = fopen(p, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H); for (y = 0; y < H; y++) for (x = 0; x < W; x++) { uint32_t v; if (gpu_disp24 && strcmp(n, "vram")) { const uint16_t *q = vram[(Y + y) & 511]; int k; for (k = x * 3; k < x * 3 + 3; k++) fputc(q[(X + (k >> 1)) & 1023] >> (k & 1) * 8 & 255, f); continue; } v = (strcmp(n, "vram") ? gpu_pic(Y + y) : vram[(Y + y) & 511])[(X + x) & 1023]; if (gpu_native() && strcmp(n, "vram")) v = gpu_ps1(v); fputc((v & 31) * 255 / 31, f); fputc((v >> 5 & 31) * 255 / 31, f); fputc((v >> 10 & 31) * 255 / 31, f); } fclose(f); }
/* sound: one vblank's worth at a time; WAV=file keeps it */
static FILE *wav; static double vn, von, vmix, vpk; static uint32_t wavn, sndh = 2166136261u;
static void wavhead(void) { uint32_t h[11] = { 0x46464952, 36 + wavn * 4, 0x45564157, 0x20746D66, 16, 0x00020001, 44100, 176400, 0x00100004, 0x61746164, wavn * 4 }; uint8_t b[44]; int i; for (i = 0; i < 44; i++) b[i] = h[i >> 2] >> (i & 3) * 8; fseek(wav, 0, SEEK_SET); fwrite(b, 1, 44, wav); }
static void sound(void)
{
    static int16_t o[882 * 2]; int i; static int16_t cd[882 * 2]; int k; while (music_step()) ; k = cd_audio(cd, 882); if (getenv("CARD")) { extern void card_play(int16_t *, int); spu_card(o, 882, k ? cd : 0); card_play(o, 882); } else spu_render(o, 882, k ? cd : 0); { extern uint32_t spu_mixed; static uint32_t m0; double v = (spu_mixed - m0) / 882.0; m0 = spu_mixed; if (ps_vblanks > 2300) { vn++; von += spu_voices; vmix += v; if (v > vpk) vpk = v; } } for (i = 0; i < 1764; i++) sndh = (sndh ^ (uint16_t)o[i]) * 16777619u;
    if (!wav && getenv("WAV")) { wav = fopen(getenv("WAV"), "wb"); wavhead(); } if (wav) { for (i = 0; i < 1764; i++) { fputc(o[i], wav); fputc(o[i] >> 8, wav); } wavn += 882; }
}
void cmp_report(void) __attribute__((weak));
static void finish(int rc)
{
    int i, j; uint32_t h = 2166136261u; const uint16_t *v = vram[0]; for (i = 0; i < 1024 * 512; i++) h = (h ^ v[i]) * 16777619u; for (i = 0; i < (int)RAM_SIZE; i += 4) h = (h ^ *(u32a *)(ps_ram + i)) * 16777619u;
    { extern uint32_t ps_idle; if (ps_idle) printf("idle skipped: %u of %u\n", (unsigned)ps_idle, (unsigned)ps_blk); } printf("END vblanks %u guest_instr %u polys %u pixels %u unknown_io %u cd_reads %u state_hash %08x\n", (unsigned)ps_vblanks, (unsigned)ps_blk, (unsigned)gpu_npoly, (unsigned)gpu_npix, (unsigned)ps_unknown_io, (unsigned)cd_reads, (unsigned)h);
    { extern uint32_t sio_polls, mdec_blocks; printf("flips %u ", (unsigned)gpu_flips); printf("pad polls %u, movie blocks %u\n", (unsigned)sio_polls, (unsigned)mdec_blocks); } printf("pc-ish ra=%08x sp=%08x\nBIOS:", (unsigned)c.gpr[31], (unsigned)c.gpr[29]); for (i = 0; i < 3; i++) for (j = 0; j < 256; j++) if (bios_calls[i][j]) printf(" %X0:%02X=%u", 10 + i, j, (unsigned)bios_calls[i][j]); printf("\nCD:"); for (i = 0; i < 32; i++) if (cd_cmds[i]) printf(" %02x=%u", i, (unsigned)cd_cmds[i]); printf("\n");
    if (vn) printf("voices in the race: %.1f switched on, %.1f really mixed, most %.1f\n", von / vn, vmix / vn, vpk); if (getenv("CARD")) { extern unsigned card_writes, card_reads, card_bad, card_unsent, card_clips, card_starts, card_sent, card_lost, card_regs, card_cut; extern double card_playing; printf("card: %u sounds started, %.1f playing, %u blocks sent (%u lost and sent again), %u of its own rules broken, %u samples never sent, %u clipped, %u moved on\ncard: %.0f words written and %.0f read a second\n", card_starts, card_playing / 882 / ps_vblanks, card_sent, card_lost, card_bad, card_unsent, card_clips, card_cut, card_writes * 50.0 / ps_vblanks, card_reads * 50.0 / ps_vblanks); } { extern uint32_t xa_under; printf("movie sound ran dry %u times, ", (unsigned)xa_under); } printf("music ran dry %u times, ", (unsigned)music_under); printf("sound_hash %08x\n", (unsigned)sndh); if (wav) { wavhead(); fclose(wav); } if (cmp_report) cmp_report();
    if (dir) { int x, y, w, hh; gpu_display(&x, &y, &w, &hh); printf("display %d,%d %dx%d\n", x, y, w, hh); ppm("vram", 0, 0, 1024, 512); if (getenv("VRAMRAW")) { FILE *o = fopen(getenv("VRAMRAW"), "wb"); fwrite(vram, 1, sizeof vram, o); fclose(o); } ppm("screen", x, y, w, hh); } exit(rc);
}
void host_fatal(const char *m, uint32_t v) { if (getenv("DUMP")) { FILE *f = fopen(getenv("DUMP"), "wb"); uint32_t i; for (i = 0; i < RAM_SIZE; i++) fputc(ps_ram[i ^ SW1], f); fclose(f); } printf("FATAL %s %08x\n", m, (unsigned)v); finish(5); }
void host_vblank(void) { { const char *e = getenv("RAMAT"); while (e && *e) { uint32_t t = strtoul(e, (char **)&e, 10); if (t == ps_vblanks) { char p[300]; FILE *f; uint32_t i; sprintf(p, "%s/ram%05u.bin", dir, (unsigned)t); if ((f = fopen(p, "wb"))) { for (i = 0; i < RAM_SIZE; i++) fputc(ps_ram[i ^ SW1], f); fclose(f); } } if (*e) e++; } } sound(); if (dir && ps_vblanks % every == 0) { char n[20]; int x, y, w, h; gpu_display(&x, &y, &w, &h); sprintf(n, "v%05u", (unsigned)ps_vblanks); ppm(n, x, y, w, h); } if ((int)ps_vblanks >= maxvb) finish(0); }
int main(int ac, char **av)
{
    static uint8_t b[0x200000]; if (getenv("EVERY")) every = atoi(getenv("EVERY")); FILE *f = fopen(av[1], "rb"); uint32_t n = fread(b, 1, sizeof b, f), i, h[16]; for (i = 0; i < 16; i++) h[i] = b[i * 4] | b[i * 4 + 1] << 8 | b[i * 4 + 2] << 16 | (uint32_t)b[i * 4 + 3] << 24;
    maxvb = atoi(av[2]); if (ac > 3 && *av[3] != '-') dir = av[3]; if (ac > 4) { if (*av[4] == '-') fake = 1; else if ((strstr(av[4], ".cue") || strstr(av[4], ".CUE"))) { cue = disc_cue(av[4]); if (!cue) { printf("%s\n", disc_err); return 5; } } else { disc = fopen(av[4], "rb"); loadmap(av[4]); } } setvbuf(stdout, 0, _IOLBF, 0);
    host_pads = getenv("PAD2") ? 2 : 1; if (getenv("RATE")) pace_rate = atoi(getenv("RATE")); ps_init(); gpu_narrow = getenv("NARROW") != 0; gpu_high = getenv("HIGH") != 0; if (gpu_high && atoi(getenv("HIGH")) > 1) { gpu_hw = atoi(getenv("HIGH")); gpu_hh = gpu_hw * 3 / 4; } gpu_init(); if (getenv("SW")) gpu_bytes(1); music_init(); ps_load(h[6], b + 2048, n - 2048); c.gpr[28] = h[5]; c.gpr[29] = c.gpr[30] = h[12]; c.gpr[31] = 0x0000FFD0u; ps_run(&c, h[4], 0x0000FFD0u); printf("main returned\n"); finish(0);
}
