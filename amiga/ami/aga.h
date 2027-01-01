/* W3 AGA: no graphics card. The game draws 320x256, src/ham8.c turns that into 256 colours or HAM8, a byte a pixel, and Mikael Kalms'
 * routine (c2p68.S, public domain) into bitplanes.
 *
 * The keyboard comes in by a small screen of our own, as always, but what is shown is a copper list: one for each of
 * two sets of bitplanes, with its own base colours in it, so that a picture and its colours change together. */
#define AW 320
#define AH 256
#define PL (AW / 8 * AH)                             /* bytes in a bitplane */
#define ACHIP (2 * 8 * PL + 2 * 2560 + 8)            /* chip memory: bitplanes and copper lists */
#define HW ((volatile UWORD *)0xDFF000)
#define DMACON (0x96 / 2)
extern void c2p1x1_8_init(long, long, long, long, long, long, long), c2p1x1_8(const void *, void *);
static UBYTE *achip, *aplanes[2], *achunky; static UWORD *alist[2], *aptr[2], *acol[2], *apic; static int aga, apend; static ULONG aflip, akey[2]; static APTR aview;
static void LoadView_(APTR v)
{ register ULONG a1 __asm("a1") = (ULONG)v; __asm volatile("move.l %%a6,-(%%sp)\n\tmove.l %[b],%%a6\n\tjsr -222(%%a6)\n\tmove.l (%%sp)+,%%a6" : "+r"(a1) : [b] "r"(GfxBase) : "d0", "d1", "a0", "cc", "memory"); }
static int has_aga(void) { return (((UBYTE *)GfxBase)[0xEC] & 4) || (HW[0x7C / 2] & 0xFF) == 0xF8; }      /* the library's flag, or Lisa's own answer */
static void alist_make(UWORD *c, UWORD **ptr, UWORD **col)
{
    int i, k;
#define CP(r, v) (*c++ = (r), *c++ = (v))
    CP(0x8E, 0x2C81); CP(0x90, 0x2CC1); CP(0x92, 0x38); CP(0x94, 0xB8);       /* 320x256 from line 44, which PAL machines show whole; four words at a fetch */
    CP(0x1FC, 3); CP(0x106, 0xC20); CP(0x10C, 0x11); CP(0x102, 0); CP(0x104, 0x24); CP(0x108, 0); CP(0x10A, 0);
    *ptr = c; for (i = 0; i < 8; i++) { CP(0xE0 + i * 4, 0); CP(0xE2 + i * 4, 0); } CP(0x100, 0);
    *col = c; for (k = 0; k < 16; k++) { CP(0x106, 0xC20 | (k >> 1) << 13 | (k & 1) << 9); for (i = 0; i < 32; i++) CP(0x180 + i * 2, 0); }      /* eight banks of 32, each in two halves */
    CP(0x106, 0xC20); CP(0xFFFF, 0xFFFE);
}
/* in HAM8 the chip wants the two planes that say what a pixel does first, and the six with its value after them */
static void akind(UWORD *c, UBYTE *planes, int ham) { int i; for (i = 0; i < 8; i++, c += 4) { ULONG p = (ULONG)planes + (ham ? (i + 6) & 7 : i) * PL; c[1] = p >> 16; c[3] = p; } c[1] = ham ? 0xA11 : 0x211; }
static void acolours(UWORD *c, const uint32_t *rgb, int n)
{
    int i, k; for (k = 0; k < (n + 31) / 32 * 2; k++) { c += 2; for (i = 0; i < 32; i++, c += 2) { uint32_t v = rgb[(k >> 1) * 32 + i]; if (!(k & 1)) v >>= 4; c[1] = (v >> 8 & 0xF00) | (v >> 4 & 0xF0) | (v & 15); } }
}
static int open_aga(void)
{
    ULONG id = PAL_MONITOR_ID; int i;
    if (!has_aga()) { sprintf_(msg, "W3 AGA needs the AGA chipset, as in an A1200 or A4000\n"); return 0; }
    if (!(achip = AllocMem(ACHIP, MEMF_CHIP | MEMF_CLEAR))) { sprintf_(msg, "Not enough chip memory: 170 KB in one piece\n"); return 0; }
    aplanes[0] = (UBYTE *)(((ULONG)achip + 7) & ~7UL); aplanes[1] = aplanes[0] + 8 * PL; alist[0] = (UWORD *)(aplanes[1] + 8 * PL); alist[1] = alist[0] + 1280;
    for (i = 0; i < 2; i++) { alist_make(alist[i], &aptr[i], &acol[i]); akind(aptr[i], aplanes[i], 0); akey[i] = ~0UL; }
    achunky = xalloc(AW * AH, 0); apic = xalloc(AW * AH * 2, 0); c2p1x1_8_init(AW, AH, 0, 0, AW / 8, PL, AW);
    if (ModeNotAvailable(id)) id = DEFAULT_MONITOR_ID;
    { struct TagItem t[] = { { SA_Width, AW }, { SA_Height, 200 }, { SA_Depth, 1 }, { SA_DisplayID, id }, { SA_Type, CUSTOMSCREEN }, { SA_Quiet, TRUE }, { SA_ShowTitle, FALSE }, { SA_Draggable, FALSE }, { SA_Exclusive, TRUE }, { SA_AutoScroll, FALSE }, { TAG_DONE, 0 } }; scr = OpenScreenTagList(0, t); }
    if (!scr) { sprintf_(msg, "Could not open a screen\n"); return 0; }
    aga = 1; sprintf_(shown, "Screen: AGA, 320x256 in HAM8, menus in 256 colours\n"); return 1;
}
static void start_aga(void)
{   /* the system's display off, ours on */
    aview = *(APTR *)((UBYTE *)GfxBase + 34); LoadView_(0); WaitTOF(); WaitTOF(); Forbid(); HW[0x1DC / 2] = 0x20;      /* 50 Hz, 312 lines */
     HW[DMACON] = 0x0020; { int i; for (i = 0; i < 8; i++) { HW[(0x144 + i * 8) / 2] = 0; HW[(0x146 + i * 8) / 2] = 0; } } *(volatile ULONG *)0xDFF080 = (ULONG)alist[0]; HW[DMACON] = 0x8380; Permit(); back = 1; aga = 2;
}
static void close_aga(void)
{
    if (aga == 2) { *(volatile ULONG *)0xDFF080 = *(ULONG *)((UBYTE *)GfxBase + 38); HW[DMACON] = 0x8020; LoadView_(aview); WaitTOF(); WaitTOF(); } aga = 0;
}
static void present_aga(void)
{
    int dx, dy, dw, dh, x, y, pitch = 1024; const UWORD *v; uint32_t t0;
    gpu_display(&dx, &dy, &dw, &dh); v = gpu_pic(dy) + dx;
    if (dw != AW || dh != AH || gpu_disp24) {       /* not the usual kind of picture: films, the title. Squeezed, or with black above and below */
        for (y = 0; y < AH; y++) { UWORD *o = apic + y * AW; int sy = dh > AH ? y * dh / AH : y + (dh - AH) / 2; if (sy < 0 || sy >= dh) { for (x = 0; x < AW; x++) o[x] = 0; continue; } v = gpu_pic(dy + sy) + dx;
            if (gpu_disp24) for (x = 0; x < AW; x++) { int q = x * dw / AW * 3; ULONG w0 = v[q >> 1], w1 = v[(q >> 1) + 1], c = q & 1 ? w0 >> 8 | w1 << 8 : w0 | w1 << 16; o[x] = (c >> 3 & 31) | (c >> 6 & 0x3E0) | (c >> 9 & 0x7C00); }
            else if (dw == AW) for (x = 0; x < AW; x++) o[x] = v[x]; else for (x = 0; x < AW; x++) o[x] = v[x * dw / AW]; }
        v = apic; pitch = AW; }
    ham8_picture(v, pitch, achunky, AW, AH);
    t0 = host_clock(); while (apend && vbl_ticks == aflip) { if (vbl_on) Wait(vbl_sig); else WaitTOF(); } apend = 0; w_screen += host_clock() - t0;      /* until the other bitplanes are on show */
    c2p1x1_8(achunky, aplanes[back]); if (akey[back] != ham8_key()) { static uint32_t rgb[256]; akind(aptr[back], aplanes[back], !ham8_plain); acolours(acol[back], rgb, ham8_colours(rgb)); akey[back] = ham8_key(); }
    *(volatile ULONG *)0xDFF080 = (ULONG)alist[back]; aflip = vbl_ticks; apend = 1; back ^= 1;      /* from the next vertical blank */
    t0 = host_clock(); if (t0 - w_last > w_long) w_long = t0 - w_last; w_last = t0;
}
