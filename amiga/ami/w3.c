/* WipEout 3 SE for fast Amigas with RTG: screen, input, clock and disc files. */
#include "amiga.h"
#include "minilib.h"
#include "hw.h"
#include "gpu.h"
#include "host.h"
#include "disc.h"
#include "spu.h"
#define sprintf_(b, ...) snprintf_(b, sizeof(b), __VA_ARGS__)
extern void *__wbmsg; extern void run_on_stack(void *s, void (*fn)(void)), leave_stack(void), vbl_server(void);
static struct Screen *scr; static struct Window *win; static struct BitMap *vbm; static int use_p96, fmt, vbl_on; static UWORD *blank;
static UWORD conv[65536], nconv[65536]; static long sw, sh, ax, ay, aw, ah; static UWORD xmap[2048]; static int mapw = -1, direct; static ULONG line[1024]; extern void blit_512_640_2(const UWORD *, ULONG *, ULONG *, const UWORD *), blit_512_640(const UWORD *, UWORD *, const UWORD *), blit_copy(const ULONG *, ULONG *, long), blit_plain(const UWORD *, ULONG *, const UWORD *, long), blit_double(const UWORD *, ULONG *, const UWORD *, long); static char shown[80];
volatile ULONG vbl_ticks; static int autotick, testvb, smooth_off; static struct Interrupt vbl_int; static char msg[160]; static int rc;
extern int sound_start(void); extern void sound_stop(void), sound_fill(int16_t *); extern int card_none, card_failed; extern ULONG snd_late; extern int want_card; extern const char *card_says; extern uint32_t card_lost; static int sound; static char cuename[108];
static struct ScreenBuffer *sb[2]; static struct MsgPort *safe; static int back, waiting, clean[2];
static CPUState cpu; static ULONG t_ds, f_ds; static ULONG joy, keys;

void *host_alloc(unsigned long n) { void *p; Forbid(); p = xalloc(n, 0); Permit(); return p; }
void host_log(const char *f, ...) { (void)f; }
static ULONG t_end; static ULONG ds(void);
static uint32_t w_clock, w_screen, w_from, w_to, w_last, w_long;      /* time spent asleep: until the next blank, and for the screen; and when the count began and ended */
static uint32_t now_(void);
static void stop(const char *m, uint32_t v) { if (m) { sprintf_(msg, "%s (%08lx)\n", m, (unsigned long)v); rc = 20; } t_end = ds(); w_to = now_(); leave_stack(); }
void host_fatal(const char *m, uint32_t v) { stop(m, v); }
static ULONG ds(void) { static LONG d[3]; DateStamp(d); return d[0] * 4320000UL + d[1] * 3000UL + d[2]; }

/* --- clock: 50 guest blanks per second whatever the Amiga's own rate ----- */
struct Task *vbl_task; ULONG vbl_sig; static BYTE vbl_bit = -1;
uint32_t host_clock(void); 
#define REST() do { uint32_t t_ = host_clock(); Wait(vbl_sig); w_clock += host_clock() - t_; } while (0)
#include "clock.h"
/* the E clock runs at 709 or 716 kHz and says which; turned into PS1 cycles here, with whole parts and fractions apart to stay in 32 bits */
static struct timerequest_ { struct Message m; struct Device *dev; struct Unit *unit; UWORD cmd; UBYTE flags; BYTE err; ULONG sec, mic; } treq; static ULONG tick_first;
uint32_t host_clock(void)
{
    extern uint32_t ps_vblanks; if (autotick) return ps_vblanks * (CLK / 50);
    static ULONG last, f0, whole, frac; static uint32_t acc; ULONG v[2], f = ReadEClock(v), e = v[1] - last; last = v[1];
    if (f != f0) { ULONG r = CLK % f, i; f0 = f; whole = CLK / f; for (frac = i = 0; i < 16; i++) { r <<= 1; frac <<= 1; if (r >= f) { r -= f; frac |= 1; } } return acc; }      /* first time */
    return acc += e * whole + ((e >> 16) * frac) + ((e & 0xFFFF) * frac >> 16);
}

static uint32_t now_(void) { return TimerBase ? host_clock() : 0; }
int host_sector(uint32_t l, uint8_t *r) { return disc_raw(l, r); }

