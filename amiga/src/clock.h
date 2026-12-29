/* real-time clock: shared by the Amiga program and the Linux live test */
static uint32_t tbase;
/* speed test: once racing, skip the game's own wait for the next frame */
int host_poll(uint32_t pc)
{
    static int k; if (!autotick) return 0;
    if (ps_vblanks < 2300) return 0; if (pc == 0x8015FAA4) { tbase = (ps_vblanks + 1) * (CLK / 50); return 0; }
    return ++k & 127;
}
/* Real time, looked at once per screen interrupt. How often that comes is no guide to the time: it can be 50, 60, 72...
 * whatever the system says. host_clock() gives the true time in PS1 cycles. */
uint32_t host_clock(void);
static uint32_t lasttick, tickno, per = CLK / 50, cr;       /* time of the last tick, its number, the gap before it, and how far guest time has crept since */
static uint32_t tick(void)
{
    if (vbl_ticks != tickno) { uint32_t t; tickno = vbl_ticks; t = host_clock(); per = t - lasttick; if (per > CLK / 50) per = CLK / 50; if (per < CLK / 200) per = CLK / 200; lasttick = t; cr = 0; }
    return lasttick;
}
uint32_t ps_time(void)
{
    static uint32_t top; uint32_t t; if (autotick) return tbase += 60;
    t = tick(); if (cr < per - 700) cr += 600; t += cr; if ((int32_t)(t - top) < 0) t = top; return top = t;      /* never backwards, if a tick comes early */
}
int host_behind(uint32_t nv) { if (autotick) return 1; return (int32_t)(tick() - nv) >= 0; }

/* the game has nothing to do until the next blank: let guest time run on to it while
 * something is under way, then sleep until the real one */
void host_rest(void)
{
    if (autotick) return;
    if (ps_irq && cr < per - 700) { cr += 20000; if (cr > per - 700) cr = per - 700; return; }
    REST();
}
