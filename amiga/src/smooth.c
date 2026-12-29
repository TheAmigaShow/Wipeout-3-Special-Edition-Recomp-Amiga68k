/* Pacing and in-between pictures for races.
 *
 * The race moves on by a fixed 1/25 of a second each time round its loop, whatever the machine. So:
 * - a machine that can't keep up has it think without drawing for a step or a few, and the race keeps its real speed;
 * - for more than 25 pictures a second, the drawing part of the loop is run again for moments in between two steps, with
 *   everything that moves put in between where it was and where it is. The race itself doesn't notice: its memory is put
 *   back as it was before each extra picture.
 * Pictures shown this way are up to a step behind the race, because the place to go to has to be known. */
#include "lean.h"
#include "host.h"
#include "hw.h"
#include "smooth.h"
#define RACE_LOOP 0x8012477Cu                  /* where the loop calls the end of a frame from */
#define DRAW_FROM 0x80123E38u                  /* where its drawing starts: just after the first thing that must not happen twice */
#define DRAW_TWO  0x80123E78u                  /* the same for player two */
#define BLANKS 0x8017F02Cu                     /* how many blanks the game wants each frame to last */
#define INUSE 0x8017F034u                      /* one byte for each scene buffer */
#define CURRENT 0x80175CB0u
#define SHOWN 0x8017F118u                      /* blanks since the last flip */
#define QWRITE 0x8017F11Cu                     /* the queue of things to draw and show: 8 entries of 12 bytes at QUEUE */
#define QREAD 0x8017F120u
#define QUEUE 0x8017F128u
#define CRAFT 0x801910E0u                      /* one for each craft, 0x3A4 bytes apart: byte 2 says that it has a view of its own, word 0x368 leads to the camera */
#define NCRAFT 0x80198628u
#define PLAYER 0x8019BE44u
#define RANDOM 0x80173A94u
#define SHIPS 0x801D7038u                      /* leads to the craft themselves, 0x16C bytes each: turn at 0x28 in words, four to a row, then the place */
#define SCENE 0x801D734Cu                      /* the record everything hangs off: a copy of the camera's */
#define FRAME 0x178                            /* bytes of stack the race loop has */
#define STEP ((int32_t)(CLK / 25))
#define MOST 4                                 /* pictures left out in a row at most; slower than that, and it does slow down */
void func_800EE9CC_ps1(CPUState *cpu); void func_800EEA44_ps1(CPUState *cpu); void func_801422FC_ps1(CPUState *cpu); void func_8012115C(CPUState *cpu); void func_800EDFC8(CPUState *cpu);
void func_80134DEC_ps1(CPUState *cpu); void func_801727E8_ps1(CPUState *cpu); void func_80145CE0_ps1(CPUState *cpu); void func_800F52DC_ps1(CPUState *cpu); void func_801461C4_ps1(CPUState *cpu); void func_8013D0FC_ps1(CPUState *cpu); void func_80135DD8_ps1(CPUState *cpu); void func_80134D24_ps1(CPUState *cpu);
int pace_rate = 25; uint32_t pace_frames, pace_skipped, pace_extra, pace_moment;
static int skip, inrow, on;                    /* this step gets no picture; how many in a row; racing */

/* --- 25 pictures a second, or fewer: by the blank ------------------------- */
static uint32_t due;
static void pace(int race)
{
    int32_t late, per = RW(BLANKS); if (!race || per < 1 || per > 4) { on = skip = inrow = 0; return; }
    if (!on) { on = 1; due = ps_vblanks; } else due += per; pace_frames++; late = ps_vblanks - due;
    if (late < 0) { due = ps_vblanks; late = 0; } if (late > MOST * per) due = ps_vblanks - MOST * per;
    if (late >= per && inrow < MOST) { skip = 1; inrow++; pace_skipped++; } else skip = inrow = 0;
}
int pace_racing(void) { return on; }
/* The game times each step, in blanks, and counts anything under 2 as 2. Its steps don't come evenly any more, so left to
 * itself it would gain time. Here a step is always 2. */
