/* The same voices on a card with its own: an AmiGUS, which has 32 of them and 32 MB for samples. The processor
 * follows each voice (envelope, loops, end marks: the game asks about those) and passes on what has changed 50 times
 * a second. The card resamples and mixes. The CD music still goes out as a stream. The card has no reverb.
 *
 * Every 16-byte block of sound memory, 28 samples packed, has a fixed place on the card: 56 bytes at 7 times its
 * address in halfwords. It is unpacked the first time it is about to be played, and again only if the game changes it. */
#define W_INT 0x00                              /* bit 8, latched: the write queue was full, so something was lost */
#define W_DATA 0x10
#define W_ADDR 0x14
#define W_QRESET 0x18
#define W_VOICE 0x1E
#define W_CTRL 0x20                             /* 0x8000 play, 4 smooth, 2 loop, 1 = 16-bit samples */
#define W_START 0x22
#define W_LOOP 0x26
#define W_END 0x2A                              /* the last sample played */
#define W_RATE 0x2E                             /* 0x40000000 = 192 kHz */
#define W_VOL 0x32                              /* left and right */
#define W_MASTER 0x40                           /* off when the card is switched on */
#define CARD(at) ((at) * 7)
#ifdef CARD_SIM
void card_w16(int, uint32_t), card_w32(int, uint32_t); uint32_t card_r16(int);
#else
volatile uint8_t *spu_cardbase;
AINL void card_w16(int o, uint32_t v) { *(volatile uint16_t *)(spu_cardbase + o) = v; }
AINL void card_w32(int o, uint32_t v) { if (o & 3) { card_w16(o, v >> 16); card_w16(o + 2, v); } else *(volatile uint32_t *)(spu_cardbase + o) = v; }
AINL uint32_t card_r16(int o) { return *(volatile uint16_t *)(spu_cardbase + o); }
#endif
#ifdef __mc68000__
#define BE32(x) (x)
#else
#define BE32(x) ((x) << 16 | (x) >> 16)         /* the first of the two samples goes in the top half */
#endif
typedef struct { uint32_t at, end, loop, rate, vol; uint8_t live, ctrl; } CardV;
static CardV G[24]; static Voice bench; uint32_t card_sent, card_lost, card_regs, card_cut;
static void send(uint32_t at)
{   /* one block; the read after each long keeps a fast processor from overrunning the card */
    int i, tries = 3; const u32a *p = (const u32a *)(bench.buf + 3);
    have[at >> 3] = 1;                          /* first, so that a change from now on still counts */
    unpack(&bench, at);
    do {
        card_w32(W_ADDR, CARD(at)); for (i = 0; i < 14; i++) { card_w32(W_DATA, BE32(p[i])); (void)card_r16(W_INT); }
        card_sent++; if (!(card_r16(W_INT) & 0x100)) return;
        card_lost++; card_w16(W_QRESET, 0); card_w16(W_INT, 0x100);
    } while (--tries);
    have[at >> 3] = 0;
}
/* make sure that the next few blocks from at are on the card */
static void ahead(CardV *g, uint32_t at, int blocks)
{
    uint32_t was = ~0u;
    for (; blocks; blocks--) {
        if (!have[at >> 3]) { if (was == ~0u) { bench.h1 = bench.h2 = 0; if (at != g->at && at >= 8) unpack(&bench, at - 8); } send(at); was = at; } else was = ~0u;
        if (at == g->end) { if (!(g->ctrl & 2) || g->loop < g->at) return; at = g->loop; was = ~0u; } else at += 8;
    }
}
/* where the sound that starts at at ends, and what follows */
static void trace(CardV *g, uint32_t at, uint32_t rep)
{
    uint32_t f; g->at = at; g->ctrl = 5;
    for (;;) { f = ram[at] >> 8; if (f & 4) rep = at; if (f & 1 || at >= RAMH - 8) break; at += 8; }
    g->end = at; g->loop = rep & (RAMH - 8); if (f & 2 && g->loop >= g->at && g->loop <= at) g->ctrl = 7;      /* anywhere else is a new sound: see below */
}
static void card_quiet(void) { int i; for (i = 0; i < 24; i++) { card_w16(W_VOICE, i); card_w16(W_CTRL, 0); card_w32(W_VOL, 0); G[i].live = 0; G[i].vol = 0; } }
void spu_card_init(void)
{
    int i; card_w16(W_QRESET, 0); card_w16(W_INT, 0x100); for (i = 24; i < 32; i++) { card_w16(W_VOICE, i); card_w16(W_CTRL, 0); card_w32(W_VOL, 0); } card_quiet(); card_w32(W_MASTER, 0xFFFFFFFFu);
}
void spu_card_stop(void) { card_quiet(); }
static uint32_t cardvol(int32_t lev, int32_t v, int32_t m) { if (v < 0) v = -v; if (m < 0) m = -m; v = (lev * v >> 15) * m >> 14; return v > 0xFFFF ? 0xFFFF : v; }
/* in place of spu_render: the voices to the card, the music to out */
void spu_card(int16_t *out, int n, const int16_t *cd)
{
    int i, any = 0; int32_t gl = 0, gr = 0, ml, mr; uint32_t c;
    apply(); c = r_(0x1AA); ml = mlev[0]; mr = mlev[1];
    if (!(c & 0x8000)) { for (i = 0; i < 24; i++) if (G[i].live) { card_quiet(); break; } for (i = 0; i < n; i++) ((u32a *)out)[i] = 0; return; }
    for (i = 0; i < 24; i++) {
        Voice *v = &V[i]; CardV *g = &G[i]; const uint16_t *r = R + i * 8; int32_t was, lev; uint32_t x, now, pitch; int fresh;
        if (!v->on) { if (g->live) { g->live = 0; if (g->ctrl & 2) { card_w16(W_VOICE, i); card_w16(W_CTRL, 0); card_regs += 2; } } continue; }     /* a one-shot has stopped by itself */
        any++; fresh = v->fresh; v->fresh = 0; was = v->lev; now = v->cur & (RAMH - 8);
        voice(i, 0, n); lev = v->on ? fresh ? v->lev : (was + v->lev) >> 1 : fresh ? 0x7FFF : was;
        card_w16(W_VOICE, i); card_regs++;
        if (!fresh && v->on && g->live && (v->now < g->at || v->now > g->end)) { fresh = 1; now = v->now; card_cut++; }     /* it went on somewhere else */
        pitch = r[2]; if (pitch > 0x4000) pitch = 0x4000;
        if (fresh) { card_w16(W_CTRL, 0); trace(g, now, v->rep); g->live = 1; g->rate = g->vol = ~0u; card_regs++; } else now = v->now;
        if (!g->live) continue;
        x = pitch * 60211 + pitch / 5; if (x != g->rate) { card_w32(W_RATE, g->rate = x); card_regs += 2; }
        x = cardvol(lev, (int16_t)(r[0] << 1), ml) << 16 | cardvol(lev, (int16_t)(r[1] << 1), mr); if (x != g->vol) { card_w32(W_VOL, g->vol = x); card_regs += 2; }
        if (v->on || fresh) ahead(g, now, 2 + ((uint32_t)(pitch * n) >> 12) * 3 / 28);
        if (fresh) { card_w32(W_LOOP, CARD(g->ctrl & 2 ? g->loop : g->at)); card_w32(W_END, CARD(g->end + 8) - 2); card_w32(W_START, CARD(g->at)); card_w16(W_CTRL, 0x8000 | g->ctrl); card_regs += 7; }
        else if (v->on && g->ctrl & 2 && (x = v->rep & (RAMH - 8)) != g->loop && x >= g->at && x <= g->end && v->now <= g->end) { g->loop = x; card_w32(W_LOOP, CARD(x)); card_regs += 2; }
        if (!v->on && v->phase == RELEASE && (v->flags & 3) != 1) { card_w16(W_CTRL, 0); card_regs++; g->live = 0; }                     /* faded out */
    }
    spu_voices = any; if (cd && c & 1) { gl = s_(0x1B0) * ml >> 15; gr = s_(0x1B2) * mr >> 15; }
    if (gl | gr) for (i = 0; i < n; i++) { *out++ = (int16_t)*cd++ * (int16_t)gl >> 15; *out++ = (int16_t)*cd++ * (int16_t)gr >> 15; }
    else for (i = 0; i < n; i++) ((u32a *)out)[i] = 0;
}
