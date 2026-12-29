/* Lean 68k runtime for psxrecomp output. Guest RAM is kept as native 32-bit words
 * ("word-swapped"): 32-bit accesses cost nothing extra on a big-endian CPU, 16-bit
 * addresses are XORed with 2 and 8-bit addresses with 3. */
#ifndef LEAN_H
#define LEAN_H
#include <stdint.h>
typedef struct CPUState {
    uint32_t gpr[32];
    uint32_t pc, hi, lo;
    uint32_t cop0[32];
    uint32_t gte_data[32], gte_ctrl[32];
} CPUState;
typedef struct { uint32_t addr, resume; void (*fn)(CPUState *); } LeanEntry;
typedef struct { uint32_t lo, hi; const LeanEntry *tab; int n; uint32_t sig[8]; } LeanOverlay;
extern const LeanOverlay lean_overlays[]; extern const int lean_overlays_n;
extern const LeanEntry lean_table[]; extern const int lean_table_n;

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define SW2 2u
#define SW1 3u
#else
#define SW2 0u
#define SW1 0u
#endif
#define RAM_SIZE 0x200000u
#define AINL static inline __attribute__((always_inline))
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
/* leading zeros of v, which is not 0. BFFFO does it in one instruction, but WinUAE's JIT hands that, like all bitfield instructions and the
 * branches on overflow, to its interpreter, and on an 060 it is no quicker than this */
extern const uint8_t clz8[256];
AINL int clz(uint32_t v)
{
#ifdef __mc68000__
    int n = 0; if (v < 0x10000u) { n = 16; v <<= 16; } if (v < 0x1000000u) { n += 8; v <<= 8; } return n + clz8[v >> 24];
#else
    return __builtin_clz(v);
#endif
}
typedef uint32_t u32a __attribute__((may_alias)); typedef uint16_t u16a __attribute__((may_alias));

/* RAM, and 8 MB up the scratchpad: the low 24 bits of a guest address then lead to either (see hot.h) */
extern uint8_t ps_ram[0x800000 + 1024 + 64];
#define ps_spad (ps_ram + 0x800000)
extern volatile uint32_t ps_irq;
extern uint32_t ps_blk;
uint32_t ps_slow_r(uint32_t a, int size); void ps_slow_w(uint32_t a, uint32_t v, int size);
void ps_irq_take(CPUState *cpu, uint32_t pc);
void ps_run(CPUState *cpu, uint32_t addr, uint32_t stop);
void ps_callx(CPUState *cpu, uint32_t addr, uint32_t ret);

#define PHYS(a) ((a) & 0x1FFFFFFFu)
AINL uint32_t RW(uint32_t a) { uint32_t p = PHYS(a); if (UNLIKELY(p >= RAM_SIZE)) return ps_slow_r(a, 4); return *(u32a *)(ps_ram + p); }
AINL uint16_t RH(uint32_t a) { uint32_t p = PHYS(a); if (UNLIKELY(p >= RAM_SIZE)) return ps_slow_r(a, 2); return *(u16a *)(ps_ram + (p ^ SW2)); }
AINL uint8_t  RB(uint32_t a) { uint32_t p = PHYS(a); if (UNLIKELY(p >= RAM_SIZE)) return ps_slow_r(a, 1); return ps_ram[p ^ SW1]; }
AINL void WW(uint32_t a, uint32_t v) { uint32_t p = PHYS(a); if (UNLIKELY(p >= RAM_SIZE)) ps_slow_w(a, v, 4); else *(u32a *)(ps_ram + p) = v; }
AINL void WH(uint32_t a, uint16_t v) { uint32_t p = PHYS(a); if (UNLIKELY(p >= RAM_SIZE)) ps_slow_w(a, v, 2); else *(u16a *)(ps_ram + (p ^ SW2)) = v; }
AINL void WB(uint32_t a, uint8_t v)  { uint32_t p = PHYS(a); if (UNLIKELY(p >= RAM_SIZE)) ps_slow_w(a, v, 1); else ps_ram[p ^ SW1] = v; }

static inline uint32_t psx_lwl(uint32_t a, uint32_t r) { uint32_t w = RW(a & ~3u), s = 24 - 8 * (a & 3); return s ? (r & ((1u << s) - 1)) | (w << s) : w; }
static inline uint32_t psx_lwr(uint32_t a, uint32_t r) { uint32_t w = RW(a & ~3u), s = 8 * (a & 3); return s ? (r & ~(0xFFFFFFFFu >> s)) | (w >> s) : w; }
static inline void psx_swl(uint32_t a, uint32_t r) { uint32_t b = a & ~3u, s = 24 - 8 * (a & 3); WW(b, s ? (RW(b) & ~(0xFFFFFFFFu >> s)) | (r >> s) : r); }
static inline void psx_swr(uint32_t a, uint32_t r) { uint32_t b = a & ~3u, s = 8 * (a & 3); WW(b, s ? (RW(b) & ((1u << s) - 1)) | (r << s) : r); }

/* SIM_TIME: guest time advances with executed guest instructions, so runs are
 * exactly repeatable. Without it time comes from the host (real time). */
#if defined(COUNT_GUEST) || defined(SIM_TIME)
#define BLK(n) (ps_blk += (n))
#else
#define BLK(n) ((void)0)
#endif
#ifdef SIM_TIME
extern uint32_t ps_next;
#define IRQ(pcv) do { if (UNLIKELY(ps_irq) || UNLIKELY((int32_t)(ps_blk - ps_next) >= 0)) ps_irq_take(cpu, pcv); } while (0)
#else
#define IRQ(pcv) do { if (UNLIKELY(ps_irq)) ps_irq_take(cpu, pcv); } while (0)
#endif
int ps_fix(CPUState *cpu, uint32_t ret);
#define BACK(ret) do { if (UNLIKELY(cpu->pc != (ret)) && !ps_fix(cpu, ret)) return; cpu->pc = 0; } while (0)
#define CALL(fn, ret) do { fn(cpu); BACK(ret); } while (0)
#define CALLX(t, ret) do { ps_callx(cpu, t, ret); BACK(ret); } while (0)
void psx_unknown_dispatch(CPUState *cpu, uint32_t addr, uint32_t phys);
void psx_restore_state_escape(void);
int psx_syscall(CPUState *cpu, uint32_t code); void psx_break(CPUState *cpu, uint32_t code); void psx_arith_overflow(CPUState *cpu);
#include "gte.h"
#endif