#define TOOK 0x80173AF8u
void func_801203F0_ps1(CPUState *cpu);
void func_801203F0(CPUState *cpu) { if (!cpu->pc && on && cpu->gpr[31] == 0x80123514u) WW(TOOK, 2); func_801203F0_ps1(cpu); }      /* called right after the timing */

/* --- pictures in between --------------------------------------------------- */
#ifdef SIM_TIME
static uint32_t now(void) { return ps_time(); }
#define CALLED (ps_irq || (int32_t)(ps_blk - ps_next) >= 0)
static void rest(void) { extern uint32_t ps_next; if ((int32_t)(ps_next - ps_blk) > 0) ps_blk = ps_next; }
#else
uint32_t host_clock(void); void host_rest(void);
static uint32_t now(void) { return host_clock(); }
#define CALLED ps_irq
static void rest(void) { host_rest(); }
#endif
static int mid, busy, again;                   /* running like this; between the start of the drawing and the end of the frame; not the first picture of this step */
static uint32_t stepno, steptime, target; static int alpha;      /* 0..4096: how far from the last step to this one */
static struct { uint32_t gpr[32], hi, lo, frame[FRAME / 4]; } at;

/* Where things are. Everything drawn hangs off records that hold a rotation (9 halfwords) and a place (3 words); the game
 * asks for each one's final matrix just before using it. The same record can be filled in and used several times. */
#define PLACES 256
typedef struct { uint32_t node; int k; int32_t v[12]; } Place;
static Place places[2][PLACES]; static int nplaces[2], cur, hint; static uint32_t when[2];
static struct { uint32_t node; int k; int32_t v[12]; } seen[PLACES]; static int nseen;
#define MARKED 256
static uint32_t marked[MARKED]; static int nmarked;
#define PLACED 32
static uint32_t placed[PLACED]; static int nplaced, placing;      /* records that were filled in with something in between already */
static void get(uint32_t a, int32_t *v) { int i; for (i = 0; i < 9; i++) v[i] = (int16_t)RH(a + i * 2); for (i = 0; i < 3; i++) v[9 + i] = RW(a + 0x14 + i * 4); }
static void put(uint32_t a, const int32_t *v) { int i; for (i = 0; i < 9; i++) WH(a + i * 2, v[i]); for (i = 0; i < 3; i++) WW(a + 0x14 + i * 4, v[9 + i]); }
static int same(const int32_t *a, const int32_t *b) { int i; for (i = 0; i < 12; i++) if (a[i] != b[i]) return 0; return 1; }
static Place *was(uint32_t node, int k)       /* the same record a step ago, or 0 */
{
    Place *o = places[!cur]; int i, n = nplaces[!cur]; for (i = 0; i < n; i++) { if (++hint >= n) hint = 0; if (o[hint].node == node && o[hint].k == k) return &o[hint]; } return 0;
}
static void is(uint32_t node, int k, const int32_t *v) { Place *p; int i; if (nplaces[cur] == PLACES) return; p = &places[cur][nplaces[cur]++]; p->node = node; p->k = k; for (i = 0; i < 12; i++) p->v[i] = v[i]; }
static int between(const Place *o, const int32_t *v, int32_t *w)
{   /* a jump (a ship put back on the track, another camera) is not a movement */
    int i; if (!o || alpha >= 4096) return 0; for (i = 9; i < 12; i++) if (v[i] - o->v[i] > 0x7FFF || v[i] - o->v[i] < -0x7FFF) return 0;
    for (i = 0; i < 12; i++) w[i] = o->v[i] + ((v[i] - o->v[i]) * alpha >> 12); return 1;
}
/* The cameras: a turn (which has no record above it) and a place. The track reads both directly, so they are changed for as
 * long as a picture takes. The backdrop goes by the angles that the turn was made from: 4096 to a circle, at 8, 10 and 12. */
