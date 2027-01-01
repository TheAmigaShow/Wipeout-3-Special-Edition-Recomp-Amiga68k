/* The options, before the game starts: a screen of our own in the game's colours and, from your own disc, its lettering (tools/mkfont.py). It comes up
 * when W3 is started from its icon (unless a tooltype says MENU=OFF), or from a Shell without any words. Keys, a pad or the mouse. It opens on the graphics card if there is one, with
 * every line twice, unless AGA was chosen last time. What is chosen goes into SETTINGS. */
#include "menufont.h"
enum { AGA, LOW, WIDE, TALL, NORMAL, HIGH, P800, P1024, PICS }; enum { START, PICTURE, RATE, PLAYERS, SOUND, TRY, QUIT, ROWS };
static struct { UBYTE v[4]; } ch; static int kept;              /* picture, rate, players, sound; was there a file with all of them */
static UBYTE found[PICS], found_card; static int mz, mox, moy, msel; static struct RastPort *mrp;
#define CHOICE(row) ch.v[(row) - PICTURE]
#define VALUE 356                              /* where the choices stand, with an arrow on either side */
static const char *const m_row[ROWS] = { "start game", "picture", "frame rate", "players", "sound", "speed test", "quit" };
static const UBYTE m_y[ROWS] = { 16, 41, 59, 77, 95, 120, 138 }, m_n[4] = { PICS, 3, 3, 2 };
static const char *const m_pic[PICS] = { "aga", "low", "wide", "tall", "normal", "high", "800/600", "1024/768" }, *const m_word[PICS] = { "AGA", "LOW", "WIDE", "TALL", "NORMAL", "HIGH", "800", "1024" };
static const char *const m_rate[3] = { "25", "30", "uncapped" }, *const m_play[3] = { "one", "two", "two pads" }, *const m_snd[2] = { "ahi", "amigus" };
static const char *const *const m_val[4] = { m_pic, m_rate, m_play, m_snd };
static const char *const s_rate[3] = { "RATE 25\n", "RATE 30\n", "RATE 0 \n" }, *const s_play[3] = { "ONE", "TWO", "PADS" }, *const s_snd[2] = { "AHI", "AMIGUS" };
/* --- the choices, in W3's own variables and in the file ---------------------- */
static void from_state(void)
{
    CHOICE(PICTURE) = want == 4 ? AGA : want == 2 ? LOW : want == 1 ? tall ? TALL : WIDE : want == 3 ? gpu_hw == 1024 ? P1024 : gpu_hw == 800 ? P800 : HIGH : NORMAL;
    CHOICE(RATE) = pace_rate == 25 ? 0 : pace_rate ? 1 : 2; CHOICE(PLAYERS) = seats; CHOICE(SOUND) = want_card != 0;
}
static void to_state(void)
{
    word(m_word[CHOICE(PICTURE)]); typed = 0; pace_rate = CHOICE(RATE) == 0 ? 25 : CHOICE(RATE) == 1 ? 30 : 0; seats = CHOICE(PLAYERS); want_card = CHOICE(SOUND);
}
static void load_settings(void)
{
    BPTR f = Open(SETTINGS, 1005); static char b[200]; long n; char *p; int i; if (!f) return; n = Read(f, b, 199); Close(f); if (n < 7) return; b[n] = 0;
    if (rate < 0 && !testvb) { pace_rate = b[5] == '3' ? 30 : b[5] == '0' ? 0 : 25; CHOICE(RATE) = b[5] == '3' ? 1 : b[5] == '0' ? 2 : 0; }      /* "RATE 25", 30 or 0 comes first, and is all there was in the earliest versions */
    for (p = b; *p; ) { char *q = p, *v = 0, e; while (*q && *q != '\n') { if (*q == ' ' && !v) v = q + 1; q++; } e = *q; *q = 0;
        if (v) { if (*p == 'S' && p[1] == 'C') { for (i = 0; i < PICS; i++) if (!strcmp(v, m_word[i])) { CHOICE(PICTURE) = i; kept = 1; } } else if (*p == 'P') { for (i = 0; i < 3; i++) if (!strcmp(v, s_play[i])) CHOICE(PLAYERS) = i; } else if (*p == 'S') CHOICE(SOUND) = *v == 'A' && v[1] == 'M'; }
        if (!e) break; p = q + 1; }
}
static void saved(void) { from_state(); load_settings(); to_state(); }
static void save_settings(void)
{
    BPTR f; char b[120]; CHOICE(RATE) = pace_rate == 25 ? 0 : pace_rate ? 1 : 2; sprintf_(b, "%s", s_rate[CHOICE(RATE)]);
    if (kept) sprintf_(b, "%sSCREEN %s\nPLAYERS %s\nSOUND %s\n", s_rate[CHOICE(RATE)], m_word[CHOICE(PICTURE)], s_play[CHOICE(PLAYERS)], s_snd[CHOICE(SOUND)]);
    if ((f = Open(SETTINGS, 1006))) { Write(f, b, strlen(b)); Close(f); }
}
/* --- drawing: 640 across, 256 lines, which may each be shown twice ------------ */
enum { GROUND, BLACK, WHITE, DIM = 3, SKY = 7, FAINT = 9 };
static void rect(int x, int y, int w, int h, int pen) { SetAPen(mrp, pen); RectFill(mrp, mox + x, moy + y * mz, mox + x + w - 1, moy + (y + h) * mz - 1); }
static int letters_(const Glyph *f, const UBYTE *dots, int h, int zx, int gap, int sp, int x, int y, const char *t, int ink)
{   /* ink: 0 black, 1 white, 2 greyed out. Each has pens for its shades on the ground */
    static const UBYTE pen[3][4] = { { 0, 3, 4, 1 }, { 0, 5, 6, 2 }, { 0, 9, 9, 3 } };
    for (; *t; t++) { const Glyph *g = f + (*t & 127); const UBYTE *q = dots + g->at; int i, j; if (!g->w) { x += sp; continue; }
        for (j = 0; j < h; j++) for (i = 0; i < g->w; i++) { int k = *q++, a = i; if (!k) continue; while (i + 1 < g->w && *q == k) { i++; q++; } rect(x + a * zx, y + j, (i - a + 1) * zx, 1, pen[ink][k]); } x += g->w * zx + gap; }
    return x;
}
static int big(int x, int y, const char *t, int ink) { return letters_(large, large_dots, 17, 2, 4, 20, x, y, t, ink); }
static void text(int x, int y, const char *t, int ink) { letters_(small, small_dots, 9, 1, 1, 5, x, y, t, ink); }
static int usable(void) { return found[CHOICE(PICTURE)]; }
static void draw_row(int i)
{
    int y = m_y[i], on = i == msel, x, n; rect(36, y, 604, 17, GROUND); big(40, y, m_row[i], (i == START || i == TRY) && !usable() ? 2 : on); if (i < PICTURE || i > SOUND) return;
    x = big(VALUE, y, m_val[i - PICTURE][CHOICE(i)], (i == PICTURE && !usable()) || (i == SOUND && CHOICE(i) && !found_card) ? 2 : on);
    if (on) for (n = 0; n < 5; n++) { rect(VALUE - 24 + n * 2, y + 8 - n, 2, 2 * n + 1, WHITE); rect(x + 14 - n * 2, y + 8 - n, 2, 2 * n + 1, WHITE); }
}
static void draw_box(void)
{
    static const char *const pic[PICS][3] = { { "AGA   320x256", "The Amiga's own chips. Races in", "HAM8, menus in 256 colours." }, { "LOW   320x256", "Drawn at that size and shown", "dot for dot." }, { "WIDE   512x256", "The size the game was made for,", "dot for dot." }, { "TALL   512x384", "As WIDE, with every second line", "shown twice." },
        { "NORMAL   640x480", "The game's own 512x256,", "stretched to fill the screen." }, { "HIGH   640x480", "A true 640x480: finer edges,", "nothing stretched." }, { "800x600", "As HIGH, and finer still.", "" }, { "1024x768", "The finest. The lettering fits", "this size exactly." } };
    static const UBYTE load[PICS] = { 4, 3, 3, 3, 3, 4, 5, 7 };
    static const char *const rates[3][3] = { { "25 PICTURES A SECOND", "As on a PlayStation.", "" }, { "30 PICTURES A SECOND", "For a screen at 60 Hz.", "" }, { "UNCAPPED", "As many as your Amiga can make,", "up to one for each refresh." } };
    static const char *const plays[3][3] = { { "ONE PLAYER", "The keys, or a pad in port 2.", "" }, { "TWO PLAYERS", "One on the keys, the other on a", "pad in port 2." }, { "TWO PLAYERS, TWO PADS", "Pads in port 2 and in port 1,", "where the mouse goes." } };
    static const char *const snds[2][3] = { { "AHI", "All sound through AHI, unit 0.", "" }, { "AMIGUS", "Effects on the card's own", "voices, without reverb." } };
    const char *const *t; const char *r1 = 0, *r2 = 0, *four[3]; static char a[60], b[60]; int p = CHOICE(PICTURE), l = 52, r = 384, y = 172, i; const char *have = p == AGA ? found[p] ? "AGA chips: found" : "AGA chips: missing" : found[NORMAL] ? found[p] ? "Graphics card: found" : "Screen mode: missing" : "Graphics card: missing";
    rect(44, 165, 540, 7, GROUND); rect(44, 172, 554, 41, GROUND);
    switch (msel) {
    case START: sprintf_(a, "%s, %s,", m_word[p], CHOICE(RATE) == 2 ? "uncapped" : CHOICE(RATE) ? "30 pictures a second" : "25 pictures a second"); sprintf_(b, "%s, sound by %s.", CHOICE(PLAYERS) ? "two players" : "one player", CHOICE(SOUND) && found_card ? "AmiGUS" : "AHI"); four[0] = "WIPEOUT 3 SPECIAL EDITION"; four[1] = a; four[2] = b; t = four; r1 = "Disc image: found"; r2 = have; break;
    case PICTURE: t = pic[p]; r1 = have; r2 = "Processor load"; break;
    case RATE: t = rates[CHOICE(RATE)]; if (p == AGA && CHOICE(RATE) == 1) { four[0] = t[0]; four[1] = "The AGA picture is at 50 Hz, so"; four[2] = "25 or UNCAPPED looks smoother."; t = four; } r1 = "The race runs at the"; r2 = "same speed in all."; break;
    case PLAYERS: t = plays[CHOICE(PLAYERS)]; r1 = "CD32 pads and plain"; r2 = "joysticks both work."; break;
    case SOUND: t = snds[CHOICE(SOUND)]; if (CHOICE(SOUND)) { r1 = found_card ? "AmiGUS: found" : "AmiGUS: missing"; if (!found_card) r2 = "AHI will be used."; } else r1 = "AHI 4 or later"; break;
    case TRY: four[0] = "SPEED TEST"; four[1] = "Plays itself for a minute, then"; four[2] = "shows how fast it ran and quits."; t = four; r1 = have; break;
    default: four[0] = "QUIT"; four[1] = "Back to where you came from."; four[2] = ""; t = four; }
    text(l, y, t[0], 1); text(l, y + 14, t[1], 0); text(l, y + 25, t[2], 0); rect(370, y, 1, 36, BLACK); if (r1) text(r, y, r1, 0); if (r2) text(r, y + 14, r2, 0);
    if (msel == PICTURE) for (i = 0; i < 7; i++) rect(r + i * 28, y + 28, 23, 8, i < load[p] ? SKY : FAINT);
}
static void draw_all(void)
{
    int i; for (i = 0; i < ROWS; i++) draw_row(i);
    rect(40, 164, 544, 1, BLACK); rect(40, 213, 560, 1, BLACK); rect(40, 164, 2, 50, BLACK); rect(598, 172, 2, 42, BLACK); for (i = 0; i < 8; i++) rect(584 + i * 2, 164 + i, 2, 1, BLACK); draw_box();
    text(40, 222, "Arrows or pad: choose.   Return or red button: start.   Esc: quit.", 0);      /* the last line is 230 */
}
/* --- the screen ------------------------------------------------------------- */
static void look_around(ULONG *id, long *w, long *h)
{   /* what there is. The mode to show the menu in: a graphics card's 640x480, as the game will use it */
    long a, b; int i; found[AGA] = has_aga(); *w = 640; *h = 480; *id = find_mode(w, h); i = *id != INVALID_ID; found[LOW] = found[WIDE] = found[TALL] = found[NORMAL] = i; a = 640; b = 480; found[HIGH] = i && *w == 640 && *h >= 480 && *h <= 520;
    for (i = P800; i <= P1024; i++) { long x = a = i == P800 ? 800 : 1024, y = b = i == P800 ? 600 : 768; found[i] = found[NORMAL] && find_mode(&a, &b) != INVALID_ID && a == x && b >= y && b <= y + 40; }
    if ((AmiGUSBase = OpenLibrary("amigus.library", 1))) { found_card = AmiGUS_FindCard(0) != 0; CloseLibrary(AmiGUSBase); AmiGUSBase = 0; }
    if (found[NORMAL]) { *w = 640; *h = 480; find_mode(w, h); }      /* leaves the kind of library and the depth as they belong to this one */
}
#define RGB3(r, g, b) (r) * 0x01010101UL, (g) * 0x01010101UL, (b) * 0x01010101UL
/* 1: go on with what was chosen; 0: quit */
static int menu(void)
{
    static const ULONG col[] = { 16UL << 16, RGB3(0x6B,0x63,0x59), RGB3(0x0C,0x0C,0x0C), RGB3(0xE2,0xDE,0xD2), RGB3(0x4B,0x46,0x3F), RGB3(0x2B,0x29,0x25), RGB3(0x93,0x8C,0x81), RGB3(0xBA,0xB5,0xA9), RGB3(0x50,0xB8,0xF8), RGB3(0xFF,0x9A,0x10), RGB3(0x5A,0x53,0x4A), RGB3(0,0,0), RGB3(0,0,0), RGB3(0,0,0), RGB3(0,0,0), RGB3(0,0,0), RGB3(0,0,0),
        3UL << 16 | 17, RGB3(0xE2,0xDE,0xD2), RGB3(0x0C,0x0C,0x0C), RGB3(0x50,0xB8,0xF8), 0 };
    ULONG id; long w, h, d = 4; struct Screen *s = 0; struct Window *win_ = 0; UWORD *none; int r = -1, was = 0, held = 0, shown_ = 0, n; struct IntuiMessage *m;
    GfxBase = OpenLibrary("graphics.library", 39); IntuitionBase = OpenLibrary("intuition.library", 39); if (!GfxBase || !IntuitionBase) return 1;      /* open_screen() says what is wrong */
    P96Base = OpenLibrary("Picasso96API.library", 2); CyberGfxBase = P96Base ? 0 : OpenLibrary("cybergraphics.library", 40); none = AllocMem(16, MEMF_CHIP | MEMF_CLEAR);
    look_around(&id, &w, &h); if (!kept && !(preset && usable())) CHOICE(PICTURE) = found[HIGH] ? HIGH : found[NORMAL] ? NORMAL : found[AGA] ? AGA : NORMAL;      /* the first time */
    if (found[NORMAL] && w >= 640 && h >= 440 && !(CHOICE(PICTURE) == AGA && found[AGA])) { d = colours; mz = 2; mox = (w - 640) / 2; moy = (h - 430) / 2 - 32; } else { id = PAL_MONITOR_ID | 0x8000; if (ModeNotAvailable(id)) goto out; w = 640; h = 256; mz = 1; mox = 0; moy = 4; }
    { struct TagItem t[] = { { SA_Width, w }, { SA_Height, h }, { SA_Depth, d }, { SA_DisplayID, id }, { SA_Type, CUSTOMSCREEN }, { SA_Quiet, TRUE }, { SA_ShowTitle, FALSE }, { SA_Draggable, FALSE }, { SA_Exclusive, TRUE }, { SA_AutoScroll, FALSE }, { TAG_DONE, 0 } }; s = OpenScreenTagList(0, t); } if (!s) goto out; LoadRGB32(&s->ViewPort, col);
    { struct TagItem t[] = { { WA_CustomScreen, (ULONG)s }, { WA_Left, 0 }, { WA_Top, 0 }, { WA_Width, w }, { WA_Height, h }, { WA_Backdrop, TRUE }, { WA_Borderless, TRUE }, { WA_Activate, TRUE }, { WA_RMBTrap, TRUE }, { WA_SimpleRefresh, TRUE }, { WA_NoCareRefresh, TRUE }, { WA_Dummy + 35, TRUE }, { WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | 0x10 }, { TAG_DONE, 0 } }; win_ = OpenWindowTagList(0, t); } if (!win_) goto out;
    if (none) SetPointer(win_, none, 1, 16, 0, 0); mrp = win_->RPort; SetDrMd(mrp, 0); SetAPen(mrp, GROUND); RectFill(mrp, 0, 0, w - 1, h - 1); msel = START; draw_all(); LowLevelBase = OpenLibrary("lowlevel.library", 39);
    while (r < 0) {
        enum { UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, GO = 16, ESC = 32 }; int act = 0, now = 0, old = msel; WaitTOF();
        while ((m = (struct IntuiMessage *)GetMsg(win_->UserPort))) {
            ULONG cl = m->Class; int c = m->Code, x = ((WORD *)m)[16] - mox, y = (((WORD *)m)[17] - moy) / mz; ReplyMsg((struct Message *)m);
            if (cl == IDCMP_RAWKEY) act |= c == 0x4C ? UP : c == 0x4D ? DOWN : c == 0x4F ? LEFT : c == 0x4E ? RIGHT : c == 0x44 || c == 0x43 || c == 0x40 ? GO : c == 0x45 ? ESC : 0;
            else if (cl == 0x10) { if (!shown_) { ClearPointer(win_); shown_ = 1; } }
            else if (c == 0x68) for (n = 0; n < ROWS; n++) if (y >= m_y[n] && y < m_y[n] + 17) { msel = n; act |= n < PICTURE || n > SOUND ? GO : x >= VALUE - 8 ? RIGHT : x >= VALUE - 32 ? LEFT : 0; }
        }
        if (LowLevelBase) { ULONG j = ReadJoyPort(1); if (j >> 28 == 1 || j >> 28 == 3) now = (j >> 3 & 1) * UP | (j >> 2 & 1) * DOWN | (j >> 1 & 1) * LEFT | (j & 1) * RIGHT | ((j >> 22 & 1) | (j >> 28 == 1 && j >> 17 & 1)) * GO; }
        if (now && now == was) { if (++held > 20 && held % 6 == 0) act |= now & 15; } else { held = 0; act |= now & ~was; } was = now;      /* held down: again and again */
        if (act & UP) msel = (msel + ROWS - 1) % ROWS; if (act & DOWN) msel = (msel + 1) % ROWS;
        if (act & (LEFT | RIGHT) && msel >= PICTURE && msel <= SOUND) { n = m_n[msel - PICTURE]; CHOICE(msel) = (CHOICE(msel) + (act & LEFT ? n - 1 : 1)) % n; draw_row(msel); if (msel == PICTURE) { draw_row(START); draw_row(TRY); } draw_box(); }
        if (msel != old) { draw_row(old); draw_row(msel); draw_box(); }
        if (act & ESC || (act & GO && msel == QUIT)) r = 0; else if (act & GO) { if (usable()) { r = 1; if (msel == TRY) testvb = 2700; } else if (msel != PICTURE) { old = msel; msel = PICTURE; draw_row(old); draw_row(msel); draw_box(); } }      /* not with a picture that can't be shown: there */
    }
    for (n = 0; n < 50 && LowLevelBase && ReadJoyPort(1) >> 22 & 1; n++) WaitTOF();      /* the game should not see this press as well */
out:
    if (win_) { ClearPointer(win_); while ((m = (struct IntuiMessage *)GetMsg(win_->UserPort))) ReplyMsg((struct Message *)m); CloseWindow(win_); } if (s) CloseScreen(s); if (none) FreeMem(none, 16);
    if (LowLevelBase) CloseLibrary(LowLevelBase); if (P96Base) CloseLibrary(P96Base); if (CyberGfxBase) CloseLibrary(CyberGfxBase); CloseLibrary(IntuitionBase); CloseLibrary(GfxBase); LowLevelBase = P96Base = CyberGfxBase = IntuitionBase = GfxBase = 0;
    if (r) { to_state(); if (r > 0) { kept = 1; save_settings(); } } return r != 0;      /* if there was no menu to be had, the game starts as it is */
}
