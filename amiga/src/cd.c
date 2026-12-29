/* CD controller: enough of the real protocol for Sony's libcd. Sector data comes
 * from host_sector(); without a disc image the drive still answers commands. */
#include "hw.h"
#include "host.h"
#include "disc.h"
static uint8_t par[16], rsp[16], ien = 0x1F, ifl, stat = 2, mode, filt[2], raw[2352] __attribute__((aligned(4))), sec[2352] __attribute__((aligned(4))); static int npar, nrsp, rrsp, idx;
static uint32_t lba, rlba, dpos, dlen, nsect; static int reading, have, fresh, held; static uint32_t heldat; uint32_t cd_reads, cd_cmds[32], cd_missing;
typedef struct { uint32_t at; uint8_t irq, n, r[16]; } Ev; static Ev q[8]; static int nq; static uint32_t next_sec;
static uint32_t bcd(uint32_t v) { return v / 10 << 4 | v % 10; } static uint32_t unb(uint32_t v) { return (v >> 4) * 10 + (v & 15); }
static void post(uint32_t delay, int irq, int n, const uint8_t *r)
{   /* in the order they fall due, which is not always the order of asking: a seek takes longer than the command after it */
    uint32_t at = ps_time() + delay; int i, k; if (nq == 8) return; for (k = nq++; k > 0 && (int32_t)(q[k - 1].at - at) > 0; k--) q[k] = q[k - 1];
    q[k].at = at; q[k].irq = irq; q[k].n = n; for (i = 0; i < n; i++) q[k].r[i] = r[i];
}
/* the drive has been given something else to do: "finished" never comes for the last thing */
static void drop(void) { int i, k; for (i = k = 0; i < nq; i++) if (q[i].irq != 2) q[k++] = q[i]; nq = k; }
/* playing music: where the drive is, in sectors, going by the game's clock */
static int playing; static uint32_t play0, playvb; static uint8_t mixp[4] = { 0x80, 0, 0, 0x80 };
static uint32_t where(void) { return playing ? play0 + (ps_vblanks - playvb) * 3 / 2 : rlba; }
static void halt(void) { held = 0; if (playing) { rlba = where(); playing = 0; music_stop(); } xa_stop(); }
static uint32_t period(void) { return CLK / (mode & 0x80 ? 150 : 75); }
static void cmd(uint8_t c)
{
    uint8_t s = stat, r[16]; int two = 0; uint32_t slow = CLK / 50; if (c < 32) cd_cmds[c]++;
    r[0] = s; if (c == 3 || (c >= 6 && c <= 10) || c == 0x15 || c == 0x16 || c == 0x1B) drop();
    switch (c) {
    case 0x01: break;
    case 0x02: lba = (unb(par[0]) * 60 + unb(par[1])) * 75 + unb(par[2]) - 150; break;
    case 0x03: { uint32_t t = npar ? unb(par[0]) : 0; if (t > 0 && (int)t <= ntrk) lba = trk[t].lba; reading = 0; xa_stop(); if (lba >= trk[ntrk].end) lba = trk[ntrk].lba; stat = 0x82; r[0] = stat; play0 = lba; playvb = ps_vblanks; playing = 1; music_play(lba); break; }
    case 0x06: case 0x1B: halt(); rlba = lba; reading = 1; stat = 0x22; r[0] = stat; next_sec = ps_time() + period() * 2; break;
    case 0x07: case 0x08: halt(); stat = c == 7 ? 2 : 0; reading = 0; two = 1; break;
    case 0x09: halt(); lba = rlba; reading = 0; stat = 2; two = 1; break;
    case 0x0A: halt(); cd_quiet = 0; mode = 0; reading = 0; stat = 2; two = 1; break;
    case 0x0B: case 0x0C: cd_quiet = c == 0x0B; break;
    case 0x0D: filt[0] = par[0]; filt[1] = par[1]; break;
    case 0x0E: mode = par[0]; break;
    case 0x0F: r[1] = mode; r[2] = 0; r[3] = filt[0]; r[4] = filt[1]; post(50000, 3, 5, r); npar = 0; return;
    case 0x10: { int i; for (i = 0; i < 8; i++) r[i] = raw[12 + i]; post(50000, 3, 8, r); npar = 0; return; }
    case 0x11: { uint32_t w = where(), a = w + 150, t = ntrk, o; while (t > 1 && w < trk[t].pre) t--; o = w < trk[t].lba ? trk[t].lba - w : w - trk[t].lba; r[0] = bcd(t); r[1] = w >= trk[t].lba; r[2] = bcd(o / 4500); r[3] = bcd(o / 75 % 60); r[4] = bcd(o % 75); r[5] = bcd(a / 4500); r[6] = bcd(a / 75 % 60); r[7] = bcd(a % 75); post(50000, 3, 8, r); npar = 0; return; }
    case 0x13: r[1] = 1; r[2] = bcd(ntrk); post(50000, 3, 3, r); npar = 0; return;
    case 0x14: { uint32_t t = unb(par[0]), a; if ((int)t > ntrk) { r[1] = 0x10; post(50000, 5, 2, r); npar = 0; return; } a = (t ? trk[t].lba : trk[ntrk].end) + 150; r[1] = bcd(a / 4500); r[2] = bcd(a / 75 % 60); post(50000, 3, 3, r); npar = 0; return; }
    case 0x15: case 0x16: halt(); rlba = lba; reading = 0; stat = 2; two = 1; break;
    case 0x19: r[0] = 0x94; r[1] = 9; r[2] = 0x19; r[3] = 0xC0; post(50000, 3, 4, r); npar = 0; return;
    case 0x1A: { static const uint8_t id[8] = { 2, 0, 0x20, 0, 'S', 'C', 'E', 'E' }; post(50000, 3, 1, r); post(100000, 2, 8, id); npar = 0; return; }
    case 0x1E: two = 1; break;
    default: host_log("CD command %02x not done\n", c); r[1] = 0x40; post(50000, 5, 2, r); npar = 0; return;
    }
    post(50000, 3, 1, r); if (two) { r[0] = stat; post(slow, 2, 1, r); } npar = 0;
}
/* A sector that is due waits here until the game can take it: the last one acknowledged
 * and its interrupt handler finished. A real drive would overwrite it, but a real drive
 * never has 20 ms of clock arrive at once. Command replies overtake it. */