static struct { uint32_t node; int32_t v[12]; } cams[4]; static int ncams; static struct { uint32_t cam; int32_t v[12]; } look[2]; static int nlooks;
static void cameras(void)
{
    int i, j, n = RH(NCRAFT), jump; int32_t w[12], d; Place *o; ncams = nlooks = 0;
    for (i = 0; i < n; i++) { uint32_t c = CRAFT + i * 0x3A4, a; if (!RB(c + 2) || nlooks == 2 || !(c = RW(c + 0x368))) continue;
        for (jump = 0, a = RW(c), j = 0; j < 2 && a; j++, a = RW(a + 0x44)) {
            cams[ncams].node = a; get(a, cams[ncams].v); if (!again) is(a, 0, cams[ncams].v); if (between(was(a, 0), cams[ncams].v, w)) put(a, w); else jump = 1; WH(a + 0x40, 1); ncams++; }
        look[nlooks].cam = c; for (j = 0; j < 12; j++) look[nlooks].v[j] = j < 3 ? (int16_t)RH(c + 8 + j * 2) : 0; if (!again) is(c, 0, look[nlooks].v);
        if (!jump && (o = was(c, 0))) for (j = 0; j < 3; j++) { d = (int32_t)((uint32_t)(look[nlooks].v[j] - o->v[j]) << 20) >> 20; WH(c + 8 + j * 2, o->v[j] + (d * alpha >> 12)); }
        nlooks++; }
}
static void cameras_back(void)
{
    int j; while (ncams) { ncams--; put(cams[ncams].node, cams[ncams].v); WH(cams[ncams].node + 0x40, 1); }
    while (nlooks) { nlooks--; for (j = 0; j < 3; j++) WH(look[nlooks].cam + 8 + j * 2, look[nlooks].v[j]); }
}
void func_80134DEC(CPUState *cpu)              /* a0 = record; gives its final matrix, worked out only if it is marked as changed */
{
    uint32_t a = cpu->gpr[4]; int32_t v[12], w[12]; int i, s;
    if (cpu->pc || !busy || !RW(a + 0x44) || a == RW(SCENE)) { func_80134DEC_ps1(cpu); return; }
    for (i = 0; i < ncams; i++) if (cams[i].node == a) { func_80134DEC_ps1(cpu); return; }
    for (i = 0; i < nplaced; i++) if (placed[i] == a) { WH(a + 0x40, 1); func_80134DEC_ps1(cpu); return; }
    get(a, v); for (s = 0; s < nseen && seen[s].node != a; s++) ;
    if (s == nseen) { if (nseen == PLACES) { func_80134DEC_ps1(cpu); return; } nseen++; seen[s].node = a; seen[s].k = 0; for (i = 0; i < 12; i++) seen[s].v[i] = v[i]; if (again) WH(a + 0x40, 1); }
    else if (!same(v, seen[s].v)) { seen[s].k++; for (i = 0; i < 12; i++) seen[s].v[i] = v[i]; }
    if (!RH(a + 0x40)) { func_80134DEC_ps1(cpu); return; }
    if (!again) is(a, seen[s].k, v);
#ifdef SMOOTH_TEST
    { extern char *getenv(const char *); extern int atoi(const char *), printf(const char *, ...); char *e = getenv("SMLIST"); if (e && ps_vblanks >= (uint32_t)atoi(e) && ps_vblanks < (uint32_t)atoi(e) + 6) { Place *q = was(a, seen[s].k); printf("%d.%d node %08x.%d parent %08x from %08x sp %08x %s place %d %d %d by %d %d %d turn %d %d (n %d seen %d)\n", (int)stepno, again, a, seen[s].k, (unsigned)RW(a + 0x44), (unsigned)cpu->gpr[31], (unsigned)RW(cpu->gpr[29] + 16), q ? "" : "NEW", v[9], v[10], v[11], q ? v[9] - q->v[9] : 0, q ? v[10] - q->v[10] : 0, q ? v[11] - q->v[11] : 0, q ? v[1] - q->v[1] : 0, q ? v[2] - q->v[2] : 0, nplaces[cur], nseen); } }
#endif
    if (!between(was(a, seen[s].k), v, w)) { func_80134DEC_ps1(cpu); return; }
    put(a, w); func_80134DEC_ps1(cpu); put(a, v);
}