/* --- screen ----------------------------------------------------------------- */
static void mkconv(int f)
{   /* f: P96 RGBFTYPE; VRAM pixels are xBBBBBGGGGGRRRRR */
    ULONG i; direct = f == 10 || f == 4; gpu_bytes(f == 4);      /* R5G6B5: pictures drawn in HIGH are in that format already */
    for (i = 0; i < 65536; i++) {
        ULONG r = i & 31, g = i >> 5 & 31, b = i >> 10 & 31, g6 = g << 1 | g >> 4, v;
        switch (f) { case 4: case 10: v = r << 11 | g6 << 5 | b; break; case 5: case 11: v = r << 10 | g << 5 | b; break; case 12: case 15: v = b << 11 | g6 << 5 | r; break; default: v = b << 10 | g << 5 | r; }
        if (f < 10 || f == 12 || f == 13) v = (v >> 8 | v << 8) & 0xFFFF;                  /* the "PC" formats are byte-swapped */
        conv[i ^ 0x8000] = v;
    }
    if (!direct) for (i = 0; i < 65536; i++) nconv[i ^ 0x8000] = conv[gpu_ps1(i) ^ 0x8000];      /* for the other formats, by way of a table */
}
static int want, tall, colours;                                /* 0 = 640x480 scaled, 1 = WIDE (512 across, as the game draws), 2 = LOW (320x256), 3 = HIGH (gpu_hw x gpu_hh, drawn at that size) */
/* Two bytes a pixel, always: true 16-bit (5-6-5) if the card has it at this size, else 15-bit. The game's own
 * colours are 15-bit, so nothing is lost. A mode that turns out to be anything else is refused. */