void cd_events(uint32_t now)
{
    while (reading && !held && (int32_t)(now - next_sec) >= 0) {
        int i; next_sec += period(); if ((int32_t)(now - next_sec) > (int32_t)(period() * 16)) next_sec = now - period() * 16;
        have = host_sector(rlba, raw); if (!have) { for (i = 0; i < 2352; i++) raw[i] = 0; if (!cd_missing++) host_log("CD: game asked for sector %u, no disc image yet\n", rlba); } cd_reads++; rlba++; nsect++;
        if ((raw[18] & 0x44) == 0x44 && (mode & 0x48)) { if ((mode & 0x40) && (!(mode & 8) || (raw[16] == filt[0] && raw[17] == filt[1]))) xa_sector(raw); }      /* movie sound goes straight to the speakers */
        else { held = 1; heldat = now; }
    }
    if (ifl) return;
    if (nq && (int32_t)(now - q[0].at) >= 0) { int i; for (i = 0; i < q[0].n; i++) rsp[i] = q[0].r[i]; nrsp = q[0].n; rrsp = 0; ifl = q[0].irq; for (i = 1; i < nq; i++) q[i - 1] = q[i]; nq--; if (ifl & ien) ps_istat |= 4; }
    else if (held && ((ps_sr & 1) || now - heldat > CLK / 25)) { int i; rsp[0] = stat; nrsp = 1; rrsp = 0; ifl = 1; held = 0; fresh = 1; dpos = dlen = 0; for (i = 0; i < 2352 / 4; i++) ((u32a *)sec)[i] = ((u32a *)raw)[i]; if (ien & 1) ps_istat |= 4; }
}
int cd_next(uint32_t *w)
{
    int y = 0; if (reading && !held) { *w = next_sec; y = 1; } if (held && !ifl) { *w = heldat; y = 1; }
    if (nq && !ifl && (!y || (int32_t)(q[0].at - *w) < 0)) { *w = q[0].at; y = 1; } return y;
}
uint32_t cd_r(int reg)
{
    switch (reg) {
    case 0: ps_events(); return idx | (npar == 0) << 3 | (npar < 16) << 4 | (rrsp < nrsp) << 5 | (dpos < dlen) << 6;
    case 1: return rrsp < nrsp ? rsp[rrsp++] : 0;
    case 2: return dpos < dlen ? sec[dpos++] : 0;
    } 
    ps_events(); return (idx & 1 ? ifl : ien) | 0xE0;
}
void cd_w(int reg, uint32_t v)
{
    if (reg == 0) { idx = v & 3; return; }
    switch (reg << 4 | idx) {
    case 0x10: cmd(v); break;
    case 0x20: if (npar < 16) par[npar++] = v; break;
    case 0x21: ien = v & 0x1F; break;
    case 0x30: if (v & 0x80) { if (!fresh) break; fresh = 0; dpos = mode & 0x20 ? 12 : 24; dlen = dpos + (mode & 0x20 ? 2340 : 2048); } else { dpos = dlen = 0; fresh = 1; } break;
    case 0x22: mixp[0] = v; break; case 0x32: mixp[1] = v; break; case 0x13: mixp[3] = v; break; case 0x23: mixp[2] = v; break;
    case 0x33: if (v & 0x20) { int i; for (i = 0; i < 4; i++) cd_mix[i] = mixp[i]; } break;
    case 0x31: ifl &= ~(v & 0x1F); if (v & 0x40) npar = 0; break;
    }
    PS_KICK();
}
void cd_dma(uint32_t a, uint32_t n) { while (n--) { uint32_t w = 0; int k; for (k = 0; k < 32; k += 8) w |= (uint32_t)(dpos < dlen ? sec[dpos++] : 0) << k; RAMW(a) = w; a += 4; } }