static int32_t mix(int32_t a, int32_t b) { int32_t d = b - a; return d > 0x7FFF || d < -0x7FFF ? b : a + (d * alpha >> 12); }

/* Shadows and trails go straight by the craft's own turn and place. Changed for just as long as those take. */
static struct { int32_t v[12]; int moved; } craft[15]; static const uint8_t CRAFT_AT[12] = { 0x28, 0x2C, 0x30, 0x38, 0x3C, 0x40, 0x48, 0x4C, 0x50, 0x58, 0x5C, 0x60 };
static void crafts(int k)
{
    uint32_t c = RW(SHIPS); int i, j; int32_t w[12]; for (i = 0; i < 15; i++, c += 0x16C) {
        for (j = 0; j < 12; j++) craft[i].v[j] = RW(c + CRAFT_AT[j]); if (!again) is(c, k, craft[i].v);
        if ((craft[i].moved = between(was(c, k), craft[i].v, w))) for (j = 0; j < 12; j++) WW(c + CRAFT_AT[j], w[j]); }
}
static void crafts_back(void) { uint32_t c = RW(SHIPS); int i, j; for (i = 0; i < 15; i++, c += 0x16C) if (craft[i].moved) for (j = 0; j < 12; j++) WW(c + CRAFT_AT[j], craft[i].v[j]); }
void func_800F52DC(CPUState *cpu) { int go = busy && !cpu->pc; if (go) crafts(0); func_800F52DC_ps1(cpu); if (go) crafts_back(); }      /* shadows */

/* Engine and wing tip trails: rings of the craft's last few turns and places, newest first. Each step puts a new one at the
 * front and loses the last. In between, every point is on its way from the next one's place to its own. */
#define TRAILS 17
#define POINT 0x48
#define MAXPTS 8
#define NPOINTS 0x801E97F8u
static uint32_t tail[TRAILS][12], points[TRAILS][MAXPTS][12]; static uint8_t tailok[TRAILS], ptdone[TRAILS];
static uint32_t trail(int i)                   /* every craft's engine, and the player's two wing tips */
{
    uint32_t v = CRAFT + RW(PLAYER) * 0x3A4, p; if (i < 15) { p = RW(v + 0x4C); return p ? p + i * 0x1FC : 0; } return RW(v + 0x50 + (i - 15) * 4);
}
void func_80145CE0(CPUState *cpu)              /* a step for all the trails: only once for each step of the race */
{
    int i, j, n = RW(NPOINTS); uint32_t t, p; if (!busy || cpu->pc) { func_80145CE0_ps1(cpu); return; }
    if (again) { cpu->pc = cpu->gpr[31]; return; }
    for (i = 0; i < TRAILS; i++) if ((tailok[i] = n > 0 && n <= MAXPTS && (t = trail(i)) && RW(t) < (uint32_t)n)) { p = t + 4 + (RW(t) + n - 1) % n * POINT; tailok[i] = RB(p + 0x44); for (j = 0; j < 12; j++) tail[i][j] = RW(p + j / 3 * 16 + j % 3 * 4); tailok[i] = tailok[i] ? 1 : 0; }
    func_80145CE0_ps1(cpu);
}
void func_80135DD8(CPUState *cpu) { if (placing && nplaced < PLACED) placed[nplaced++] = cpu->gpr[4]; func_80135DD8_ps1(cpu); }      /* put something somewhere */
void func_801461C4(CPUState *cpu)              /* draws them */
{
    int i, j, k, n = RW(NPOINTS); uint32_t t, p; if (!busy || cpu->pc || n < 1 || n > MAXPTS) { func_801461C4_ps1(cpu); return; }
    for (i = 0; i < TRAILS; i++) { ptdone[i] = 0; if (!(t = trail(i)) || (k = RW(t)) >= n) continue;
        for (j = 0; j < n; j++, k = (k + 1) % n) { int m; p = t + 4 + k * POINT; if (!RB(p + 0x44)) break; for (m = 0; m < 12; m++) points[i][j][m] = RW(p + m / 3 * 16 + m % 3 * 4); }
        ptdone[i] = j; k = RW(t);
        for (j = 0; j < ptdone[i]; j++, k = (k + 1) % n) { const uint32_t *o = j + 1 < ptdone[i] ? points[i][j + 1] : j + 1 == n && tailok[i] ? tail[i] : 0; int m; if (!o) break; p = t + 4 + k * POINT; for (m = 0; m < 12; m++) WW(p + m / 3 * 16 + m % 3 * 4, mix(o[m], points[i][j][m])); } }
    crafts(1); placing = 1; func_801461C4_ps1(cpu); placing = 0; crafts_back();
    for (i = 0; i < TRAILS; i++) if (ptdone[i]) for (t = trail(i), k = RW(t), j = 0; j < ptdone[i]; j++, k = (k + 1) % n) { int m; p = t + 4 + k * POINT; for (m = 0; m < 12; m++) WW(p + m / 3 * 16 + m % 3 * 4, points[i][j][m]); }
}