#define F16 (1UL << 4 | 1UL << 10 | 1UL << 12 | 1UL << 15)
#define F15 (1UL << 5 | 1UL << 11 | 1UL << 13 | 1UL << 14)
static const UBYTE cgx_fmt[9] = { 0, 11, 14, 5, 13, 10, 15, 4, 12 };     /* CyberGraphX PIXFMT as a P96 RGBFTYPE; 14 and 15 are its two that P96 has no name for */
static ULONG find_mode(long *w, long *h)
{
    ULONG id; long mw = *w, mh = *h, f; int k;
    for (k = 0; k < 2; k++) {
        ULONG ok = k ? F15 : F16;
        if (P96Base) { struct TagItem t[] = { { P96BIDTAG_NominalWidth, mw }, { P96BIDTAG_NominalHeight, mh }, { P96BIDTAG_Depth, 16 - k }, { P96BIDTAG_FormatsAllowed, ok & 0x3FFF }, { TAG_DONE, 0 } };
            id = p96BestModeIDTagList(t); if (id != INVALID_ID) { f = p96GetModeIDAttr(id, P96IDA_RGBFORMAT); if (f >= 0 && f < 14 && ok >> f & 1) { use_p96 = 1; colours = 16 - k; *w = p96GetModeIDAttr(id, P96IDA_WIDTH); *h = p96GetModeIDAttr(id, P96IDA_HEIGHT); return id; } } }
        if (CyberGfxBase) { struct TagItem t[] = { { CYBRBIDTG_NominalWidth, mw }, { CYBRBIDTG_NominalHeight, mh }, { CYBRBIDTG_Depth, 16 - k }, { TAG_DONE, 0 } };
            id = BestCModeIDTagList(t); if (id != INVALID_ID) { f = GetCyberIDAttr(CYBRIDATTR_PIXFMT, id); if (f > 0 && f < 9 && ok >> cgx_fmt[f] & 1) { use_p96 = 0; colours = 16 - k; *w = GetCyberIDAttr(CYBRIDATTR_WIDTH, id); *h = GetCyberIDAttr(CYBRIDATTR_HEIGHT, id); return id; } } }
    }
    return INVALID_ID;
}
#include "ham8.h"
#include "aga.h"
static int open_screen(void)
{
    ULONG id = INVALID_ID; long w = 640, h = 480;
    GfxBase = OpenLibrary("graphics.library", 39); IntuitionBase = OpenLibrary("intuition.library", 39); if (!GfxBase || !IntuitionBase) { sprintf_(msg, "Needs Kickstart 3.0 or later\n"); return 0; }
    blank = AllocMem(16, MEMF_CHIP | MEMF_CLEAR); if (want == 4) { if (!open_aga()) return 0; w = AW; h = 200; goto window; }
    P96Base = OpenLibrary("Picasso96API.library", 2);
    CyberGfxBase = P96Base ? 0 : OpenLibrary("cybergraphics.library", 40);
    if (want == 3) {       /* that very size, or else 640x480 */
        for (;;) { w = gpu_hw; h = gpu_hh; id = find_mode(&w, &h); if (id != INVALID_ID && w == gpu_hw && h >= gpu_hh && h <= gpu_hh + 40) break; id = INVALID_ID; if (gpu_hw == 640) break; gpu_hw = 640; gpu_hh = 480; }
        if (id == INVALID_ID) { w = 640; h = 480; want = 0; gpu_high = 0; }
    } else if (want) {   /* the nearest unscaled mode, then the next best */
        static const UWORD sz[2][3][2] = { { { 512, 256 }, { 512, 288 }, { 512, 384 } }, { { 320, 256 }, { 320, 240 }, { 640, 512 } } }; int i;
        for (i = tall ? 2 : 0; i < 3; i++) { w = sz[want - 1][i][0]; h = sz[want - 1][i][1]; id = find_mode(&w, &h); if (id != INVALID_ID && w == sz[want - 1][i][0] && h >= sz[want - 1][i][1] && h <= sz[want - 1][i][1] + 32) break; id = INVALID_ID; }
    }
    if (id == INVALID_ID) { w = 640; h = 480; id = find_mode(&w, &h); }
    if (id == INVALID_ID && has_aga()) { want = 4; gpu_narrow = 1; if (!open_aga()) return 0; w = AW; h = 200; goto window; }      /* no graphics card, but AGA */
    if (id == INVALID_ID) { sprintf_(msg, "No 640x480 16-bit RTG screen mode found, and no AGA\n"); return 0; }
    { struct TagItem t[] = { { SA_Width, w }, { SA_Height, h }, { SA_Depth, colours }, { SA_DisplayID, id }, { SA_Type, CUSTOMSCREEN }, { SA_Quiet, TRUE }, { SA_ShowTitle, FALSE }, { SA_Draggable, FALSE }, { SA_Exclusive, TRUE }, { SA_AutoScroll, FALSE }, { TAG_DONE, 0 } }; scr = OpenScreenTagList(0, t); }
    if (!scr) { sprintf_(msg, "Could not open the RTG screen\n"); return 0; }
window:
    { struct TagItem t[] = { { WA_CustomScreen, (ULONG)scr }, { WA_Left, 0 }, { WA_Top, 0 }, { WA_Width, w }, { WA_Height, h }, { WA_Backdrop, TRUE }, { WA_Borderless, TRUE }, { WA_Activate, TRUE }, { WA_RMBTrap, TRUE }, { WA_SimpleRefresh, TRUE }, { WA_NoCareRefresh, TRUE }, { WA_IDCMP, IDCMP_RAWKEY }, { TAG_DONE, 0 } }; win = OpenWindowTagList(0, t); }
    if (!win) { sprintf_(msg, "Could not open a window\n"); return 0; }
    if (blank) SetPointer(win, blank, 1, 16, 0, 0);
    if (aga) { start_aga(); return 1; }
    if ((safe = CreateMsgPort()) && (sb[0] = AllocScreenBuffer(scr, 0, SB_SCREEN_BITMAP)) && (sb[1] = AllocScreenBuffer(scr, 0, SB_COPY_BITMAP))) { sb[0]->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = sb[1]->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = safe; back = 1; }
    vbm = scr->RastPort.BitMap; sw = w; sh = h; if (want == 3) { aw = gpu_hw; ah = gpu_hh; } else { aw = w >= 640 ? 640 : w >= 512 ? 512 : 320; ah = aw == 640 ? (h >= 512 && want == 2 ? 512 : 480) : aw == 512 ? (h >= 384 ? 384 : 256) : 256; if (ah > h) ah = h; } ax = (w - aw) / 2; ay = (h - ah) / 2; fmt = -1; sprintf_(shown, "Screen: %ldx%ld in %d-bit colour, picture %ldx%ld%s\n", w, h, colours, aw, ah, want == 3 ? ", drawn at that size" : ""); return 1;
}
static void wait_safe(void) { if (waiting) { while (!GetMsg(safe)) Wait(1UL << safe->mp_SigBit); waiting = 0; } }
static void close_screen(void)
{
    close_aga();
    if (scr && sb[0]) { wait_safe(); if (sb[1]) { if (back == 0) { int i; for (i = 0; i < 50 && !ChangeScreenBuffer(scr, sb[0]); i++) WaitTOF(); if (i < 50) { waiting = 1; wait_safe(); } } WaitTOF(); FreeScreenBuffer(scr, sb[1]); } FreeScreenBuffer(scr, sb[0]); }
    if (safe) DeleteMsgPort(safe);
    if (win) { ClearPointer(win); CloseWindow(win); } if (scr) CloseScreen(scr); if (achip) FreeMem(achip, ACHIP); if (blank) FreeMem(blank, 16);
    if (P96Base) CloseLibrary(P96Base); if (CyberGfxBase) CloseLibrary(CyberGfxBase); if (IntuitionBase) CloseLibrary(IntuitionBase); if (GfxBase) CloseLibrary(GfxBase);
}
static void present(void)
{
    if (aga) { present_aga(); return; } {
    uint32_t t0; int dx, dy, dw, dh, x, y, last = -999, m; UBYTE *base; long bpr; LONG lk = 0; APTR cl = 0; int f; UWORD *l = (UWORD *)line;
    if (sb[1]) { t0 = host_clock(); wait_safe(); w_screen += host_clock() - t0; vbm = sb[back]->sb_BitMap; }
    gpu_display(&dx, &dy, &dw, &dh); if (dw > 1024) dw = 1024; if (dh > 1024) dh = 1024;
    if (dw != mapw) { for (x = 0; x < aw; x++) xmap[x] = x * dw / aw; mapw = dw; }
    if (use_p96) { struct RenderInfo ri; t0 = host_clock(); lk = p96LockBitMap(vbm, (UBYTE *)&ri, sizeof ri); w_screen += host_clock() - t0; if (!lk) return; base = ri.Memory; bpr = ri.BytesPerRow; f = ri.RGBFormat; }
    else { ULONG a = 0, r = 0, pf = 5; struct TagItem t[] = { { LBMI_BASEADDRESS, (ULONG)&a }, { LBMI_BYTESPERROW, (ULONG)&r }, { LBMI_PIXFMT, (ULONG)&pf }, { TAG_DONE, 0 } }; t0 = host_clock(); cl = LockBitMapTagList(vbm, t); w_screen += host_clock() - t0; if (!cl) return; base = (UBYTE *)a; bpr = r; f = pf < 9 ? cgx_fmt[pf] : 0; }
    if (f < 0 || f > 15 || !((F16 | F15) >> f & 1)) { if (use_p96) p96UnlockBitMap(vbm, lk); else UnLockBitMap(cl); stop("The screen did not open in 16-bit colour: format", f); return; }
    if (f != fmt) { mkconv(f); fmt = f; clean[0] = clean[1] = 0; }
    if (!clean[back]) { clean[back] = 1; for (y = 0; y < sh; y++) memset(base + y * bpr, 0, sw * 2); }
    base += ay * bpr + ax * 2;
    /* unscaled: m screen lines for each line of the game, centred, with black or a small crop above and below */
    m = want == 2 ? aw / 320 : want == 1 && ah <= 256 ? 1 : 0; if (dh > 256) m = dh <= ah && ah - dh <= 64;      /* the opening title has 448 lines: as they are if they fit, else squeezed */
    for (y = 0; y < ah; y++, base += bpr) {
        int sy = m ? y / m + (dh - ah / m) / 2 : y * dh / ah; ULONG *d = (ULONG *)base, *s = line;
        if (sy != last) {
            const UWORD *v = gpu_pic(dy + sy) + dx; last = sy;
            if (sy < 0 || sy >= dh) memset(line, 0, aw * 2);
            else if (gpu_disp24) for (x = 0; x < aw; x++) { int o = xmap[x] * 3; ULONG w0 = v[o >> 1], w1 = v[(o >> 1) + 1], p = o & 1 ? w0 >> 8 | w1 << 8 : w0 | w1 << 16; l[x] = conv[(p >> 3 & 31) | (p >> 6 & 0x3E0) | (p >> 9 & 0x7C00) | 0x8000]; }
            else if (gpu_native()) { ULONG *o = m == 1 || ah == dh ? d : line; if (direct) blit_copy((const ULONG *)v, o, aw >> 4); else blit_plain(v, o, nconv + 32768, aw >> 3); if (o == d) continue; }
            else if (dw == aw && dx + dw <= 1024) { if (m == 1 || ah == dh) { blit_plain(v, d, conv + 32768, aw >> 3); continue; } blit_plain(v, line, conv + 32768, aw >> 3); }
            else if (dw == 512 && aw == 640 && dx <= 512) {      /* the usual case: straight to the screen, both lines at once if it is shown twice */
#define SY(y) (m ? (y) / m + (dh - ah / m) / 2 : (y) * dh / ah)
                if (y + 1 < ah && SY(y + 1) == sy && !(y + 2 < ah && SY(y + 2) == sy)) { blit_512_640_2(v, d, (ULONG *)(base + bpr), conv + 32768); y++; base += bpr; }
                else blit_512_640_2(v, d, line, conv + 32768);
                continue; }
            else if (dw * 2 == aw && dx + dw <= 1024) blit_double(v, line, conv + 32768, dw >> 3);
            else for (x = 0; x < aw; x++) l[x] = conv[v[xmap[x]] ^ 0x8000];
        }
        blit_copy(line, d, aw >> 4);
    }
    if (use_p96) p96UnlockBitMap(vbm, lk); else UnLockBitMap(cl);
    if (sb[1]) { int i; t0 = host_clock(); for (i = 0; i < 4 && !ChangeScreenBuffer(scr, sb[back]); i++) WaitTOF(); w_screen += host_clock() - t0; if (i < 4) { waiting = 1; back ^= 1; } }
    t0 = host_clock(); if (t0 - w_last > w_long) w_long = t0 - w_last; w_last = t0; }      /* shown from the next vertical blank */
}

