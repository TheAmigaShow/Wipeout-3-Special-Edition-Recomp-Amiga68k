#include <stdio.h>
#include <stdlib.h>
#include "lean.h"
#include "gpu.h"
#include "host.h"
#include "test_addr.h"
#include "selftest.h"
void *host_alloc(unsigned long n) { return calloc(1, n); } void host_fatal(const char *m, uint32_t v) { printf("FATAL %s %x\n", m, v); exit(5); }
static const uint8_t exe[] = {
#include "exe.inc"
};
int main(void) { static CPUState c; int i; uint32_t h = 2166136261u, b0, b1, p0;
    ps_init(); gpu_init(); ps_load(PS_LOAD, exe, sizeof exe);
#define RUN(f, a) (c.gpr[4] = (a), c.gpr[29] = 0x801FFF00u, c.gpr[31] = 0x80000004u, ps_run(&c, f, 0x80000004u))
    RUN(PS_INIT, 0); b0 = ps_blk; p0 = gpu_npix; for (i = 0; i < 400; i++) { RUN(PS_FRAME, i); if (i < 60) h = hash_vram((i & 1) * 256, h); }
    printf("#define EXP_SCENE 0x%08xu\n#define EXP_GTE 0x%08xu\n#define GI_INIT %uu\n#define GI_FRAME %uu\n#define PIX_FRAME %uu\n#define POLY_FRAME %uu\n", h, selftest_gte(6000), b0, (ps_blk - b0) / 400, (gpu_npix - p0) / 400, gpu_npoly / 400); return 0; }
