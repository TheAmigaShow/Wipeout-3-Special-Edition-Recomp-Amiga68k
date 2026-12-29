/* sim060: a 68060 timing model around the Musashi CPU core.
 * Dual issue, register stalls, 256-entry branch cache, two 8 KB 4-way caches with
 * 16-byte lines, copyback. sim060 ELF TABLE IMAGE.cue MHZ LINE_CYCLES SCREEN_CYCLES START END W H */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/wait.h>
static char tagn[64]; static uint32_t nt;
#include "cpu/m68k.h"
#define MEM (96u << 20)
static uint8_t *mem; static uint64_t T, tick, per, idlec, ninst, npair, imiss, dmiss, dacc_n, wb, vlongs, brs, brm, fastn, inst0; static int on, L, Vc, sect; static double mhz; static uint64_t stotal[4];
typedef struct { uint8_t size, cost, cls, kind, mem, early; uint16_t rd, wr, ea, au, pad; } Ins; static Ins *tab; static uint32_t tlo, tn; static float *cyc;
static int getenv_trace; static uint32_t fasttick = 12000000, a_ticks, a_irq, a_idle; static FILE *fh[32]; static int nfh = 1; static uint32_t shr[64]; static uint32_t f_shown, f_ticks;
static uint32_t r32(uint32_t a) { return (uint32_t)mem[a] << 24 | mem[a + 1] << 16 | mem[a + 2] << 8 | mem[a + 3]; } static void w32(uint32_t a, uint32_t v) { mem[a] = v >> 24; mem[a + 1] = v >> 16; mem[a + 2] = v >> 8; mem[a + 3] = v; }
/* --- caches */
typedef struct { uint32_t tag[128][4]; uint8_t dirty[128][4], next[128]; } Cache; static Cache ic, dc;
static int look(Cache *c, uint32_t a, int wr, int *push) { uint32_t l = a >> 4 | 0x80000000u, s = a >> 4 & 127; int i; *push = 0; for (i = 0; i < 4; i++) if (c->tag[s][i] == l) { c->dirty[s][i] |= wr; return 1; } i = c->next[s]; c->next[s] = i + 1 & 3; *push = c->dirty[s][i]; c->tag[s][i] = l; c->dirty[s][i] = wr; return 0; }
static void data(uint32_t a, int sz, int wr)
{
    int p; if (!on) return; if (a >= 0xF0000000u) return; if (a >= 0xC0000000u) { vlongs++; T += Vc; return; }
    dacc_n++; if ((a & 3) + sz > 4) T += 1; if (!look(&dc, a, wr, &p)) { dmiss++; T += L; if (p) { wb++; T += L / 2; } } if (((a + sz - 1) ^ a) >> 4 && !look(&dc, a + sz - 1, wr, &p)) { dmiss++; T += L; if (p) { wb++; T += L / 2; } }
}
/* --- simulator services */
static void die(const char *s) { fprintf(stderr, "%s (pc %x)\n", s, m68k_get_reg(0, M68K_REG_PC)); exit(3); }
static void report(void);
static void dotick(void);
static void service(uint32_t f)
{
    uint32_t a = shr[1], b = shr[2], c = shr[3], d = shr[4];
    switch (f) {
    case 1: { char n[300]; snprintf(n, 300, "%s", mem + a); fh[nfh] = fopen(n, "rb"); shr[0] = fh[nfh] ? nfh++ : 0; break; }
    case 2: fseek(fh[a], b, SEEK_SET); shr[0] = fread(mem + c, 1, d, fh[a]); break;
    case 3: fseek(fh[a], 0, SEEK_END); shr[0] = ftell(fh[a]); break;
    case 4: if (b) { if (getenv_trace) { char t[400]; char *f_ = (char *)mem + a; if (strstr(f_, "%s")) printf("%5u %s [%s] [%x]\n", nt, f_, c < MEM ? (char *)mem + c : "", d); else { snprintf(t, 400, f_, c, d, 0, 0, 0, 0, 0); printf("%5u %s\n", nt, t); } } } else printf("%s", (char *)mem + a); break; case 5: printf("%s %x\n", (char *)mem + a, b); break;
    case 6: { char *q = getenv("RUNS"); int st, live = 0; fflush(stdout);      /* RUNS="MHZ:LINE:SCREEN ...": one process each, two at a time */
        fprintf(stderr, "race reached\n"); if (q) { char *w = strtok(strdup(q), " "); for (; w; w = strtok(0, " ")) { if (live == 2) { wait(&st); live--; } if (!fork()) { sscanf(w, "%lf:%d:%d", &mhz, &L, &Vc); per = mhz * 1e6 / 50; sprintf(tagn, "%s", w); { int k; for (k = 1; k < nfh; k++) { char p[64], n[300]; long at; sprintf(p, "/proc/self/fd/%d", fileno(fh[k])); st = readlink(p, n, 299); n[st] = 0; fh[k] = fopen(n, "rb"); } } goto go; } live++; } while (live--) wait(&st); exit(0); } }
    go: on = 1; T = 0; tick = per; idlec = 0; fprintf(stderr, "race reached after %.1f thousand million instructions\n", fastn / 1e9); break;
    case 7: f_shown = a; f_ticks = b; if (on) report(); exit(0);
    case 9: if (on) { if (tick > T) { idlec += tick - T; T = tick; } } else dotick(); break;
    case 8: { static uint64_t t0; stotal[sect] += T - t0; t0 = T; sect = a; break; } }
}
/* --- memory */
unsigned int m68k_read_memory_8(unsigned int a) { if (a < MEM) { data(a, 1, 0); return mem[a]; } die("bad read"); return 0; }
unsigned int m68k_read_memory_16(unsigned int a) { if (a < MEM) { data(a, 2, 0); return mem[a] << 8 | mem[a + 1]; } die("bad read"); return 0; }
unsigned int m68k_read_memory_32(unsigned int a) { if (a < MEM) { data(a, 4, 0); return r32(a); } if (a >= 0xF0000000u && a < 0xF0000100u) return shr[(a & 255) >> 2]; die("bad read"); return 0; }
void m68k_write_memory_8(unsigned int a, unsigned int v) { if (a < MEM) { data(a, 1, 1); mem[a] = v; } else if (a >= 0xC0000000u) data(a, 1, 1); else die("bad write"); }
static uint32_t watch; static void hit(uint32_t a, uint32_t v, int z) { fprintf(stderr, "W %u %x = %x size %d pc %x\n", nt, a - watch, v, z, m68k_get_reg(0, M68K_REG_PC)); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { if (watch && (a & ~7u) == (watch & ~7u)) hit(a, v, 2); if (a < MEM) { data(a, 2, 1); mem[a] = v >> 8; mem[a + 1] = v; } else if (a >= 0xC0000000u) data(a, 2, 1); else die("bad write"); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { if (watch && (a & ~7u) == (watch & ~7u)) hit(a, v, 4); if (a < MEM) { data(a, 4, 1); w32(a, v); } else if (a >= 0xF0000000u) { if (a == 0xF0000000u) service(v); else shr[(a & 255) >> 2] = v; } else if (a >= 0xC0000000u) data(a, 4, 1); else die("bad write"); }
unsigned int m68k_read_immediate_16(unsigned int a) { return mem[a] << 8 | mem[a + 1]; } unsigned int m68k_read_immediate_32(unsigned int a) { return r32(a); }
unsigned int m68k_read_pcrelative_8(unsigned int a) { return m68k_read_memory_8(a); } unsigned int m68k_read_pcrelative_16(unsigned int a) { return m68k_read_memory_16(a); } unsigned int m68k_read_pcrelative_32(unsigned int a) { return m68k_read_memory_32(a); }
unsigned int m68k_read_disassembler_8(unsigned int a) { return mem[a]; } unsigned int m68k_read_disassembler_16(unsigned int a) { return mem[a] << 8 | mem[a + 1]; } unsigned int m68k_read_disassembler_32(unsigned int a) { return r32(a); }
/* --- each instruction */
static uint32_t fnw; static char **fn; static uint32_t sym(const char *elf, const char *n); static const char *elfn; static uint32_t a_sw, a_exc, a_mout, a_done, sym_istat; static void shot(int k); static int shots;
static void dotick(void) { nt++; if (getenv_trace && nt % 25 == 0) { static uint32_t a[4]; if (!a[0]) { a[0] = sym(elfn, "cd_reads"); a[1] = sym(elfn, "mdec_blocks"); a[2] = sym(elfn, "ps_vblanks"); a[3] = sym(elfn, "cd_cmds"); } printf("tick %u: sectors %u movie blocks %u vblanks %u; commands", nt, r32(a[0]), r32(a[1]), r32(a[2])); { int i; for (i = 0; i < 32; i++) if (r32(a[3] + i * 4)) printf(" %02x=%u", i, r32(a[3] + i * 4)); } printf(" pc %x\n", m68k_get_reg(0, M68K_REG_PC)); if (nt >= 200 && nt % 50 == 0) { static const char *v[] = { "ps_istat", "ps_imask", "ps_sr", "ps_irq", "pend_n", "mbp", "mbn", "pos", "end", "got", "want", "nq", "ifl", "ien", "reading", "next_sec", "vbl_ticks", "next_vb" }; int k; uint32_t io = sym(elfn, "io"); printf("   "); for (k = 0; k < 18; k++) printf(" %s=%x", v[k], r32(sym(elfn, v[k]))); { uint32_t c = sym(elfn, "cpu"), ram = sym(elfn, "ps_ram"), sp = r32(c + 29 * 4); int q, n = 0; printf(" VSYNC count %d target %d v0..a3 %x %x %x %x", r32(ram + 0x17B0FC), r32(c + 16), r32(c + 8), r32(c + 12), r32(c + 20), r32(c + 24)); printf(" ra=%x sp=%x stack:", r32(c + 31 * 4), sp); for (q = 0; q < 200 && n < 14; q++) { uint32_t w = r32(ram + (sp + q * 4 & 0x1FFFFC)); if (w >= 0x800B0000 && w < 0x80175000 && !(w & 3)) { printf(" %x", w); n++; } } } printf(" DICR=%x C0=%x C1=%x C3=%x\n", r32(io + 0xF4), r32(io + 0x88), r32(io + 0x98), r32(io + 0xB8)); } } if (shots && nt % shots == 0) shot(nt); w32(a_ticks, r32(a_ticks) + 1); w32(a_irq, 1); }
void ihook(unsigned int pc)
{
    static const Ins *p; static uint32_t ppc, lastline; static int half, idle; static uint64_t ready[16], t0, fetch; static struct { uint32_t tag; uint8_t c; } bc[64][4]; const Ins *i; int j, pr, stall = 0, paired = 0;
    if (getenv_trace && ninst + fastn > 0 && (ninst + fastn) % 100003 == 0) fprintf(stderr, "PC %x %u\n", pc, nt);
    if (getenv_trace && nt > 200 && (pc == a_sw || pc == a_exc || pc == a_mout || pc == a_done)) { uint32_t sp = m68k_get_reg(0, M68K_REG_A7), a = r32(sp + 4), v = r32(sp + 8); if (pc == a_exc) printf("  %u exception istat %x\n", nt, r32(sym_istat)); else if (pc == a_done) printf("  %u dma done %u\n", nt, a); else if (pc == a_mout) printf("  %u mdec out to %x, %u words\n", nt, a, v); else { a &= 0x1FFFFFFF; if ((a >= 0x1F801080 && a < 0x1F8010A0) || (a >= 0x1F8010F0 && a < 0x1F8010F8) || (a >= 0x1F801820 && a < 0x1F801828)) printf("  %u write %x = %x size %u\n", nt, a & 0xFFF, v, r32(sp + 12)); } }
    if (fnw && nt >= fnw && nt < fnw + 6 && pc - tlo < tn * 2 && fn[(pc - tlo) >> 1]) { static int k; if (k++ < 400) fprintf(stderr, "FN %u %s\n", nt, fn[(pc - tlo) >> 1]); }
    if (!on) { fastn++; if (fastn % fasttick == 0) { dotick(); } p = 0; return; }
    if (pc - tlo >= tn * 2) die("outside the program"); i = &tab[(pc - tlo) >> 1];
    if (p && p->kind) {     /* how did the branch before this one go? */
        int taken = pc != ppc + p->size, s = ppc >> 2 & 63, w, hit = -1; brs++;
        for (w = 0; w < 4; w++) if (bc[s][w].tag == ppc) hit = w;
        if (p->kind == 5) T += 7 - 1; else if (p->kind == 4) T += 5 - 1;
        else { int pt = hit >= 0 && bc[s][hit].c >= 2; if (pt != taken) { brm++; T += p->kind == 1 ? 7 - 1 : p->kind == 6 ? 7 : 3 - 1; } else if (taken && p->kind != 3 && !half) { if (p->kind != 6) T -= T > t0; }      /* predicted and taken: folded away */
            if (hit < 0) { if (taken) { static int n; hit = n++ & 3; bc[s][hit].tag = ppc; bc[s][hit].c = 2; } } else if (taken) { if (bc[s][hit].c < 3) bc[s][hit].c++; } else if (bc[s][hit].c) bc[s][hit].c--; }
        half = 0; if (T - t0 > 4) fetch = 1;
    }
    if (p) cyc[(ppc - tlo) >> 1] += T - t0; t0 = T; ninst++;
    /* fetching */
    for (j = pc >> 4; j <= (int)((pc + i->size - 1) >> 4); j++) if ((uint32_t)j != lastline) { lastline = j; if (!look(&ic, (uint32_t)j << 4, 0, &pr)) { imiss++; T += L; } }
    { static uint64_t fq; if (fq + 96 < T * 4) fq = T * 4 - 96; if (fetch) { fq = T * 4; fetch = 0; } fq += i->size; if (fq > T * 4 + 3) T = fq / 4; }      /* four bytes a cycle, up to 96 waiting */
    /* issue: beside the one before, if the rules allow */
    if (half && i->cls == 0 && i->cost == 1 && !(p->mem && i->mem) && !(p->wr & i->ea) && !(p->wr & i->wr) && (!(p->wr & i->rd) || (p->early & 2))) { paired = 1; npair++; half = 0; }
    { uint64_t need = 0; uint32_t e = i->ea; for (j = 0; e; j++, e >>= 1) if (e & 1 && ready[j] > need) need = ready[j]; if (need > T) { stall = need - T; if (paired) { paired = 0; npair--; } T += stall; } }
    if (!paired) { T += i->cost; half = i->cls != 1 && !i->kind && i->cost == 1; }
    { uint32_t w = i->wr & ~i->au; for (j = 0; w; j++, w >>= 1) if (w & 1) ready[j] = T + (i->early & 1 ? 0 : 3); }
    p = i; ppc = pc;
    if (T >= tick) { tick += per; dotick(); T += 200; }
}
static uint32_t a_vram; static void shot(int k) { char n[60]; FILE *f; int i; sprintf(n, "/tmp/m060_%05d.ppm", k); f = fopen(n, "wb"); fprintf(f, "P6 1024 512 255\n"); for (i = 0; i < 524288; i++) { int v = mem[a_vram + i * 2] << 8 | mem[a_vram + i * 2 + 1]; fputc((v & 31) << 3, f); fputc((v >> 5 & 31) << 3, f); fputc((v >> 10 & 31) << 3, f); } fclose(f); }
static void report(void)
{
    double fr = per * (double)f_ticks, sec = f_ticks / 50.0, busy = fr - idlec; FILE *f; stotal[sect] += 0;
    printf("RESULT %g MHz line %d screen %d: %u frames in %.2f s = %.2f a second; busy %.1f%%; ms of work per frame %.1f\n", mhz, L, Vc, f_shown, sec, f_shown / sec, 100 * busy / fr, busy / f_shown / mhz / 1000);
    printf("per frame: %.2f M instructions, %.2f M cycles busy, %.2f instructions a cycle; %.0f%% issued as second of a pair\n", ninst / 1e6 / f_shown, busy / 1e6 / f_shown, ninst / busy, 100.0 * npair / ninst);
    printf("per frame: instruction cache misses %.1f k, data misses %.1f k of %.0f k, write-backs %.1f k, screen longwords %.1f k, branches %.0f k with %.1f%% mispredicted\n", imiss / 1e3 / f_shown, dmiss / 1e3 / f_shown, dacc_n / 1e3 / f_shown, wb / 1e3 / f_shown, vlongs / 1e3 / f_shown, brs / 1e3 / f_shown, 100.0 * brm / brs);
    printf("where: waiting for memory %.0f%%, sound %.1f%%, screen copy %.1f%% of busy time\n", 100.0 * (imiss + dmiss + wb * .5) * L / busy, 100.0 * stotal[1] / busy, 100.0 * stotal[2] / busy); fflush(stdout);
    { char n[99]; sprintf(n, "/tmp/m060_%s.cyc", tagn[0] ? tagn : "one"); f = fopen(n, "wb"); } fwrite(cyc, 4, tn, f); fclose(f);
}
static uint32_t sym(const char *elf, const char *n) { char c[400], b[200]; FILE *f; uint32_t v = 0; snprintf(c, 400, "m68k-linux-gnu-nm %s | grep ' %s$' | tail -1", elf, n); f = popen(c, "r"); if (fgets(b, 200, f)) v = strtoul(b, 0, 16); pclose(f); if (!v) { fprintf(stderr, "no %s\n", n); exit(2); } return v; }
int main(int ac, char **av)
{
    elfn = av[1];
    FILE *f = fopen(av[1], "rb"); static uint8_t e[20000000]; long n = fread(e, 1, sizeof e, f); int i; uint32_t h[3]; (void)n; mem = calloc(1, MEM + 16);
#define E32(o) ((uint32_t)e[o] << 24 | e[(o) + 1] << 16 | e[(o) + 2] << 8 | e[(o) + 3])
#define E16(o) (e[o] << 8 | e[(o) + 1])
    for (i = 0; i < E16(44); i++) { uint32_t p = E32(28) + i * 32; if (E32(p) == 1) memcpy(mem + E32(p + 8), e + E32(p + 4), E32(p + 16)); }
    f = fopen(av[2], "rb"); if (fread(h, 4, 3, f) != 3) return 2; tlo = h[0]; tn = h[1]; tab = malloc(tn * 16); if (fread(tab, 16, tn, f) != tn) return 2; fclose(f); cyc = calloc(tn, 4);
    mhz = atof(av[4]); per = mhz * 1e6 / 50; L = atoi(av[5]); Vc = atoi(av[6]); for (i = 0; i < 4; i++) shr[8 + i] = atoi(av[7 + i]);
    { char s[192] = { 0 }; strncpy(s, av[3], 191); for (i = 0; i < 48; i++) shr[16 + i] = (uint32_t)(uint8_t)s[i * 4] << 24 | (uint8_t)s[i * 4 + 1] << 16 | (uint8_t)s[i * 4 + 2] << 8 | (uint8_t)s[i * 4 + 3]; memcpy(mem + 0x1000, s, 192); }
    a_ticks = sym(av[1], "vbl_ticks"); a_irq = sym(av[1], "ps_irq"); a_vram = sym(av[1], "vram"); if (getenv("WATCH")) watch = sym(av[1], "ps_ram") + strtoul(getenv("WATCH"), 0, 16); if (getenv("FNW")) { char c[300], b[200], nm[100]; uint32_t a; FILE *p; fnw = atoi(getenv("FNW")); fn = calloc(tn, 8); sprintf(c, "m68k-linux-gnu-nm %s | grep -i ' t .*func_'", av[1]); p = popen(c, "r"); while (fgets(b, 200, p)) if (sscanf(b, "%x %*c %99s", &a, nm) == 2 && a - tlo < tn * 2) fn[(a - tlo) >> 1] = strdup(nm); pclose(p); } a_sw = sym(av[1], "ps_slow_w"); a_exc = sym(av[1], "ps_exception"); a_mout = sym(av[1], "mdec_out"); a_done = sym(av[1], "ps_dma_done"); sym_istat = sym(av[1], "ps_istat"); getenv_trace = getenv("TRACE") != 0; if (getenv("FAST")) fasttick = atoi(getenv("FAST")); if (getenv("SHOTS")) shots = atoi(getenv("SHOTS"));
    w32(0, MEM - 256); w32(4, E32(24)); m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68040); m68k_pulse_reset(); for (;;) m68k_execute(1000000);
}
