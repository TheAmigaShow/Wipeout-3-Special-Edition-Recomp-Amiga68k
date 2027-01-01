/* The game on a bare 68060 inside sim060: same code as the Amiga program, with the
 * simulator standing in for the disc, the clock interrupt and the screen memory. */
#include <stdint.h>
#include "lean.h"
#include "hw.h"
#include "host.h"
#include "gpu.h"
#include "spu.h"
#include "disc.h"
typedef uint32_t ULONG; typedef uint16_t UWORD;
#define SH ((volatile uint32_t *)0xF0000000u)
#define VMEM 0xC0000000u
enum { S_OPEN = 1, S_READ, S_SIZE, S_PRINT, S_NUM, S_START, S_STOP, S_SECTION };
static uint32_t sh(uint32_t f, uint32_t a, uint32_t b, uint32_t c, uint32_t d) { SH[1] = a; SH[2] = b; SH[3] = c; SH[4] = d; SH[0] = f; return SH[0]; }
static void say(const char *s) { sh(S_PRINT, (uint32_t)s, 0, 0, 0); } static void num(const char *s, uint32_t v) { sh(S_NUM, (uint32_t)s, v, 0, 0); }
void *memcpy(void *d, const void *s, unsigned long n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned long n) { uint8_t *a = d; while (n--) *a++ = c; return d; }
int memcmp(const void *x, const void *y, unsigned long n) { const uint8_t *a = x, *b = y; for (; n--; a++, b++) if (*a != *b) return *a - *b; return 0; }
unsigned long strlen(const char *s) { unsigned long n = 0; while (*s++) n++; return n; }
volatile ULONG vbl_ticks; static int autotick, startvb, endvb;
#define REST() sh(9, 0, 0, 0, 0)
uint32_t host_clock(void) { return vbl_ticks * (CLK / 50); }      /* no finer than the tick, here */
#include "clock.h"
#include "smooth.h"
static uint8_t heap[24 << 20] __attribute__((aligned(16))); static uint32_t hp;
void *host_alloc(unsigned long n) { void *p = heap + hp; hp += (n + 15) & ~15u; return p; }
void host_log(const char *f, ...) { uint32_t *a = (uint32_t *)&f; sh(S_PRINT, (uint32_t)f, 1, a[1], a[2]); } void host_music(void) {}
void host_fatal(const char *m, uint32_t v) { num(m, v); sh(S_STOP, 0, 0, 0, 0); for (;;) ; }
int hf_save(const char *n, const void *b, long k) { return 0; }
void *hf_open(const char *n) { return (void *)sh(S_OPEN, (uint32_t)n, 0, 0, 0); } long hf_read(void *f, uint32_t p, void *b, long n) { return sh(S_READ, (uint32_t)f, p, (uint32_t)b, n); } uint32_t hf_size(void *f) { return sh(S_SIZE, (uint32_t)f, 0, 0, 0); } void hf_close(void *f) { (void)f; }
int host_sector(uint32_t l, uint8_t *r) { return disc_raw(l, r); }
int host_pads = 1;
uint32_t host_pad(int port)
{
    static const UWORD s[][2] = { { 300, 3 }, { 400, 3 }, { 500, 3 }, { 750, 14 }, { 900, 14 }, { 1000, 3 }, { 1150, 14 }, { 1300, 14 }, { 1450, 14 }, { 1600, 14 }, { 1750, 14 } }; int i; (void)port;
    if (ps_vblanks >= 2300) return 1 << 14; for (i = 0; i < 11; i++) if (ps_vblanks - s[i][0] < 15) return 1UL << s[i][1]; return 0;
}
/* the screen: 640x480 16-bit, as in ami/w3.c */
static UWORD conv[65536], xmap[2048]; static ULONG line[1024]; static int mapw = -1, back; extern void blit_512_640_2(const UWORD *, ULONG *, ULONG *, const UWORD *), blit_512_640(const UWORD *, UWORD *, const UWORD *), blit_copy(const ULONG *, ULONG *, long), blit_plain(const UWORD *, ULONG *, const UWORD *, long); static int AW, AH;
static void present(void)
{
    int dx, dy, dw, dh, x, y, last = -1; uint8_t *base = (uint8_t *)VMEM + back * 0x100000; UWORD *l = (UWORD *)line; back ^= 1; gpu_display(&dx, &dy, &dw, &dh); if (dw > 1024) dw = 1024; if (dh > 1024) dh = 1024;
    if (dw != mapw) { for (x = 0; x < AW; x++) xmap[x] = x * dw / AW; mapw = dw; }
    for (y = 0; y < AH; y++, base += AW * 2) { int sy = y * dh / AH;
        if (sy != last) { const UWORD *v = gpu_pic(dy + sy) + dx; last = sy; if (gpu_native()) { blit_copy((const ULONG *)v, (ULONG *)base, AW >> 4); continue; } if (dw == AW && AH == dh) { blit_plain(v, (ULONG *)base, conv + 32768, AW >> 3); continue; } if (dw == 512 && AW == 640 && dx <= 512) { if (y + 1 < AH && (y + 1) * dh / AH == sy && !(y + 2 < AH && (y + 2) * dh / AH == sy)) { blit_512_640_2(v, (ULONG *)base, (ULONG *)(base + AW * 2), conv + 32768); y++; base += AW * 2; } else blit_512_640_2(v, (ULONG *)base, line, conv + 32768); continue; } else for (x = 0; x < AW; x++) l[x] = conv[v[xmap[x]] ^ 0x8000]; }
        blit_copy(line, (ULONG *)base, AW >> 4); }
}
static uint32_t f0, t0; static ULONG lastf = ~0UL;
void host_show(void) { lastf = gpu_flips; if (ps_vblanks >= startvb) { sh(S_SECTION, 2, 0, 0, 0); present(); sh(S_SECTION, 0, 0, 0, 0); } }
#ifndef RATE            /* build with X=-DRATE=0 for as many pictures as it can */
#define RATE 25
#endif
void host_vblank(void)
{
    static ULONG idle; static int16_t o[1764], cd[1764]; int k; while (music_step()) ; sh(S_SECTION, 1, 0, 0, 0); k = cd_audio(cd, 882); 
#ifdef USECARD          /* build with X=-DUSECARD: the effects on a card. Plain memory stands in for it, so the bus is not counted. */
    { static uint32_t mem[32]; spu_cardbase = (volatile uint8_t *)mem; mem[0] = 0; spu_card(o, 882, k ? cd : 0); }
#else
    spu_render(o, 882, k ? cd : 0);
#endif
    sh(S_SECTION, 0, 0, 0, 0);
    if (gpu_flips != lastf || ++idle >= 25) { lastf = gpu_flips; idle = 0; if (ps_vblanks >= startvb) { sh(S_SECTION, 2, 0, 0, 0); present(); sh(S_SECTION, 0, 0, 0, 0); } }
    if (ps_vblanks == startvb) { f0 = gpu_flips; t0 = vbl_ticks; sh(S_START, 0, 0, 0, 0); }
    if (ps_vblanks == endvb) { sh(S_STOP, gpu_flips - f0, vbl_ticks - t0, 0, 0); for (;;) ; }
}
static CPUState cpu;
void start_c(void)
{
    static uint8_t b[0x180000], r[2352] __attribute__((aligned(4))); uint32_t lba, sz, n, i, h[16]; startvb = SH[8]; endvb = SH[9]; AW = SH[10]; AH = SH[11];
    if (!disc_cue((const char *)0x1000)) { say(disc_err); sh(S_STOP, 0, 0, 0, 0); } if (!disc_find("SCES_028.45", &lba, &sz)) say("no program on the disc\n");
    for (n = 0; n < sz && disc_raw(lba + (n >> 11), r); n += 2048) memcpy(b + n, r + 24, 2048); for (i = 0; i < 16; i++) h[i] = b[i * 4] | b[i * 4 + 1] << 8 | b[i * 4 + 2] << 16 | (uint32_t)b[i * 4 + 3] << 24;
    for (i = 0; i < 65536; i++) conv[i ^ 0x8000] = (i & 31) << 11 | (i & 0x3E0) << 1 | (i >> 10 & 31);
    pace_rate = RATE; ps_init(); gpu_narrow = AW == 320;
#ifdef HIGH             /* X='-DRATE=0 -DHIGH': draw at the size of the screen */
    gpu_high = 1; gpu_hw = AW; gpu_hh = AH;
#endif
    gpu_init();
#ifdef SWAPPED            /* X=-DSWAPPED: a screen with its bytes exchanged, as on WinUAE */
    gpu_bytes(1);
#endif
 music_init(); ps_load(h[6], b + 2048, n - 2048); cpu.gpr[28] = h[5]; cpu.gpr[29] = cpu.gpr[30] = h[12]; cpu.gpr[31] = 0x0000FFD0u; ps_run(&cpu, h[4], 0x0000FFD0u); say("the game returned\n"); sh(S_STOP, 0, 0, 0, 0);
}
__asm__(".text\n.globl _start\n_start:\n\tjsr start_c\n1:\tbra 1b\n");
