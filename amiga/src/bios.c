/* The BIOS services this game uses, done directly (no BIOS image needed). */
#include "hw.h"
#include "host.h"
#include "gpu.h"
#include "card.h"
#define RFE 0x0000FFF0u                 /* "return from exception" marker address */
#define R(n) (cpu->gpr[n])
uint32_t bios_calls[3][256];
static struct { uint32_t cls, spec, mode, func, st; } ev[32];
static uint32_t hook, chain[4], rcnt_clear[4] = { 1, 1, 1, 1 }, seed = 1; static int in_exc;

static uint32_t gcall(CPUState *cpu, uint32_t f, uint32_t a0)
{ uint32_t ra = R(31), pc = cpu->pc; R(4) = a0; R(31) = 0x0000FFE0u; ps_run(cpu, f, 0x0000FFE0u); R(31) = ra; cpu->pc = pc; return R(2); }
void bios_deliver(CPUState *cpu, uint32_t cls, uint32_t spec)
{
    int i; for (i = 0; i < 32; i++) if (ev[i].st == 0x2000 && ev[i].cls == cls && ev[i].spec == spec) { if (ev[i].mode == 0x1000 && ev[i].func) gcall(cpu, ev[i].func, 0); else ev[i].st = 0x4000; }
}
void ps_exception(CPUState *cpu)
{
    uint32_t save[32], hi = cpu->hi, lo = cpu->lo, pc = cpu->pc, sr = ps_sr; int i, p;
    if (in_exc) return;
    in_exc = 1; for (i = 0; i < 32; i++) save[i] = R(i);
    ps_sr &= ~1u; ps_irq_update(); R(29) = 0x8000DF00u;
    for (p = 0; p < 4; p++) { uint32_t s = chain[p]; while (s) { uint32_t f1 = RW(s + 8), f2 = RW(s + 4), v; if (f1 && (v = gcall(cpu, f1, 0)) && f2) gcall(cpu, f2, v); s = RW(s); } }
    if (ps_istat & ps_imask & 1) { bios_deliver(cpu, 0xF2000003u, 2); if (rcnt_clear[3]) ps_istat &= ~1u; }
    for (i = 0; i < 3; i++) if (ps_istat & ps_imask & (0x10u << i)) { bios_deliver(cpu, 0xF2000000u + i, 2); if (rcnt_clear[i]) ps_istat &= ~(0x10u << i); }
    if (hook) { /* the game's own handler, entered like longjmp(buf, 1) */
        R(31) = RW(hook); R(29) = RW(hook + 4); R(30) = RW(hook + 8); for (i = 0; i < 8; i++) R(16 + i) = RW(hook + 12 + i * 4); R(28) = RW(hook + 44); R(2) = 1;
        ps_run(cpu, R(31), RFE);
    } else ps_istat &= ~ps_imask;
    for (i = 0; i < 32; i++) R(i) = save[i];
    cpu->hi = hi; cpu->lo = lo; cpu->pc = pc; ps_sr = sr; in_exc = 0; ps_irq_update();
}
int psx_syscall(CPUState *cpu, uint32_t c)
{
    (void)c;
    if (R(4) == 1) { R(2) = (ps_sr & 0x401) == 0x401; ps_sr &= ~0x401u; }      /* EnterCriticalSection */
    else if (R(4) == 2) ps_sr |= 0x401;                                       /* ExitCriticalSection */
    ps_irq_update(); return 0;
}
static uint32_t gstrlen(uint32_t s) { uint32_t n = 0; while (RB(s + n)) n++; return n; }
static void gprintf(CPUState *cpu)
{
    char out[512], num[16]; int o = 0, arg = 1; uint32_t f = R(4), c;
#define ARG (arg < 4 ? R(4 + arg) : RW(R(29) + arg * 4))
    while ((c = RB(f++)) && o < 480) {
        int w = 0, zero = 0, k = 0, neg = 0; uint32_t v; if (c != '%') { out[o++] = c; continue; }
        c = RB(f++); if (c == '0') { zero = 1; c = RB(f++); } while (c >= '0' && c <= '9') { w = w * 10 + c - '0'; c = RB(f++); } while (c == 'l' || c == 'h') c = RB(f++);
        if (c == '%') { out[o++] = '%'; continue; }
        v = ARG; arg++;
        if (c == 's') { while (RB(v) && o < 480) out[o++] = RB(v++); continue; } if (c == 'c') { out[o++] = v; continue; }
        if (c == 'd' || c == 'i') { if ((int32_t)v < 0) { neg = 1; v = -v; } do num[k++] = '0' + v % 10; while (v /= 10); } else do num[k++] = "0123456789abcdef"[v & 15]; while (v >>= 4);
        if (neg) num[k++] = '-'; while (k < w && k < 15) num[k++] = zero ? '0' : ' '; while (k) out[o++] = num[--k];
    }
    out[o] = 0; host_log("[game] %s", out);
}
int ps_bios(CPUState *cpu)
{
    uint32_t t = cpu->pc & 0x1FFFFFFF, n = R(9) & 0xFF, a = R(4), b = R(5), c = R(6), i, v = 0;
    if (t >= 0x1000 && t < 0xF000) { cpu->pc = R(31); return 1; }   /* pointers read from the stand-in kernel tables: do nothing */
    if (t != 0xA0 && t != 0xB0 && t != 0xC0) return 0;
    bios_calls[(t >> 4) - 10][n]++;
    switch (t << 4 | n) {
    case 0xA0E: v = (int32_t)a < 0 ? -a : a; break;
    case 0xA10: { int neg = 0; while (RB(a) == ' ') a++; if (RB(a) == '-') { neg = 1; a++; } while (RB(a) >= '0' && RB(a) <= '9') v = v * 10 + RB(a++) - '0'; if (neg) v = -v; break; }
    case 0xA13: WW(a, R(31)); WW(a + 4, R(29)); WW(a + 8, R(30)); for (i = 0; i < 8; i++) WW(a + 12 + i * 4, R(16 + i)); WW(a + 44, R(28)); break;
    case 0xA15: v = a; a += gstrlen(a); do WB(a++, RB(b)); while (RB(b++)); break;
    case 0xA17: case 0xA18: { uint32_t k = n == 0x18 ? c : 0xFFFFFFFF; while (k-- && !v) { v = (uint32_t)RB(a) - RB(b); if (!RB(a)) break; a++; b++; } break; }
    case 0xA19: v = a; do WB(a++, RB(b)); while (RB(b++)); break;
    case 0xA1B: v = gstrlen(a); break;
    case 0xA25: v = a >= 'a' && a <= 'z' ? a - 32 : a; break;
    case 0xA28: for (i = 0; i < b; i++) WB(a + i, 0); break;
    case 0xA2A: v = a; for (i = 0; i < c; i++) WB(a + i, RB(b + i)); break;
    case 0xA2B: v = a; for (i = 0; i < c; i++) WB(a + i, b); break;
    case 0xA2E: for (i = 0; i < c; i++) if (RB(a + i) == (b & 0xFF)) { v = a + i; break; } break;
    case 0xA2F: seed = seed * 0x41C64E6Du + 0x3039; v = seed >> 16 & 0x7FFF; break;
    case 0xA30: seed = a; break;
    case 0xA3F: gprintf(cpu); break;
    case 0xA49: gpu_gp0(&a, 1); break;
    case 0xA39: case 0xA44: case 0xA72: break;
    case 0xA70: for (i = 0; i < 0x50; i += 4) WW(0x80006EE0u + i, 0);      /* the memory card joins the list of devices: the game's library looks for it there */
        WW(0x80006EE0u, 0x80006F40u); WB(0x80006F40u, 'b'); WB(0x80006F41u, 'u'); WB(0x80006F42u, 0); WW(0x80000150u, 0x80006EE0u); WW(0x80000154u, 0x50); break;
    case 0xAAB: case 0xAAC: case 0xB32: case 0xB33: case 0xB34: case 0xB35: case 0xB36: case 0xB41: case 0xB42: case 0xB43: case 0xB45: case 0xB4E: case 0xB4F: v = card_bios(cpu, t << 4 | n, a, b, c); break;
    case 0xB07: bios_deliver(cpu, a, b); break;
    case 0xB08: v = 0xFFFFFFFF; for (i = 0; i < 32; i++) if (!ev[i].st) { ev[i].cls = a; ev[i].spec = b; ev[i].mode = c; ev[i].func = R(7); ev[i].st = 0x1000; v = 0xF1000000u | i; break; } break;
    case 0xB09: ev[a & 31].st = 0; v = 1; break;
    case 0xB0A: case 0xB0B: if (ev[a & 31].st == 0x4000) { ev[a & 31].st = 0x2000; v = 1; } else if (n == 0x0A) { v = 1; host_log("WaitEvent: not ready\n"); } break;
    case 0xB0C: if (ev[a & 31].st) ev[a & 31].st = 0x2000; v = 1; break;
    case 0xB0D: if (ev[a & 31].st) ev[a & 31].st = 0x1000; v = 1; break;
    case 0xB17: cpu->pc = RFE; return 1;
    case 0xB18: hook = 0; break;
    case 0xB19: hook = a; break;
    case 0xB3F: { char s[200]; for (i = 0; i < 199 && RB(a + i); i++) s[i] = RB(a + i); s[i] = 0; host_log("[game] %s\n", s); break; }
    case 0xB47: case 0xB50: case 0xB4A: case 0xB4B: case 0xB14: case 0xB5B: break;
    case 0xB56: case 0xB57: v = n == 0x56 ? 0x80000700u : 0x80000A00u; for (i = 0; i < 0x60; i++) WW(v + i * 4, 0x80002000u + i * 0x40); break;
    case 0xC02: WW(b, chain[a & 3]); chain[a & 3] = b; break;
    case 0xC03: { uint32_t *p = &chain[a & 3], s = *p; if (s == b) *p = RW(b); else while (s && RW(s) != b) s = RW(s); if (s && s != b) WW(s, RW(b)); break; }
    case 0xC0A: v = rcnt_clear[a & 3]; rcnt_clear[a & 3] = b; break;
    default: host_log("BIOS %X:%02X not done (a0=%08x a1=%08x)\n", t >> 4, n, a, b);
    }
    R(2) = v; cpu->pc = R(31); return 1;
}
