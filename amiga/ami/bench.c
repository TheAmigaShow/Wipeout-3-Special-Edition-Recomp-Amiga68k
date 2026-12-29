/* W3Bench: how fast does this Amiga run recompiled PS1 code? Shell program. */
#include "amiga.h"
#include "minilib.h"
extern void *__wbmsg;
#include "lean.h"
#include "gpu.h"
#include "host.h"
#include "test_addr.h"
#include "expect.h"
#include "selftest.h"
extern void run_on_stack(void *s, void (*fn)(void));
void *host_alloc(unsigned long n) { return xalloc(n, 0); }
void host_fatal(const char *m, uint32_t v) { printf_("%s: 0x%08x\n", m, (unsigned long)v); fatal("stopped"); }
static const uint8_t exe[] = {
#include "exe.inc"
};
static CPUState c; static int secs = 4, rc;
#define RUN(f, a) (c.gpr[4] = (a), c.gpr[29] = 0x801FFF00u, c.gpr[31] = 0x80000004u, ps_run(&c, f, 0x80000004u))
static uint32_t ticks(void) { static LONG d[3]; DateStamp(d); return d[1] * 3000u + d[2]; }
/* run fn(i) for about `secs` seconds; returns count*100/seconds */
static uint32_t rate(void (*fn)(int))
{
    uint32_t t0, t = ticks(), n = 0, step = 1; while ((t0 = ticks()) == t) ;
    do { uint32_t k; for (k = 0; k < step; k++) fn(n++); t = ticks() - t0; if (t < 5 && step < 100000) step *= 2; } while (t < secs * 50u);
    return n > 800000u ? n / t * 5000u : n * 5000u / t;
}
static void t_init(int i) { (void)i; RUN(PS_INIT, 0); }
static void t_frame(int i) { RUN(PS_FRAME, i % 400); }
static CPUState g;
static void t_gte(int i) { int k; (void)i; for (k = 0; k < 100; k++) { GTE_CMD(&g, 0x0280030); GTE_CMD(&g, 0x1400006); GTE_CMD(&g, 0x158002D); } }
static uint32_t tri4[7] = { 0x24808080, 0x00000000, 0x7FC00000, 0x000001FF, 0x000A00FF, 0x00EF0000, 0x0000FF00 };
static void t_fill(int i) { (void)i; gpu_gp0(tri4, 7); }
static uint16_t *shot; static void t_show(int i) { (void)i; gpu_present(shot, 512); }
static void show(const char *what, uint32_t whole100, const char *unit) { printf_("  %s %lu.%02lu %s\n", what, whole100 / 100, whole100 % 100, unit); }
static void save_ilbm(void)
{   /* last frame as a 24-bit IFF picture */
    static const uint8_t hd[] = { 'F','O','R','M',0,0,0,0,'I','L','B','M','B','M','H','D',0,0,0,20, 2,0, 0,240, 0,0,0,0, 24,0,0,0, 0,0, 1,1, 2,0, 0,240, 'B','O','D','Y',0,0,0,0 };
    uint32_t body = 64u * 24 * 240, n = sizeof hd + body, x, y, p; uint8_t *b = xalloc(n, 0), *o = b + sizeof hd; BPTR f;
    memcpy(b, hd, sizeof hd); *(uint32_t *)(b + 4) = n - 8; *(uint32_t *)(b + sizeof hd - 4) = body;
    for (y = 0; y < 240; y++) for (p = 0; p < 24; p++) for (x = 0; x < 512; x++) { uint32_t v = vram[y][x] >> (p / 8 * 5) & 31; v = v << 3 | v >> 2; if (v >> (p & 7) & 1) o[(y * 24 + p) * 64 + (x >> 3)] |= 0x80 >> (x & 7); }
    f = Open("W3Bench.iff", 1006); if (f) { Write(f, b, n); Close(f); printf_("Saved the last frame as W3Bench.iff\n"); }
}
static void bench(void)
{
    int i; uint32_t h = 2166136261u, r, q; 
    printf_("W3Bench 1 - recompiled PS1 code on 68k\n\n");
    ps_init(); gpu_init(); ps_load(PS_LOAD, exe, sizeof exe); shot = xalloc(512 * 256 * 2, 0);
    printf_("Self-check\n"); q = selftest_gte(6000); printf_("  Geometry: %s (%08x)\n", q == EXP_GTE ? "OK" : "WRONG", (unsigned long)q); if (q != EXP_GTE) rc = 10;
    RUN(PS_INIT, 0); for (i = 0; i < 60; i++) { RUN(PS_FRAME, i); h = hash_vram((i & 1) * 256, h); }
    printf_("  Picture:  %s (%08x)\n\nSpeed\n", h == EXP_SCENE ? "OK" : "WRONG", (unsigned long)h); if (h != EXP_SCENE) rc = 10;
    gpu_nodraw = 1; r = rate(t_init); show("PS1 program code:  ", r * (GI_INIT / 100) / 10000, "million PS1 instructions/s (a real PS1 peaks near 34)");
    r = rate(t_frame); show("Game logic + 3D:   ", r, "frames/s, nothing drawn"); gpu_nodraw = 0;
    selftest_gte(1); { static const uint32_t k[] = { 0x1000, 0, 0x1000, 0, 0x1000, 0, 0, 1000 }; for (i = 0; i < 8; i++) lg_write_ctrl(&g, i, k[i]); lg_write_ctrl(&g, 24, 256 << 16); lg_write_ctrl(&g, 25, 120 << 16); lg_write_ctrl(&g, 26, 300); lg_write_ctrl(&g, 29, 341); for (i = 0; i < 3; i++) { lg_write_data(&g, i * 2, (uint32_t)(i * 90 + 20) << 16 | (i * 70 & 0xFFFF)); lg_write_data(&g, i * 2 + 1, i * 40); } }
    r = rate(t_gte); show("Geometry:          ", r / 10, "thousand triangles/s");
    RUN(PS_FRAME, 0); { static const uint32_t e[] = { 0xE3000000, 0xE407BDFF, 0xE5000000 }; gpu_gp0(e, 3); for (i = 0; i < 16; i++) vram[511][i] = 0x1234 + i * 777; } r = rate(t_fill); show("Textured fill:     ", r * 611 / 10000, "million pixels/s, 4-bit textures");
    r = rate(t_show); show("Convert for RTG:   ", r, "screens/s at 512x240, to Fast RAM");
    r = rate(t_frame); show("Whole test scene:  ", r, "frames/s at 512x240, drawn in software");
    printf_("\n"); RUN(PS_INIT, 0); RUN(PS_FRAME, 140); save_ilbm();
}
int main(void)
{
    static struct { void *lo, *hi, *sp; } ss; char *a; 
    DOSBase = OpenLibrary("dos.library", 37); if (!DOSBase) return 20;
    if (__wbmsg) { CloseLibrary(DOSBase); return 5; }
    a = GetArgStr(); if (a && *a >= '1' && *a <= '9') secs = *a - '0';
    ss.lo = xalloc(131072, 0); ss.hi = (char *)ss.lo + 131072; ss.sp = ss.hi; run_on_stack(&ss, bench);
    xfree_all(); CloseLibrary(DOSBase); return rc;
}
