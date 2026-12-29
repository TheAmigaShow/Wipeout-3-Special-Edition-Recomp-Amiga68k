/* Runtime core: guest memory, hardware registers, DMA, dispatch. */
#include "lean.h"
#include "gpu.h"
#include "host.h"
#include "hw.h"
#include "spu.h"
uint8_t ps_ram[0x800000 + 1024 + 64] __attribute__((aligned(16)));
volatile uint32_t ps_irq; uint32_t ps_blk, ps_unknown_io;
static uint32_t io[0x800];                      /* 1F801000..1F802FFF backing store */

/* --- dispatch: direct table over main RAM, one slot per guest word ------ */
typedef struct { uint16_t *d; uint32_t lo, n; const LeanEntry *tab; } Map;
static Map mains, ovls[4]; uint32_t ps_ovl_calls;
static void mkmap(Map *m, const LeanEntry *t, int n)
{
    uint32_t lo = 0xFFFFFFFF, hi = 0; int i;
    for (i = 0; i < n; i++) { uint32_t p = PHYS(t[i].addr) >> 2; if (p < lo) lo = p; if (p > hi) hi = p; }
    m->lo = lo; m->n = hi - lo + 1; m->tab = t; m->d = host_alloc(m->n * 2);
    for (i = 0; i < n; i++) m->d[(PHYS(t[i].addr) >> 2) - lo] = i + 1;
}
void ps_init(void) { int i; spu_init(); mkmap(&mains, lean_table, lean_table_n); for (i = 0; i < lean_overlays_n; i++) mkmap(&ovls[i], lean_overlays[i].tab, lean_overlays[i].n); }
AINL const LeanEntry *mlook(const Map *m, uint32_t a) { uint32_t p = (PHYS(a) >> 2) - m->lo; return p < m->n && m->d[p] ? &m->tab[m->d[p] - 1] : 0; }
static const LeanEntry *look(uint32_t a)
{
    int i, k; const LeanOverlay *o = lean_overlays;
    for (i = 0; i < lean_overlays_n; i++, o++) if (a - o->lo < o->hi - o->lo) {   /* shared address space: which code is loaded? */
        const u32a *w = (const u32a *)(ps_ram + PHYS(o->lo)); for (k = 0; k < 8 && (w[k] == o->sig[k] || !o->sig[k]); k++) ;
        if (k == 8) { ps_ovl_calls++; return mlook(&ovls[i], a); }
    }
    return mlook(&mains, a);
}
int ps_fix(CPUState *cpu, uint32_t ret)
{   /* a callee left for somewhere else: BIOS vector, tail call, or a real unwind */
    for (;;) {
        const LeanEntry *e;
        if (cpu->pc == ret) return 1;
        if ((cpu->pc & 0x1FFFFFFF) < 0x10000 && ps_bios(cpu)) continue;
        e = look(cpu->pc); if (!e || e->resume) return 0;
        cpu->pc = 0; e->fn(cpu);
    }
}
/* run from addr until guest control reaches `stop` */
void ps_run(CPUState *cpu, uint32_t a, uint32_t stop)
{
    cpu->pc = a;
    while (cpu->pc != stop) {
        const LeanEntry *e = look(cpu->pc);
        if (UNLIKELY(!e)) { if (ps_bios(cpu)) continue; psx_unknown_dispatch(cpu, cpu->pc, PHYS(cpu->pc)); return; }
        cpu->pc = e->resume; e->fn(cpu);
    }
    cpu->pc = 0;
}
/* indirect call: run one callee; the caller checks where control went */
void ps_callx(CPUState *cpu, uint32_t a, uint32_t ret)
{
    const LeanEntry *e = look(a); (void)ret;
    if (UNLIKELY(!e)) { cpu->pc = a; return; }
    cpu->pc = e->resume; e->fn(cpu);
}
void psx_unknown_dispatch(CPUState *cpu, uint32_t a, uint32_t p) { host_log("ra=%08x sp=%08x\n", cpu->gpr[31], cpu->gpr[29]); (void)p; host_fatal("jump to code that was not recompiled", a); }
void psx_restore_state_escape(void) {}
void psx_break(CPUState *cpu, uint32_t c) { (void)cpu; host_fatal("break", c); }
void psx_arith_overflow(CPUState *cpu) { host_fatal("arithmetic overflow", cpu->pc); }

