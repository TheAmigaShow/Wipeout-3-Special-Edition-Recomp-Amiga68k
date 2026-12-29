/* Sound for the Amiga: one process mixes and feeds AHI, another reads the music ahead. */
#include "amiga.h"
#include "minilib.h"
#include "lean.h"
#include "host.h"
#include "spu.h"
#include "disc.h"
#define FRAMES 882                             /* 20 ms at 44.1 kHz */
#define NPT(n) (TAG_USER + 1000 + (n))
static struct Task *rtask, *ptask; static volatile int quit, rrun, prun, pstate; static volatile ULONG rsig; static int16_t buf[2][FRAMES * 2] __attribute__((aligned(16)));
ULONG snd_late; int want_card; const char *card_says; static APTR card;

/* --- files, for the disc image and the music -------------------------------------- */
void *hf_open(const char *n) { return (void *)Open(n, MODE_OLDFILE); }
long hf_read(void *f, uint32_t pos, void *b, long n) { Seek((BPTR)f, pos, OFFSET_BEGINNING); return Read((BPTR)f, b, n); }
uint32_t hf_size(void *f) { LONG n; Seek((BPTR)f, 0, OFFSET_END); n = Seek((BPTR)f, 0, OFFSET_BEGINNING); return n; }
void hf_close(void *f) { if (f) Close((BPTR)f); }
int hf_save(const char *n, const void *b, long k)
{   /* to a new file first, so that a crash half way can't lose the old one */
    BPTR f = Open("W3-card.new", 1006); int ok; if (!f) return 0; ok = Write(f, (APTR)b, k) == k; Close(f); if (!ok) { DeleteFile("W3-card.new"); return 0; } DeleteFile(n); return Rename("W3-card.new", n) != 0;
}

/* --- reading ahead ------------------------------------------------------------------ */
void host_music(void) { if (rrun) Signal(rtask, rsig); }
static void reader(void)
{
    BYTE b = AllocSignal(-1); rtask = FindTask(0); rsig = 1UL << b; rrun = 1;
    while (!quit) { if (!music_step()) Wait(rsig); }
    music_close(); Forbid(); FreeSignal(b); rrun = 0;                     /* still forbidden until this process is gone */
}
/* --- playing ------------------------------------------------------------------------ */
void sound_fill(int16_t *o) { static int16_t cd[FRAMES * 2]; const int16_t *m = cd_audio(cd, FRAMES) ? cd : 0; if (card) spu_card(o, FRAMES, m); else spu_render(o, FRAMES, m); }
/* the effects on an AmiGUS, by way of its own library: AHI only knows it as something to play a finished stream on */
#define WAVETABLE 2
static int card_open(void)
{
    if (!(AmiGUSBase = OpenLibrary("amigus.library", 1))) { card_says = "amigus.library is not installed"; return 0; }
    card = AmiGUS_FindCard(0); if (!card) { card_says = "no card found"; return 0; }
    if (AmiGUS_ReserveCard(card, WAVETABLE, (APTR)"W3")) { card_says = "another program is using its voices"; card = 0; return 0; }
    spu_cardbase = ((UBYTE **)card)[1]; spu_card_init(); card_says = "playing the effects"; return 1;
}
static void card_close(void) { if (card) { spu_card_stop(); AmiGUS_FreeCard(card, WAVETABLE, (APTR)"W3"); card = 0; } if (AmiGUSBase) { CloseLibrary(AmiGUSBase); AmiGUSBase = 0; } }
static void player(void)
{
    struct MsgPort *p = CreateMsgPort(); struct AHIRequest *r[2]; int i = 0, open = 0, out = 0; ptask = FindTask(0); r[0] = r[1] = 0;
    if (p && (r[0] = CreateIORequest(p, sizeof(struct AHIRequest))) && (r[1] = CreateIORequest(p, sizeof(struct AHIRequest)))) {
        r[0]->ahir_Version = 4; if (!OpenDevice("ahi.device", 0, (struct IORequest *)r[0], 0)) { open = 1; r[1]->ahir_Std.io_Device = r[0]->ahir_Std.io_Device; r[1]->ahir_Std.io_Unit = r[0]->ahir_Std.io_Unit; r[1]->ahir_Version = 4; r[1]->ahir_Private[0] = r[0]->ahir_Private[0]; r[1]->ahir_Private[1] = r[0]->ahir_Private[1]; }
    }
    pstate = open ? 1 : 2; prun = 1;
    if (open) {
        while (!quit) {
            struct AHIRequest *q = r[i], *was = r[i ^ 1]; sound_fill(buf[i]); if (rrun) Signal(rtask, rsig);
            q->ahir_Std.io_Message.mn_Node.ln_Pri = 0; q->ahir_Std.io_Command = CMD_WRITE; q->io_Data = buf[i]; q->io_Length = FRAMES * 4; q->io_Offset = 0; q->ahir_Frequency = 44100; q->ahir_Type = AHIST_S16S; q->ahir_Volume = 0x10000; q->ahir_Position = 0x8000;
            int late = out && CheckIO((struct IORequest *)was); if (late) snd_late++;     /* the last piece ran out before this one was ready */
            q->ahir_Link = out && !late ? was : 0; SendIO((struct IORequest *)q); if (out) { if (WaitIO((struct IORequest *)was)) { out = 2; break; } } out = 1; i ^= 1;
        }
        if (out) for (i = 0; i < 2; i++) if (r[i]->ahir_Std.io_Command == CMD_WRITE && !CheckIO((struct IORequest *)r[i])) { AbortIO((struct IORequest *)r[i]); WaitIO((struct IORequest *)r[i]); }
        CloseDevice((struct IORequest *)r[0]);
    }
    if (out == 2) spu_on = 0;
    if (r[1]) DeleteIORequest(r[1]); if (r[0]) DeleteIORequest(r[0]); if (p) DeleteMsgPort(p); Forbid(); pstate = 3; prun = 0;
}
static int launch(void (*fn)(void), const char *name, int pri) { struct TagItem t[] = { { NPT(3), (ULONG)fn }, { NPT(12), (ULONG)name }, { NPT(13), pri }, { NPT(11), 16384 }, { TAG_DONE, 0 } }; return CreateNewProc(t) != 0; }
int sound_start(void)
{   /* 1 = playing. Otherwise the game runs in silence. */
    int i; if (want_card) card_open(); if (launch(player, "W3 sound", 6)) for (i = 0; i < 500 && !pstate; i++) Delay(1);
    if (pstate != 1) { spu_on = 0; card_close(); return 0; }
    if (launch(reader, "W3 music", 4)) for (i = 0; i < 100 && !rrun; i++) Delay(1); return 1;
}
void sound_stop(void) { quit = 1; while (prun) Delay(1); if (rrun) Signal(rtask, rsig); while (rrun) Delay(1); card_close(); Delay(2); }
