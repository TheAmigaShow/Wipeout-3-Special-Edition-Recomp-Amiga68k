/* Pieces of the game replaced or stepped around.
 *
 * First, the wait for the next vertical blank. The original counts loops to notice that something is wrong, which goes off far too
 * early on anything faster than a PS1, and spins the whole time. This one rests. */
#include "lean.h"
#include "hw.h"
#include "host.h"
#define VSYNCS 0x8017B0FCu                     /* the library's count of vertical blanks */
void func_8015FA7C_ps1(CPUState *cpu); void host_rest(void);
void func_8015FA7C(CPUState *cpu)              /* a0 = count to wait for, a1 = patience */
{
    uint32_t t0 = ps_vblanks, until = cpu->gpr[4], most = cpu->gpr[5] * 2 + 2;
    if (cpu->pc) { func_8015FA7C_ps1(cpu); return; }
    while ((int32_t)RW(VSYNCS) < (int32_t)until) {
        if (ps_vblanks - t0 > most) { cpu->gpr[5] = 0; func_8015FA7C_ps1(cpu); return; }      /* no blank seen: let the original complain and repair things */
#ifdef SIM_TIME
        if ((int32_t)(ps_next - ps_blk) > 0) ps_blk = ps_next;
        ps_irq_take(cpu, 0x8015FAA4u);
#else
        host_rest(); if (ps_irq) ps_irq_take(cpu, 0x8015FAA4u);
#endif
    }
    cpu->gpr[2] = 0; cpu->pc = cpu->gpr[31];
}