/* --- time and interrupts -------------------------------------------------- */
uint32_t ps_istat, ps_imask, ps_sr = 0x40000401; uint32_t ps_vblanks;
#ifdef SIM_TIME
static uint32_t next_vb = CLK / 50;
#endif
AINL int pending(void) { return (ps_istat & ps_imask) && (ps_sr & 0x401) == 0x401; }
#ifdef SIM_TIME
void ps_irq_update(void) { ps_irq = pending(); }
#else
/* real time: keep polling while the CD or serial port has something under way,
 * or while vertical blanks are waiting to be delivered */
int host_behind(uint32_t next_vb);
static uint32_t next_vb = CLK / 50;
void ps_irq_update(void) { uint32_t w; ps_irq = pending() || cd_next(&w) || sio_next(&w) || host_behind(next_vb); }
#endif
void ps_raise(int line) { ps_istat |= 1u << line; ps_irq_update(); }
static struct { uint32_t base, mode, target, irq_at; int armed; } tm[3];
static uint32_t tdiv(int n) { uint32_t m = tm[n].mode >> 8 & 3; return n == 0 ? (m & 1 ? 5 : 1) : n == 1 ? (m & 1 ? 2157 : 1) : (m & 2 ? 8 : 1); }
static void tarm(int n)
{
    uint32_t t = tm[n].mode & 0x10 && tm[n].target ? tm[n].target : tm[n].mode & 0x20 ? 0xFFFF : 0;
    tm[n].armed = t != 0; tm[n].irq_at = tm[n].base + t * tdiv(n);
}
static uint32_t tread(int n) { uint32_t v = (ps_time() - tm[n].base) / tdiv(n); if (tm[n].mode & 8 && tm[n].target) v %= tm[n].target + 1; return v & 0xFFFF; }
#ifdef SIM_TIME
uint32_t ps_next = 0, ps_idle;
uint32_t ps_time(void) { return ps_blk * 2; }
#endif
void ps_events(void)
{
    uint32_t now = ps_time(), w, nx; int n;
    if ((int32_t)(now - next_vb) >= 0) { next_vb += CLK / 50; ps_vblanks++; ps_istat |= 1; host_vblank(); }
    for (n = 0; n < 3; n++) if (tm[n].armed && (int32_t)(now - tm[n].irq_at) >= 0) {
        ps_istat |= 0x10u << n; if (tm[n].mode & 0x40) { uint32_t per = tm[n].irq_at - tm[n].base; while ((int32_t)(now - tm[n].irq_at) >= 0) tm[n].irq_at += per; tm[n].base = tm[n].irq_at - per; } else tm[n].armed = 0; }
    cd_events(now); sio_events(now); mdec_events();
    nx = next_vb; for (n = 0; n < 3; n++) if (tm[n].armed && (int32_t)(tm[n].irq_at - nx) < 0) nx = tm[n].irq_at;
    if (cd_next(&w) && (int32_t)(w - nx) < 0) nx = w;
    if (sio_next(&w) && (int32_t)(w - nx) < 0) nx = w;
#ifdef SIM_TIME
    ps_next = ps_blk + ((int32_t)(nx - now) > 2 ? (nx - now) / 2 : 1);
#ifdef SKIP_IDLE
    if (ps_vblanks > 2250 && ps_next - ps_blk > 1000) ps_next = ps_blk + 1000;
#endif
#endif
    ps_irq_update();
}
#ifndef SIM_TIME
int host_poll(uint32_t pc);              /* 1 = nothing to do yet (used by the speed test) */
#endif
void ps_irq_take(CPUState *cpu, uint32_t pc)
{
#ifndef SIM_TIME
    if (host_poll(pc)) return;
#endif
#ifdef SKIP_IDLE
    if (ps_vblanks > 2250 && pc == 0x8015FAA4) { uint32_t to = ps_blk + ((int32_t)(next_vb - ps_time()) >> 1); if ((int32_t)(to - ps_blk) > 0) { ps_idle += to - ps_blk; ps_blk = to; } }
#endif
    (void)pc; ps_events(); if (pending()) ps_exception(cpu); }