/* what the drawing changes that has to be put back before it runs again */
#ifdef SM_FULL
static uint32_t kept[RAM_SIZE / 4]; static void keep(int back) { memcpy(back ? (void *)ps_ram : (void *)kept, back ? (void *)kept : (void *)ps_ram, RAM_SIZE); }
#else
static uint32_t kept; static void keep(int back) { if (back) WW(RANDOM, kept); else kept = RW(RANDOM); }
#endif

#ifdef SMOOTH_TEST
void smooth_pic(uint32_t step, int pass, int alpha); static int tpass;
#endif
static int plan(void)
{   /* the moment the next picture is for: how far is that from the last step to this one? */
    int32_t d = target - steptime; if (d < 0) d = 0;
#ifdef SMOOTH_TEST
    { static int same = -1; extern char *getenv(const char *); if (same < 0) same = getenv("SMSAME") != 0; alpha = same ? 4096 : tpass * 4096; } return tpass <= 1;
#endif
    if (d >= STEP) return 0; alpha = (uint32_t)d * 64 / (STEP / 64); return 1;
}
void func_80134D24(CPUState *cpu)              /* called just before the drawing, for each player: a fade, or the pad's motors */
{
    uint32_t ra = cpu->gpr[31], t; int i, gap;
    if (cpu->pc || (ra != DRAW_FROM && ra != DRAW_TWO)) { func_80134D24_ps1(cpu); return; }
    if (ra == DRAW_TWO && busy && again) { cpu->pc = ra; return; }
    func_80134D24_ps1(cpu); if (ra != DRAW_FROM || cpu->pc != ra) return;
    if (pace_rate == 25 || !on) { mid = busy = 0; nplaces[0] = nplaces[1] = 0; return; }
    t = now(); if (!mid) { steptime = target = t; stepno += 100; } else steptime += STEP;
    stepno++; pace_frames++; mid = 1; busy = again = skip = 0;
    if ((int32_t)(t - steptime) > MOST * STEP) steptime = t - MOST * STEP;
    if (pace_rate == 0 || (int32_t)(t - target) > 0) target = t;
#ifdef SMOOTH_TEST
    tpass = 0;
#endif
    if (!plan()) { if (inrow < MOST) { skip = 1; inrow++; pace_skipped++; return; } alpha = 4096; } inrow = 0; busy = 1;
    cur ^= 1; nplaces[cur] = 0; when[cur] = stepno; gap = stepno - when[!cur]; if (gap < 1 || gap > MOST + 2) nplaces[!cur] = 0;
    nseen = nplaced = 0; hint = -1;
    for (i = 0; i < 32; i++) at.gpr[i] = cpu->gpr[i]; at.hi = cpu->hi; at.lo = cpu->lo; for (i = 0; i < FRAME / 4; i++) at.frame[i] = RW(cpu->gpr[29] + i * 4); nmarked = 0; keep(0); cameras();
}
static void look_in(CPUState *cpu) { if (CALLED) { cpu->pc = 0; ps_irq_take(cpu, RACE_LOOP); } }
static int queued(void) { uint32_t i = (RW(QREAD) + 1) & 7; return i == (RW(QWRITE) & 7) ? 0 : (int16_t)RH(QUEUE + i * 12) == -1 ? 1 : 2; }      /* nothing; a flip; something to draw first */
static void flip(CPUState *cpu)
{   /* as the game's own blank routine would do it, but now */
    uint32_t g[32], per = RW(BLANKS), hi = cpu->hi, lo = cpu->lo, t0 = ps_vblanks; int i;
    WW(BLANKS, 1000); while (queued() == 2 && ps_vblanks - t0 < 50) { rest(); look_in(cpu); }
#ifndef SMOOTH_TEST
    if (pace_rate) while ((int32_t)(target - now()) > (int32_t)(CLK / 500)) { rest(); look_in(cpu); }
#endif
    if (queued() == 1) { for (i = 0; i < 32; i++) g[i] = cpu->gpr[i]; WW(SHOWN, 1000); cpu->pc = 0; cpu->gpr[31] = 0x0000FFD8u; func_800EDFC8(cpu); for (i = 0; i < 32; i++) cpu->gpr[i] = g[i]; cpu->hi = hi; cpu->lo = lo; }
    WW(BLANKS, per); cpu->pc = 0; host_show();
}
void func_800EE9CC(CPUState *cpu)              /* the end of a frame: queue it for showing, wait for the last one */
{
    int i, race = cpu->gpr[31] == RACE_LOOP; if (cpu->pc) { func_800EE9CC_ps1(cpu); return; }
    if (race && skip) {                        /* its first call and its way out, without what comes between */
        cpu->gpr[29] -= 24; WW(cpu->gpr[29] + 16, cpu->gpr[31]); cpu->gpr[31] = 0x800EEA34u; func_8012115C(cpu); if (cpu->pc != 0x800EEA34u) return;
    }
    func_800EE9CC_ps1(cpu);
    if (race && mid && !skip) pace_moment = steptime + alpha * (STEP >> 12);
    if (!race || !mid) { if (!race) mid = busy = 0; pace(race); return; }
    if (skip || cpu->pc != RACE_LOOP) return;
    cameras_back(); flip(cpu);
#ifdef SMOOTH_TEST
    smooth_pic(stepno, tpass, alpha); tpass++;
#endif
    { uint32_t t = now(); if (pace_rate) target += CLK / pace_rate; if (!pace_rate || (int32_t)(t - target) > 0) target = t; }      /* too slow for that many: as many as it can */
    if (!plan()) { busy = 0; cpu->pc = RACE_LOOP; return; }
    again = 1; pace_extra++; nseen = nplaced = 0; keep(1);
    for (i = 0; i < 32; i++) cpu->gpr[i] = at.gpr[i]; cpu->hi = at.hi; cpu->lo = at.lo; for (i = 0; i < FRAME / 4; i++) WW(cpu->gpr[29] + i * 4, at.frame[i]); for (i = 0; i < nmarked; i++) WW(marked[i], 0); cameras();
    cpu->pc = DRAW_FROM;
}
void func_800EEA44(CPUState *cpu)              /* hand a view over for drawing: one for each player */
{
    if (cpu->pc || !skip) { func_800EEA44_ps1(cpu); return; }
    WB(INUSE + (int16_t)RH(CURRENT), 0); cpu->pc = cpu->gpr[31];      /* its buffer is free again. Normally that comes once it has been drawn */
}
void func_801422FC(CPUState *cpu) { if (!cpu->pc && skip) cpu->pc = cpu->gpr[31]; else func_801422FC_ps1(cpu); }       /* build the scene */
void func_801727E8(CPUState *cpu)              /* draw a piece of scenery (a0), which is marked as drawn afterwards */
{
    if (!cpu->pc && busy && !again && cpu->gpr[31] == 0x8014251Cu && nmarked < MARKED) marked[nmarked++] = cpu->gpr[4];
    func_801727E8_ps1(cpu);
}
/* Sparks. Each one knows its own speed: a step's worth of it, so no need to remember where it was. */
#define SPARKS 0x801E1B10u                     /* how many there can be; word 3 leads to them, 0x30 bytes each: place, speed at 0x10, byte 0x2C says that it is in use */
#define MAXSPARKS 512
static int32_t spark[MAXSPARKS][3];
void func_8013D0FC(CPUState *cpu)              /* draws them */
{
    uint32_t p = RW(SPARKS + 12), q; int i, j, n = RW(SPARKS); if (n > MAXSPARKS) n = MAXSPARKS; if (!busy || cpu->pc || alpha >= 4096) n = 0;
    for (i = 0, q = p; i < n; i++, q += 0x30) if (RB(q + 0x2C)) for (j = 0; j < 3; j++) { int32_t v = RW(q + 0x10 + j * 4); spark[i][j] = RW(q + j * 4); if (v < 0x7FFF && v > -0x7FFF) WW(q + j * 4, spark[i][j] - (v * (4096 - alpha) >> 12)); }
    func_8013D0FC_ps1(cpu);
    for (i = 0, q = p; i < n; i++, q += 0x30) if (RB(q + 0x2C)) for (j = 0; j < 3; j++) WW(q + j * 4, spark[i][j]);
}