/* --- input ------------------------------------------------------------------- */
static int keybit(int c)
{
    switch (c) { case 0x4C: return 4; case 0x4E: return 5; case 0x4D: return 6; case 0x4F: return 7; case 0x44: return 3; case 0x61: return 0;
    case 0x32: case 0x40: return 14; case 0x31: return 15; case 0x33: return 13; case 0x34: return 12; case 0x20: return 10; case 0x21: return 11; case 0x10: return 8; case 0x11: return 9; } return -1;
}
static int keybit2(int c)                       /* player 2, on the numeric keypad */
{
    switch (c) { case 0x3E: return 4; case 0x2F: return 5; case 0x1E: case 0x2E: return 6; case 0x2D: return 7; case 0x0F: return 14; case 0x3C: return 15; case 0x43: return 13; case 0x4A: return 12; case 0x3D: return 10; case 0x3F: return 11; case 0x1D: return 8; case 0x1F: return 9; case 0x5E: return 3; } return -1;
}
/* who plays with what: normally one player on the keys and the pad in port 2. TWO: player 1 on the keys, player 2 on
 * that pad. PADS: player 1 as normal, player 2 on a pad in port 1, where the mouse goes. */
enum { ONE, TWO, PADS }; static int seats; int host_pads = 1; static ULONG keys2, joy2;
#include "smooth.h"
static uint32_t p_ds, s_ds;
#include "cdpad.h"
static ULONG joyport(ULONG port)
{   /* a CD32 pad, or a plain joystick */
    return LowLevelBase ? cdpad(port, ReadJoyPort(port), pace_racing()) : 0;
}
static void input(void)
{
    struct IntuiMessage *m;
    while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
        int c = m->Code, up = c & 0x80, k; ReplyMsg((struct Message *)m); c &= 0x7F; if (c == RAWKEY_ESC) stop(0, 0);
        if ((k = keybit(c)) >= 0) { if (up) keys &= ~(1UL << k); else keys |= 1UL << k; } if ((k = keybit2(c)) >= 0) { if (up) keys2 &= ~(1UL << k); else keys2 |= 1UL << k; } }
    if (seats == TWO) { joy = 0; joy2 = joyport(1); } else { joy = joyport(1); joy2 = seats == PADS ? joyport(0) : 0; }
}
uint32_t host_pad(int port)
{
    if (testvb) { static const UWORD s[][2] = { { 300, 3 }, { 400, 3 }, { 500, 3 }, { 750, 14 }, { 900, 14 }, { 1000, 3 }, { 1150, 14 }, { 1300, 14 }, { 1450, 14 }, { 1600, 14 }, { 1750, 14 } }; int i; if (ps_vblanks >= 2300) return 1 << 14; for (i = 0; i < 11; i++) if (ps_vblanks - s[i][0] < 15) return 1UL << s[i][1]; return 0; }
    return port ? keys2 | joy2 : keys | joy;
}
static ULONG lastf = ~0UL;
void host_show(void) { if (!scr) return; lastf = gpu_flips; present(); }      /* present() waits for the picture before last to leave the screen, so there is never more than one a refresh */
void host_vblank(void)
{
    static ULONG idle;
    if (autotick) { static int16_t o[1764]; while (music_step()) ; sound_fill(o); }
    if (testvb) { if (ps_vblanks == (uint32_t)testvb - 400) { t_ds = ds(); f_ds = gpu_flips; p_ds = pace_frames; s_ds = pace_skipped; w_clock = w_screen = w_long = 0; w_from = w_last = host_clock(); tick_first = vbl_ticks; } if (ps_vblanks >= (uint32_t)testvb) stop(0, 0); }
    if (!scr) return; input();
    if (gpu_flips != lastf || ++idle >= 25) { lastf = gpu_flips; idle = 0; present(); }
}