/* --- DMA ----------------------------------------------------------------- */
void ps_dma_done(int ch)
{
    uint32_t dicr = io[0xF4 >> 2]; io[(0x88 + ch * 16) >> 2] &= ~0x11000000u;
    if (dicr >> (16 + ch) & 1) { io[0xF4 >> 2] = dicr |= 1u << (24 + ch); if (dicr & 0x800000) ps_raise(3); }
}
static void dma(int ch, uint32_t ctl)
{
    uint32_t *r = io + ((0x80 + ch * 16) >> 2), a = r[0] & 0x1FFFFC, n = (r[1] & 0xFFFF);
    if (!(ctl & 0x01000000)) return;
    r[2] = ctl;
    if ((ctl >> 9 & 3) == 1) n *= r[1] >> 16 ? r[1] >> 16 : 0x10000; else if (!n) n = 0x10000;
    if (ch == 6) while (n--) { RAMW(a) = n ? (a - 4) & 0x1FFFFF : 0xFFFFFF; a -= 4; }      /* clear ordering table */
    else if (ch == 2) {
        if ((ctl >> 9 & 3) == 2) {               /* linked list */
            int guard = 0x40000;
            do { uint32_t h = RAMW(a), c = h >> 24; if (c) gpu_gp0(&RAMW(a + 4), c); a = h & 0xFFFFFF; } while (!(a & 0x800000) && --guard);
            if (!guard) host_log("GPU list did not end\n");
        } else if (ctl & 1) gpu_gp0(&RAMW(a), n); else while (n--) { RAMW(a) = gpu_read(); a += 4; }
    } else if (ch == 3) cd_dma(a, n);
    else if (ch == 4) spu_dma(a, n, ctl & 1);
    else if (ch == 0) mdec_in(a, n);
    else if (ch == 1) { if (!mdec_out(a, n)) return; }
    else host_log("DMA channel %d: not done yet\n", ch);
    ps_dma_done(ch);
}