/* --- the setting, in the game's own Options, Video Setup ------------------- */
/* Its third line, Move Screen, shifts the picture on a television and does nothing here, so it becomes ours. The game draws
 * whatever text is in the line's record, 0xE8 bytes for each line, 0xED2 for each page. */
#define PAGES 0x801D1BD4u
#define PAGE 0x801757B0u
#define NEXT_RATE(r) ((r) == 25 ? 30 : (r) == 30 ? 0 : 25)
#define LAST_RATE(r) ((r) == 25 ? 0 : (r) == 30 ? 25 : 30)
int pace_chosen;                               /* it was changed here */
void o1_func_800C8458_ps1(CPUState *cpu);
void o1_func_800C8458(CPUState *cpu)           /* draws the page */
{
    static uint32_t was, last; uint32_t page = RW(PAGES) + RW(PAGE) * 0xED2, line = page + 0x1D0, now, hit; const char *t; int i;
    if (cpu->pc) { o1_func_800C8458_ps1(cpu); return; }
    now = host_pad(0); if (ps_vblanks - last > 10) was = ~0u; hit = now & ~was; was = now; last = ps_vblanks;      /* just come here: what is held down doesn't count */
    if (RH(page + 0xEC8) == 2) { if (hit & (1u << 5 | 1u << 14)) { pace_rate = NEXT_RATE(pace_rate); pace_chosen = 1; } else if (hit & 1u << 7) { pace_rate = LAST_RATE(pace_rate); pace_chosen = 1; } }
    t = pace_rate == 25 ? "FRAME RATE 25" : pace_rate == 30 ? "FRAME RATE 30" : "FRAME RATE UNCAPPED"; for (i = 0; ; i++) { WB(line + i, t[i]); if (!t[i]) break; }
    WH(line + 0xE0, RW(PAGE));                 /* X goes to the page named here: this one again */
    o1_func_800C8458_ps1(cpu);
}