static void game(void)
{
    ULONG h[16], i, n = 0; UBYTE *b = xalloc(0x180000, 0);
    { static UBYTE r[2352] __attribute__((aligned(4))); uint32_t lba, sz; if (!disc_find("SCES_028.45", &lba, &sz)) stop("This image is not the European WipEout 3 Special Edition", 0); if (sz > 0x180000) sz = 0x180000; for (n = 0; n < sz && disc_raw(lba + (n >> 11), r); n += 2048) memcpy(b + n, r + 24, 2048); }
    for (i = 0; i < 16; i++) h[i] = b[i * 4] | (ULONG)b[i * 4 + 1] << 8 | (ULONG)b[i * 4 + 2] << 16 | (ULONG)b[i * 4 + 3] << 24;
    if (n != 1492992 || h[4] != 0x80162474) stop("SCES_028.45 is not the version this was built for", n);
    ps_init(); gpu_init(); ps_load(h[6], b + 2048, n - 2048); xfree(b); cpu.gpr[29] = cpu.gpr[30] = h[12]; cpu.gpr[31] = 0x0000FFD0;
    t_ds = ds(); ps_run(&cpu, h[4], 0x0000FFD0);
}
#define SETTINGS "W3-settings.txt"               /* what was chosen in the menus */
/* the first CUE sheet in this folder */
static int find_cue(void)
{
    static ULONG fib[66]; char *n = (char *)fib + 8; BPTR l = Lock("", -2); int ok = 0, i; if (!l) return 0;
    if (Examine(l, fib)) while (!ok && ExNext(l, fib)) { i = strlen(n); if (i > 4 && i < 100 && !stricmp(n + i - 4, ".cue")) { memcpy(cuename, n, i + 1); ok = 1; } } UnLock(l); return ok;
}
const char version_[] = "$VER: W3 1.1 (1.1.2027) WipEout 3 SE for fast Amigas, by Silverstreak and Claude";
/* one word of the command line, or the value of a tooltype */
static int rate = -1, dump, typed, go;          /* typed: something was asked for, so no menu. go: no menu either, but what was chosen in it last time, and then the other words */
static void saved(void);
static void picture(int w, int t, int narrow, int hw, int hh) { want = w; tall = t; gpu_narrow = narrow; gpu_high = w == 3; gpu_hw = hw; gpu_hh = hh; }
static void word(const char *a)
{
    int c = *a | 32, d = c ? a[1] | 32 : 0; typed = 1;
    if (c == 't' && d == 'a') picture(1, 1, 0, 640, 480); else if (c == 't' && d == 'w') seats = TWO; else if (c == 'p') seats = PADS; else if (c == 't') testvb = 2700; else if (c == 'w') picture(1, 0, 0, 640, 480);
    else if (c == 'n') picture(0, 0, 0, 640, 480); else if (c == 'l') picture(2, 0, 1, 640, 480); else if (c == 'h' || *a == '6') picture(3, 0, 0, 640, 480); else if (*a == '8') picture(3, 0, 0, 800, 600); else if (*a == '1') picture(3, 0, 0, 1024, 768);
    else if (c == 'a' && d == 'g') picture(4, 0, 1, 640, 480); else if (c == 'a') want_card = 1; else if (c == 'd') dump = 1; else if (*a == '2') pace_rate = rate = 25; else if (*a == '3') pace_rate = rate = 30; else if (c == 'm' || c == 'u') pace_rate = rate = 0;
}
/* --- started from an icon: W3 works in its own drawer, takes the words from the icon's tooltypes, and opens a window only if there is something to
 * say. Started through a project icon that names W3 as its default tool, it takes them from that one --- */