/* --- hardware registers -------------------------------------------------- */
uint32_t ps_slow_r(uint32_t a, int size)
{
    uint32_t p = PHYS(a), v, sh = 8 * (p & 3);
    if (p < 0x800000) { p &= RAM_SIZE - 1; return size == 4 ? *(u32a *)(ps_ram + p) : size == 2 ? *(u16a *)(ps_ram + (p ^ SW2)) : ps_ram[p ^ SW1]; }
    if (p - 0x1F800000u < 1024) { p &= 1023; return size == 4 ? *(u32a *)(ps_spad + p) : size == 2 ? *(u16a *)(ps_spad + (p ^ SW2)) : ps_spad[p ^ SW1]; }
    if (p - 0x1F801000u < 0x2000) {
        p -= 0x1F801000u;
        if (p - 0x40 < 0x10) { v = sio_r(p & 0xF); return size == 4 ? v : v & (size == 2 ? 0xFFFF : 0xFF); }
        if ((p & ~3u) == 0x800) { v = 0; for (sh = 0; sh < (uint32_t)size; sh++) v |= cd_r((p + (size == 4 ? sh : 0)) & 3) << sh * 8; return size == 4 ? v : v & (size == 2 ? 0xFFFF : 0xFF); }
        if (p - 0xC00 < 0x200) { v = spu_r(p & 0x1FE); return size == 4 ? v | spu_r((p & 0x1FC) + 2) << 16 : size == 2 ? v : v >> (p & 1) * 8 & 0xFF; }
        switch (p & ~3u) {
        case 0x70: v = ps_istat; break;
        case 0x74: v = ps_imask; break;
        case 0xF4: v = io[0xF4 >> 2]; if ((v & 0x800000) && (v >> 24 & v >> 16 & 0x7F)) v |= 0x80000000u; break;
        case 0x100: case 0x110: case 0x120: v = tread((p >> 4) & 3); break;
        case 0x104: case 0x114: case 0x124: v = tm[p >> 4 & 3].mode | 0x1800; break;
        case 0x108: case 0x118: case 0x128: v = tm[p >> 4 & 3].target; break;
        case 0x820: v = 0; break;
        case 0x824: v = mdec_stat(); break;
        case 0x810: v = gpu_read(); break;
        case 0x814: v = gpu_stat(); break;
        default: v = io[p >> 2];
        }
        v >>= sh; return size == 4 ? v : size == 2 ? v & 0xFFFF : v & 0xFF;
    }
    ps_unknown_io++; return 0xFFFFFFFFu;
}
void ps_slow_w(uint32_t a, uint32_t v, int size)
{
    uint32_t p = PHYS(a), sh = 8 * (p & 3);
    if (p < 0x800000) { p &= RAM_SIZE - 1; if (size == 4) *(u32a *)(ps_ram + p) = v; else if (size == 2) *(u16a *)(ps_ram + (p ^ SW2)) = v; else ps_ram[p ^ SW1] = v; return; }
    if (p - 0x1F800000u < 1024) { p &= 1023; if (size == 4) *(u32a *)(ps_spad + p) = v; else if (size == 2) *(u16a *)(ps_spad + (p ^ SW2)) = v; else ps_spad[p ^ SW1] = v; return; }
    if (p - 0x1F801000u < 0x2000) {
        p -= 0x1F801000u;
        if (p - 0x40 < 0x10) { sio_w(p & 0xF, v); PS_KICK();
            return; }
        if ((p & ~3u) == 0x800) { cd_w(p & 3, v & 0xFF); return; }
        if ((p & ~3u) == 0x70 && size != 4) { ps_istat &= (v << sh) | ~((size == 2 ? 0xFFFFu : 0xFFu) << sh); ps_irq_update(); return; }
        if (p - 0xC00 < 0x200) { spu_w(p & 0x1FE, v); if (size == 4) spu_w((p & 0x1FC) + 2, v >> 16); return; }
        if (size != 4) { uint32_t m = (size == 2 ? 0xFFFFu : 0xFFu) << sh; v = (io[p >> 2] & ~m) | ((v << sh) & m); if ((p & ~3u) == 0xF4) v &= m | 0x00FFFFFF; }      /* only flags in the part being written are acknowledged */
        switch (p & ~3u) {
        case 0x70: ps_istat &= v; ps_irq_update(); break;
        case 0x74: ps_imask = v; ps_irq_update(); break;
        case 0xF4: io[0xF4 >> 2] = (v & 0x00FF803F) | (io[0xF4 >> 2] & 0x7F000000 & ~v); break;
        case 0x100: case 0x110: case 0x120: { int n = p >> 4 & 3; tm[n].base = ps_time() - (v & 0xFFFF) * tdiv(n); tarm(n); break; }
        case 0x104: case 0x114: case 0x124: { int n = p >> 4 & 3; tm[n].mode = v & 0x3FF; tm[n].base = ps_time(); tarm(n); break; }
        case 0x108: case 0x118: case 0x128: { int n = p >> 4 & 3; tm[n].target = v & 0xFFFF; tarm(n); break; }
        case 0x820: mdec_w(0, v); break;
        case 0x824: mdec_w(1, v); break;
        case 0x810: gpu_gp0(&v, 1); break;
        case 0x814: gpu_gp1(v); break;
        default: io[p >> 2] = v; if (p >= 0x80 && p < 0xF0 && (p & 0xC) == 8) dma((p - 0x80) >> 4, v);
        }
        return;
    }
    if (p != 0x1FFE0130u) ps_unknown_io++;
}
/* copy little-endian file bytes into word-swapped RAM */
void ps_load(uint32_t a, const uint8_t *s, uint32_t n)
{ uint32_t i; a &= RAM_SIZE - 4; for (i = 0; i + 3 < n; i += 4) *(u32a *)(ps_ram + a + i) = s[i] | (uint32_t)s[i + 1] << 8 | (uint32_t)s[i + 2] << 16 | (uint32_t)s[i + 3] << 24; }
#ifdef HOT_CHECK
#include <stdio.h>
#include <stdlib.h>
void hot_bad(const char *w, uint32_t a, int line) { printf("FATAL hot.c line %d: %s %08x\n", line, w, a); fflush(stdout); abort(); }
#endif
