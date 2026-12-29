/* run the recompiled test scene on a Linux host (x86 or qemu-m68k), write PPMs */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lean.h"
#include "gpu.h"
#include "host.h"
#include "../src/test_addr.h"
void *host_alloc(unsigned long n) { return calloc(1, n); }
void host_fatal(const char *m, uint32_t v) { printf("FATAL %s %08x\n", m, (unsigned)v); exit(5); }
static const uint8_t exe[] = {
#include "exe.inc"
};
int main(int ac, char **av)
{
    static CPUState c; int n = ac > 1 ? atoi(av[1]) : 60, i, x, y, X, Y, W, H; const char *dir = ac > 2 ? av[2] : 0; uint32_t h = 2166136261u;
    ps_init(); gpu_init(); ps_load(PS_LOAD, exe, sizeof exe);
#define RUN(f, a) (c.gpr[4] = (a), c.gpr[29] = 0x801FFF00u, c.gpr[31] = 0x80000004u, ps_run(&c, f, 0x80000004u))
    if (n >= 0) RUN(PS_INIT, 0);
    for (i = 0; i < n; i++) {
        RUN(PS_FRAME, i);
        if (i & 1) { X = 0; Y = 256; } else X = Y = 0; W = 512; H = 240;
        for (y = 0; y < H; y++) for (x = 0; x < W; x++) h = (h ^ vram[Y + y][X + x]) * 16777619u;
        if (dir && (i % 60) == 20) { char p[200]; sprintf(p, "%s/f%04d.ppm", dir, i); FILE *f = fopen(p, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H); for (y = 0; y < H; y++) for (x = 0; x < W; x++) { uint32_t v = vram[Y + y][X + x]; fputc((v & 31) * 255 / 31, f); fputc((v >> 5 & 31) * 255 / 31, f); fputc((v >> 10 & 31) * 255 / 31, f); } fclose(f); }
    }
    printf("frames %d hash %08x guest_instr %lu polys %lu pixels %lu unknown_io %lu\n", n, (unsigned)h, (unsigned long)ps_blk, (unsigned long)gpu_npoly, (unsigned long)gpu_npix, (unsigned long)ps_unknown_io); return 0;
}
