#include <time.h>
#include <unistd.h>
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
volatile uint32_t gaps; static int maxvb; static const char *dir; static FILE *disc; static CPUState c; static int nlog;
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
void *hf_open(const char *n) { return fopen(n, "rb"); } long hf_read(void *f, uint32_t p, void *b, long n) { fseek(f, p, SEEK_SET); return fread(b, 1, n, f); } uint32_t hf_size(void *f) { fseek(f, 0, SEEK_END); return ftell(f); } void hf_close(void *f) { if (f) fclose(f); } int hf_save(const char *n, const void *b, long k) { FILE *f = fopen(n, "wb"); if (!f) return 0; fwrite(b, 1, k, f); fclose(f); return 1; } static volatile int wake; void host_music(void) { wake = 1; }
/* PAD="800:start,830:,1200:cross" = hold those buttons from that vblank on */
int host_pads = 1;      /* PAD2 plugs in a second one */
uint32_t host_pad(int port)
{
    static const char *nm[] = { "select", "l3", "r3", "start", "up", "right", "down", "left", "l2", "r2", "l1", "r1", "triangle", "circle", "cross", "square" }; const char *e = getenv(port ? "PAD2" : "PAD"); uint32_t m = 0; (void)port;
    while (e && *e) { uint32_t t = strtoul(e, (char **)&e, 10), k = 0; int i; if (*e == ':') e++; while (*e && *e != ',') { for (i = 0; i < 16; i++) { int l = strlen(nm[i]); if (!strncmp(e, nm[i], l) && (e[l] == ',' || e[l] == '+' || !e[l])) { k |= 1u << i; e += l; break; } } if (i == 16) e++; else if (*e == '+') e++; } if (*e) e++; if (ps_vblanks >= t) m = k; }
    return m;
}
static int every = 50; static void ppm(const char *n, int X, int Y, int W, int H) { char p[300]; int x, y; FILE *f; sprintf(p, "%s/%s.ppm", dir, n); f = fopen(p, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H); for (y = 0; y < H; y++) for (x = 0; x < W; x++) { uint32_t v; if (gpu_disp24 && strcmp(n, "vram")) { const uint16_t *q = vram[(Y + y) & 511]; int k; for (k = x * 3; k < x * 3 + 3; k++) fputc(q[(X + (k >> 1)) & 1023] >> (k & 1) * 8 & 255, f); continue; } v = vram[(Y + y) & 511][(X + x) & 1023]; fputc((v & 31) * 255 / 31, f); fputc((v >> 5 & 31) * 255 / 31, f); fputc((v >> 10 & 31) * 255 / 31, f); } fclose(f); }
/* sound: one vblank's worth at a time; WAV=file keeps it */
static FILE *wav; static double vn, von, vmix, vpk; static uint32_t wavn, sndh = 2166136261u;
static void wavhead(void) { uint32_t h[11] = { 0x46464952, 36 + wavn * 4, 0x45564157, 0x20746D66, 16, 0x00020001, 44100, 176400, 0x00100004, 0x61746164, wavn * 4 }; uint8_t b[44]; int i; for (i = 0; i < 44; i++) b[i] = h[i >> 2] >> (i & 3) * 8; fseek(wav, 0, SEEK_SET); fwrite(b, 1, 44, wav); }
static void sound(void)
{
    static int16_t o[882 * 2]; int i; static int16_t cd[882 * 2]; int k; k = cd_audio(cd, 882); spu_render(o, 882, k ? cd : 0); { extern uint32_t spu_mixed; static uint32_t m0; double v = (spu_mixed - m0) / 882.0; m0 = spu_mixed; if (ps_vblanks > 2300) { vn++; von += spu_voices; vmix += v; if (v > vpk) vpk = v; } } for (i = 0; i < 1764; i++) sndh = (sndh ^ (uint16_t)o[i]) * 16777619u;
    if (!wav && getenv("WAV")) { wav = fopen(getenv("WAV"), "wb"); wavhead(); } if (wav) { for (i = 0; i < 1764; i++) { fputc(o[i], wav); fputc(o[i] >> 8, wav); } wavn += 882; }
}
void cmp_report(void) __attribute__((weak));
static void finish(int rc)
{
    int i, j; uint32_t h = 2166136261u; const uint16_t *v = vram[0]; for (i = 0; i < 1024 * 512; i++) h = (h ^ v[i]) * 16777619u; for (i = 0; i < (int)RAM_SIZE; i += 4) h = (h ^ *(u32a *)(ps_ram + i)) * 16777619u;
    printf("END vblanks %u guest_instr %u polys %u pixels %u unknown_io %u cd_reads %u state_hash %08x\n", (unsigned)ps_vblanks, (unsigned)ps_blk, (unsigned)gpu_npoly, (unsigned)gpu_npix, (unsigned)ps_unknown_io, (unsigned)cd_reads, (unsigned)h);
    { extern uint32_t sio_polls, mdec_blocks; printf("flips %u ", (unsigned)gpu_flips); printf("pad polls %u, movie blocks %u\n", (unsigned)sio_polls, (unsigned)mdec_blocks); } printf("pc-ish ra=%08x sp=%08x\nBIOS:", (unsigned)c.gpr[31], (unsigned)c.gpr[29]); for (i = 0; i < 3; i++) for (j = 0; j < 256; j++) if (bios_calls[i][j]) printf(" %X0:%02X=%u", 10 + i, j, (unsigned)bios_calls[i][j]); printf("\nCD:"); for (i = 0; i < 32; i++) if (cd_cmds[i]) printf(" %02x=%u", i, (unsigned)cd_cmds[i]); printf("\n");
    if (vn) printf("voices in the race: %.1f switched on, %.1f really mixed, most %.1f\n", von / vn, vmix / vn, vpk); { extern uint32_t xa_under; { extern uint32_t pace_frames, pace_skipped, pace_extra; printf("race frames %u, %u of them not drawn, %u extra pictures\n", (unsigned)pace_frames, (unsigned)pace_skipped, (unsigned)pace_extra); } printf("movie sound ran dry %u times, ", (unsigned)xa_under); } printf("music ran dry %u times, ", (unsigned)music_under); printf("sound gaps %u, processor busy %u%%, ", (unsigned)gaps, 0); printf("sound_hash %08x\n", (unsigned)sndh); if (wav) { wavhead(); fclose(wav); } if (cmp_report) cmp_report();
    if (dir) { int x, y, w, hh; gpu_display(&x, &y, &w, &hh); printf("display %d,%d %dx%d\n", x, y, w, hh); ppm("vram", 0, 0, 1024, 512); ppm("screen", x, y, w, hh); } exit(rc);
}
void host_fatal(const char *m, uint32_t v) { if (getenv("DUMP")) { FILE *f = fopen(getenv("DUMP"), "wb"); uint32_t i; for (i = 0; i < RAM_SIZE; i++) fputc(ps_ram[i ^ SW1], f); fclose(f); } printf("FATAL %s %08x\n", m, (unsigned)v); finish(5); }
/* SLOW=ms: a processor that needs that much longer for every frame. PACE=file: when each new frame came */
typedef unsigned int ULONG; extern uint32_t pace_frames; static void slow(void) { static uint32_t f; static int ms = -1; static FILE *pf; struct timespec t; if (ms < 0) { ms = getenv("SLOW") ? atoi(getenv("SLOW")) : 0; if (getenv("PACE")) pf = fopen(getenv("PACE"), "w"); } { static uint32_t pf0; static int lm = -1; if (lm < 0) lm = getenv("SLOWL") ? atoi(getenv("SLOWL")) : 0; if (lm && pace_frames != pf0) usleep(lm * 1000 * (pace_frames - pf0)); pf0 = pace_frames; } /* SLOWL=ms: and this for the thinking alone */ if (gpu_flips == f) return; f = gpu_flips; if (pf) { clock_gettime(CLOCK_MONOTONIC, &t); fprintf(pf, "%u %.4f\n", (unsigned)ps_vblanks, t.tv_sec % 100000 + t.tv_nsec * 1e-9); } if (ms && ps_vblanks > 2150) usleep(ms * 1000); }
#include "smooth.h"
extern volatile ULONG vbl_ticks; static double now(void); uint32_t host_clock(void);
void host_show(void)
{   /* WAITV: the screen shows no more than one picture a refresh. LAG=file: how old each picture is when it's shown */
    static int w = -1; static FILE *f; static ULONG t; if (w < 0) { w = getenv("WAITV") != 0; if (getenv("LAG")) f = fopen(getenv("LAG"), "w"); }
    slow(); if (w) { while (vbl_ticks == t) usleep(200); t = vbl_ticks; } if (f) fprintf(f, "%u %.3f %.3f\n", (unsigned)ps_vblanks, host_clock() / (CLK / 1000.0), (int32_t)(host_clock() - pace_moment) / (CLK / 1000.0));
}
void host_vblank(void) { slow(); if (dir && ps_vblanks % every == 0) { char n[20]; int x, y, w, h; gpu_display(&x, &y, &w, &h); sprintf(n, "v%05u", (unsigned)ps_vblanks); ppm(n, x, y, w, h); } if ((int)ps_vblanks >= maxvb) finish(0); }

