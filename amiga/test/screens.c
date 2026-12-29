#include "amiga.h"
#define NOHDR
int printf(const char *, ...); int atoi(const char *); void *malloc(unsigned long); int snprintf(char *, unsigned long, const char *, ...); void *memset(void *, int, unsigned long); void *memcpy(void *, const void *, unsigned long); void *fopen(const char *, const char *); unsigned long fread(void *, unsigned long, unsigned long, void *), fwrite(const void *, unsigned long, unsigned long, void *); int fclose(void *), fprintf(void *, const char *, ...), strcmp(const char *, const char *); char *getenv(const char *); int rand(void);
#include "gpu.h"
#define sprintf_(b, ...) snprintf(b, sizeof(b), __VA_ARGS__)
/* a make-believe card: MODES="320x256 640x480" */
static int cmw[8], cmh[8], cfm[8], nm, curf, lie, cw, ch, P96, over; static UBYTE *cardmem[2]; static long pitch;
static ULONG tagval(struct TagItem *t, ULONG k) { for (; t->ti_Tag; t++) if (t->ti_Tag == k) return t->ti_Data; return 0; }
static ULONG best(long w, long h, ULONG ok) { int i, b = -1; for (i = 0; i < nm; i++) if ((ok >> cfm[i] & 1) && cmw[i] >= w && cmh[i] >= h && (b < 0 || cmw[i] * cmh[i] < cmw[b] * cmh[b])) b = i; return b < 0 ? INVALID_ID : 0x1000 + b; }
static int p2c(int f) { static const signed char m[16] = { 0, 0, 0, 0, 7, 3, 11, 0, 0, 0, 5, 1, 8, 4, 2, 6 }; return m[f]; }
static struct Screen fscr; static struct Window fw; static struct BitMap bm[2]; static struct DBufInfo dinfo[2]; static struct ScreenBuffer fsb[2]; static struct MsgPort fakeport; static int shownbuf, locked, nmsg;
#define OpenLibrary(n, v) ((void *)((n)[0] == 'P' ? (P96 ? 1 : 0) : (n)[0] == 'c' ? !P96 : 1))
#define CloseLibrary(x) ((void)0)
#define AllocMem(n, f) malloc(n)
#define FreeMem(p, n) ((void)0)
#define p96BestModeIDTagList(t) best(tagval(t, P96BIDTAG_NominalWidth), tagval(t, P96BIDTAG_NominalHeight), tagval(t, P96BIDTAG_FormatsAllowed))
#define BestCModeIDTagList(t) best(tagval(t, CYBRBIDTG_NominalWidth), tagval(t, CYBRBIDTG_NominalHeight), ~0UL)
#define p96GetModeIDAttr(id, a) ((a) == P96IDA_RGBFORMAT ? cfm[(id) - 0x1000] : (a) == P96IDA_WIDTH ? cmw[(id) - 0x1000] : cmh[(id) - 0x1000])
#define GetCyberIDAttr(a, id) ((a) == CYBRIDATTR_PIXFMT ? p2c(cfm[(id) - 0x1000]) : (a) == CYBRIDATTR_WIDTH ? cmw[(id) - 0x1000] : cmh[(id) - 0x1000])
static struct Screen *ost(struct TagItem *t) { curf = cfm[tagval(t, SA_DisplayID) - 0x1000]; if (lie) curf = 6; if (!lie && tagval(t, SA_Depth) != ((0x9410UL >> curf & 1) ? 16 : 15)) printf("wrong depth asked for\n"); cw = tagval(t, SA_Width); ch = tagval(t, SA_Height); pitch = cw * 2 + 64; cardmem[0] = malloc(pitch * (ch + 2)); cardmem[1] = malloc(pitch * (ch + 2)); memset(cardmem[0], 0xA5, pitch * (ch + 2)); memset(cardmem[1], 0xA5, pitch * (ch + 2)); fscr.RastPort.BitMap = &bm[0]; return &fscr; }
#define OpenScreenTagList(n, t) ost(t)
#define OpenWindowTagList(n, t) (&fw)
#define SetPointer(...) ((void)0)
#define ClearPointer(w) ((void)0)
#define CloseWindow(w) ((void)0)
#define CloseScreen(w) ((void)0)
#define CreateMsgPort() (&fakeport)
#define DeleteMsgPort(p) ((void)0)
static struct ScreenBuffer *asb(int copy) { fsb[copy].sb_BitMap = &bm[copy]; fsb[copy].sb_DBufInfo = &dinfo[copy]; return &fsb[copy]; }
#define AllocScreenBuffer(s, b, f) asb((f) == SB_COPY_BITMAP)
#define FreeScreenBuffer(s, b) ((void)0)
#define ChangeScreenBuffer(s, b) (shownbuf = (b) == &fsb[1], nmsg++, 1)
#define GetMsg(p) (nmsg ? (nmsg--, (void *)1) : (void *)0)
#define Wait(x) ((void)0)
#define WaitTOF() ((void)0)
static LONG lockp(struct BitMap *b, struct RenderInfo *r) { int i = b == &bm[1]; r->Memory = cardmem[i]; r->BytesPerRow = pitch; r->RGBFormat = curf; if (i == shownbuf) over++; locked++; return 1; }
#define p96LockBitMap(b, r, n) lockp(b, (struct RenderInfo *)(r))
#define p96UnlockBitMap(b, l) (locked--)
static APTR lockc(struct BitMap *b, struct TagItem *t) { int i = b == &bm[1]; for (; t->ti_Tag; t++) *(ULONG *)t->ti_Data = t->ti_Tag == LBMI_BASEADDRESS ? (ULONG)cardmem[i] : t->ti_Tag == LBMI_BYTESPERROW ? pitch : p2c(curf); if (i == shownbuf) over++; locked++; return (APTR)1; }
#define LockBitMapTagList(b, t) lockc(b, t)
#define UnLockBitMap(c) (locked--)
uint16_t vram[512][1024]; int gpu_disp24; static int DW, DH; void gpu_display(int *x, int *y, int *w, int *h) { *x = 0; *y = 0; *w = DW; *h = DH; }
#include "snip.inc"
int main(int c, char **v)   /* P96? want tall W H in.raw out.ppm modes... */
{
    int i, x, y; void *f; P96 = atoi(v[1]); want = atoi(v[2]); tall = atoi(v[3]);
    for (i = 8; i < c; i++) { char *p = v[i]; cmw[nm] = atoi(p); while (*p != 'x') p++; cmh[nm] = atoi(p + 1); while (*p && *p != ':') p++; cfm[nm++] = *p ? atoi(p + 1) : 10; } lie = getenv("LIE") != 0;
    if (!open_screen()) { printf("%s", msg); return 1; } printf("%s", shown);
    f = fopen("/tmp/rig/small.raw", "rb"); DW = 320; DH = 240; fread(vram, 2048, 240, f); fclose(f); present(); present(); present();   /* a movie first, so left-overs would show */
    DW = atoi(v[4]); DH = atoi(v[5]); f = fopen(v[6], "rb"); fread(vram, 2048, DH, f); fclose(f); present(); present(); present();
    { int bad = 0; for (i = 0; i < 2; i++) for (y = 0; y < ch + 2; y++) for (x = y < ch ? cw * 2 : 0; x < pitch; x++) if (cardmem[i][y * pitch + x] != 0xA5) bad++; printf("bytes written outside the screen: %d, drawn on the visible buffer: %d, locks left: %d\n", bad, over, locked); }
    f = fopen(v[7], "wb"); fprintf(f, "P6\n%d %d\n255\n", cw, ch); for (y = 0; y < ch; y++) for (x = 0; x < cw; x++) { UWORD p = ((UWORD *)(cardmem[shownbuf] + y * pitch))[x]; UBYTE q[3], z; if (curf < 10 || curf == 12 || curf == 13) p = p >> 8 | p << 8; if (0x9410UL >> curf & 1) { q[0] = p >> 8 & 0xF8; q[1] = p >> 3 & 0xFC; q[2] = p << 3; } else { q[0] = p >> 7 & 0xF8; q[1] = p >> 2 & 0xF8; q[2] = p << 3; } if (0xF000UL >> curf & 1) z = q[0], q[0] = q[2], q[2] = z; fwrite(q, 3, 1, f); } fclose(f); return 0;
}