struct WBArg_ { BPTR lock; const char *name; };
struct WBStartup_ { struct Message m; APTR proc; BPTR seg; LONG n; APTR window; struct WBArg_ *arg; };
static BPTR wb_dir, wb_con, wb_out; static int wb, preset;
static void tooltype(APTR tt, const char *key, const char *first)
{ const char *v = (const char *)FindToolType(tt, key), *f; if (!v) return; while (*v == ' ') v++; for (f = first; *f; f++) if ((*v | 32) == *f) { word(v); break; } }
static void wb_start(struct WBStartup_ *s)
{
    struct WBArg_ *a = s->arg; char *d; wb = 1; if (s->n < 1 || !a) return; wb_dir = CurrentDir(a->lock);
    wb_con = Open("CON:0/30/640/190/WipEout 3 SE/AUTO/CLOSE/WAIT", 1006); if (wb_con) wb_out = SelectOutput(wb_con);
    if (!(IconBase = OpenLibrary("icon.library", 36))) return; if (s->n > 1) a++;
    { BPTR o = CurrentDir(a->lock); d = GetDiskObject(a->name); CurrentDir(o); }
    if (d) { APTR tt = *(APTR *)(d + 54);          /* do_ToolTypes */
        if (tt) { const char *v; if ((v = (const char *)FindToolType(tt, "MENU")) && ((v[0] | 32) == 'n' || (v[1] | 32) == 'f')) { go = 1; saved(); }
            tooltype(tt, "SCREEN", "lwthn681a"); tooltype(tt, "RATE", "23mu"); tooltype(tt, "PLAYERS", "tp"); if ((v = (const char *)FindToolType(tt, "SOUND")) && (v[0] | 32) == 'a' && (v[1] | 32) == 'm') want_card = 1; if (FindToolType(tt, "TEST")) testvb = 2700; typed = testvb != 0; if (!typed && !go) { preset = want != 0; rate = -1; } }      /* with the menu, the icon only says what to begin with the first time */
        FreeDiskObject(d); }
    CloseLibrary(IconBase);
}
#include "menu.h"
static int bye(int r) { disc_close(); music_close(); if (wb_con) { SelectOutput(wb_out); Close(wb_con); } if (wb && ((struct WBStartup_ *)__wbmsg)->n > 0) CurrentDir(wb_dir); CloseLibrary(DOSBase); return r; }
/* after a game started from an icon the figures would only be in the way */
#define tell if (!wb || testvb || rc) printf_
int main(void)
{
    static struct { void *lo, *hi, *sp; } ss; char *a; ULONG t;
    DOSBase = OpenLibrary("dos.library", 37); if (!DOSBase) return 20;
    if (__wbmsg) wb_start(__wbmsg);
    else { int pass; for (pass = 0; pass < 2; pass++) for (a = GetArgStr(); a && *a > 10; ) { while (*a == ' ') a++; if ((*a | 32) == 'g') { if (!pass) { go = 1; saved(); } } else if (pass && *a > ' ') word(a); while (*a > ' ') a++; } }      /* GO first, wherever it stands */
    if (find_cue()) { if (!disc_cue(cuename)) { printf_("%s: %s\n", cuename, disc_err); return bye(20); } } else { printf_("There is no .cue file here. W3 needs a BIN/CUE image of the European disc, SCES-02845,\nin %s.\n", wb ? "the same drawer" : "the folder that you start it from"); return bye(20); }
    from_state(); load_settings(); if (!typed && !go && !menu()) return bye(0);
    if (OpenDevice("timer.device", 0, (struct IORequest *)&treq, 0)) { printf_("timer.device would not open\n"); return bye(20); } TimerBase = (struct Library *)treq.dev;
    music_init();
    ss.lo = xalloc(524288, 0); ss.hi = (char *)ss.lo + 524288; ss.sp = ss.hi;
    if (seats && !testvb) host_pads = 2;
    if (testvb) card_none = 1;                  /* the test always starts from the same place, and never touches a save */
    if (testvb) printf_("Test run: it plays itself into a race, for about a minute. Please wait...\n");
    if (open_screen()) {
        LowLevelBase = OpenLibrary("lowlevel.library", 39); host_clock();
        { BYTE b = AllocSignal(-1); vbl_bit = b; if (b < 0) b = 4; vbl_sig = 1UL << b; vbl_task = FindTask(0); } vbl_int.is_Node.ln_Type = 2; vbl_int.is_Node.ln_Name = "W3 clock"; vbl_int.is_Data = (APTR)&vbl_ticks; vbl_int.is_Code = vbl_server; AddIntServer(5, &vbl_int); vbl_on = 1; sound = sound_start();
        run_on_stack(&ss, game);
    } else if (testvb) { printf_("%sNo screen, so running flat out instead\n", msg); msg[0] = 0; autotick = 1; pace_rate = 25; run_on_stack(&ss, game); } else rc = 20;
    if (sound) sound_stop(); if (vbl_on) RemIntServer(5, &vbl_int); if (vbl_bit >= 0) FreeSignal(vbl_bit); if (LowLevelBase) CloseLibrary(LowLevelBase);
    close_screen(); if (msg[0]) printf_("%s", msg);
    t = (t_end ? t_end : ds()) - t_ds; if (!t) t = 1; if (gpu_flips) tell("%s: %lu pictures in %lu seconds, %lu.%02lu a second\n", testvb ? "Race" : "Drew", (unsigned long)(gpu_flips - f_ds), t / 50, (gpu_flips - f_ds) * 50 / t, (gpu_flips - f_ds) * 5000 / t % 100);
    if (testvb && !autotick && t > 50) { ULONG v = ((pace_frames - p_ds) * 200 + t / 2) / t; printf_("Game speed: %lu%%. Race steps with no picture: %lu\n", v, (unsigned long)(pace_skipped - s_ds)); }
    if (shown[0]) tell("%s", shown); if (testvb && !autotick && t > 50) printf_("Screen interrupt: %lu a second\n", ((vbl_ticks - tick_first) * 50 + t / 2) / t); 
    if (testvb && !autotick && t > 50) {        /* units of 1/1000 s */
        ULONG all = (w_to - w_from) / (CLK / 1000), clk = w_clock / (CLK / 1000), sw = w_screen / (CLK / 1000), n = gpu_flips - f_ds, w = all > clk + sw ? all - clk - sw : 0; if (!all) all = 1; if (!n) n = 1;
        printf_("Processor busy %lu%% of the time: %lu.%lu ms a picture\n", w * 100 / all, w / n, w * 10 / n % 10);
        printf_("Asleep: %lu%% waiting for the screen, %lu%% with nothing to do\n", sw * 100 / all, clk * 100 / all);
        printf_("Longest gap between two pictures: %lu ms\n", w_long / (CLK / 1000));
    }
    if (card_says && (!wb || testvb || rc || *card_says != 'p')) { printf_("AmiGUS: %s", card_says); if (card_lost) printf_(", %lu blocks had to be sent again", (unsigned long)card_lost); printf_("\n"); }
    if (pace_chosen && !testvb) save_settings();      /* changed in the game's own menu */
    if (card_failed) printf_("Could not write W3-card1.mcd: the last save is lost. Is the disk full or write-protected?\n");
    if (sound) { extern uint32_t xa_under; tell("Sound: %lu gaps, music ran dry %lu times, movie sound %lu times\n", snd_late, (unsigned long)music_under, (unsigned long)xa_under); } else if (!autotick && !rc) printf_("No sound: ahi.device did not open\n");
    if (autotick) { static int16_t o[1764]; ULONG k = 0, t0 = ds(), t1, v; do { sound_fill(o); while (music_step()) ; k++; } while ((t1 = ds() - t0) < 100); v = t1 * 10000 / k; printf_("Sound and music: %lu.%02lu%% of the processor\n", v / 100, v % 100); }
    if (autotick) { uint32_t hsh = 2166136261u; int x, y; for (y = 0; y < 512; y++) for (x = 0; x < 1024; x++) hsh = (hsh ^ vram[y][x]) * 16777619u; printf_("Polygons %lu, picture %08lx\n", (unsigned long)gpu_npoly, (unsigned long)hsh); if (dump) { BPTR o = Open("vram.raw", 1006); if (o) { Write(o, vram, sizeof vram); Close(o); } } }
    CloseDevice((struct IORequest *)&treq); xfree_all(); return bye(rc);
}