#include <signal.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>
 volatile ULONG vbl_ticks; static int autotick;
#define REST() usleep(300)
#include "clock.h"
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static double t0; uint32_t host_clock(void) { return (uint32_t)(uint64_t)((now() - t0) * CLK); }
static void *ticker(void *a) { double hz = getenv("HZ") ? atof(getenv("HZ")) : 50; for (;;) { ULONG w = (now() - t0) * hz; if (w > vbl_ticks) { vbl_ticks = w; ps_irq = 1; } usleep(500); } }      /* HZ=60: another screen */
static void *reader(void *a) { for (;;) if (!music_step()) usleep(3000); }
static void *player(void *a) { double nx = now(); for (;;) { sound(); nx += 0.02; if (now() > nx + 0.02) { gaps++; nx = now(); } while (now() < nx) usleep(300); } }
int main(int ac, char **av)
{
    static uint8_t b[0x200000]; pthread_t t; FILE *f = fopen(av[1], "rb"); uint32_t n = fread(b, 1, sizeof b, f), i, h[16]; for (i = 0; i < 16; i++) h[i] = b[i * 4] | b[i * 4 + 1] << 8 | b[i * 4 + 2] << 16 | (uint32_t)b[i * 4 + 3] << 24;
    maxvb = atoi(av[2]); if (*av[3] != '-') dir = av[3]; cue = disc_cue(av[4]); if (!cue) { puts(disc_err); return 5; } setvbuf(stdout, 0, _IOLBF, 0); if (getenv("EVERY")) every = atoi(getenv("EVERY"));
    host_pads = getenv("PAD2") ? 2 : 1; if (getenv("RATE")) pace_rate = atoi(getenv("RATE")); ps_init(); gpu_init(); music_init(); t0 = now(); pthread_create(&t, 0, ticker, 0); pthread_create(&t, 0, reader, 0); pthread_create(&t, 0, player, 0);
    ps_load(h[6], b + 2048, n - 2048); c.gpr[28] = h[5]; c.gpr[29] = c.gpr[30] = h[12]; c.gpr[31] = 0x0000FFD0u; ps_run(&c, h[4], 0x0000FFD0u); return 0;
}
