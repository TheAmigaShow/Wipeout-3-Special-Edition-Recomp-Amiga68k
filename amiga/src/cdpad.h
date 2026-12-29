/* A CD32 pad as a PlayStation one, each button doing what the one in the same place does there: red = Cross (bottom),
 * blue = Circle (right), yellow = Triangle (top), green = Square (left). The side buttons are L2 / R2, the airbrakes.
 * That leaves Play for the other three. Outside a race it is Start. In a race a tap is Start (pause), and holding it is
 * R1 (hyperthrust), or L1 (rear view) with the left side button. The thumb has to leave red for it, so if red was down
 * it stays down until the thumb is back. j is what ReadJoyPort() gives; call this once a blank for each port. */
#define PLAY_HOLD 10                           /* blanks: a fifth of a second */
static uint32_t cdpad(int port, uint32_t j, int race)
{
    static const uint8_t map[10][2] = { { 3, 4 }, { 0, 5 }, { 2, 6 }, { 1, 7 }, { 22, 14 }, { 23, 13 }, { 21, 12 }, { 20, 15 }, { 18, 8 }, { 19, 9 } };
    static struct { uint8_t down, red, used, start, ago; } st[2]; uint32_t v = 0, t = j >> 28; int i, s = port & 1, play;
    if (t != 1 && t != 3) { st[s].down = st[s].start = 0; return 0; }      /* a pad or a joystick, not a mouse or nothing */
    for (i = 0; i < 10; i++) if (j >> map[i][0] & 1) v |= 1u << map[i][1];
    play = t == 1 && (j >> 17 & 1);
    if (!race) { st[s].start = st[s].down = st[s].ago = 0; st[s].used = play; return play ? v | 8 : v; }
    if (v >> 14 & 1) st[s].ago = PLAY_HOLD; else if (st[s].ago && !(play && st[s].red)) st[s].ago--;      /* red a moment ago still counts: the thumb needs time to move */
    if (play) {
        if (!st[s].down) st[s].red = st[s].ago != 0; if (st[s].down < 255) st[s].down++;
        if (st[s].red) v |= 1u << 14;
        if (v & 1u << 8) { st[s].used = 1; v = (v & ~(1u << 8)) | 1u << 10; } else if (st[s].down > PLAY_HOLD && !st[s].used) v |= 1u << 11;
    } else { if (st[s].down && st[s].down <= PLAY_HOLD && !st[s].used) st[s].start = 8; st[s].down = st[s].used = 0; if (st[s].red && st[s].ago) v |= 1u << 14; else st[s].red = 0; }
    if (st[s].start) { st[s].start--; v |= 8; }
    return v;
}
