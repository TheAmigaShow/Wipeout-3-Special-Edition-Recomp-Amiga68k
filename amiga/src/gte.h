/* Geometry unit (GTE) in 32-bit integer maths. See gte.c. */
#ifndef LEAN_GTE_H
#define LEAN_GTE_H
void lg_rtps(CPUState *, uint32_t), lg_rtpt(CPUState *, uint32_t), lg_rtps_std(CPUState *), lg_rtpt_std(CPUState *);
void lg_nclip(CPUState *), lg_avsz3(CPUState *), lg_avsz4(CPUState *), lg_other(CPUState *, uint32_t);
/* sf=1, lm=0 is what nearly every game uses for RTPS/RTPT: give it its own code. */
AINL void GTE_CMD(CPUState *c, uint32_t cmd)
{
    switch (cmd & 0x3F) {
    case 0x01: if ((cmd & 0x80400) == 0x80000) lg_rtps_std(c); else lg_rtps(c, cmd); break;
    case 0x30: if ((cmd & 0x80400) == 0x80000) lg_rtpt_std(c); else lg_rtpt(c, cmd); break;
    case 0x06: lg_nclip(c); break;
    case 0x2D: lg_avsz3(c); break;
    case 0x2E: lg_avsz4(c); break;
    default: lg_other(c, cmd);
    }
}
/* What the rotation matrix is like: 0 = no row can make a sum that leaves 32 bits, 1 = it has changed, 2 = one can. The game's never do */
extern int gte_rot;
#define GTE_ROT(r, v) (cpu->gte_ctrl[r] = (v), gte_rot = 1)
AINL uint32_t lg_lz(uint32_t v) { if (v & 0x80000000u) v = ~v; return v ? (uint32_t)clz(v) : 32; }
AINL uint32_t lg_c5(uint32_t v) { int32_t i = (int16_t)v >> 7; return i < 0 ? 0 : i > 31 ? 31 : i; }
AINL uint32_t lg_read_data(CPUState *c, int r)
{
    uint32_t *d = c->gte_data;
    switch (r) {
    case 1: case 3: case 5: case 7: case 16: case 17: case 18: case 19: return d[r] & 0xFFFF;
    case 8: case 9: case 10: case 11: return (uint32_t)(int32_t)(int16_t)d[r];
    case 15: return d[14];
    case 23: return 0;
    case 28: case 29: return lg_c5(d[9]) | (lg_c5(d[10]) << 5) | (lg_c5(d[11]) << 10);
    case 31: return lg_lz(d[30]);
    default: return d[r];
    }
}
AINL uint32_t lg_read_ctrl(CPUState *c, int r)
{
    switch (r) {
    case 4: case 12: case 20: case 26: return c->gte_ctrl[r] & 0xFFFF;
    case 27: case 29: case 30: return (uint32_t)(int32_t)(int16_t)c->gte_ctrl[r];
    default: return c->gte_ctrl[r];
    }
}
AINL void lg_write_data(CPUState *c, int r, uint32_t v)
{
    uint32_t *d = c->gte_data;
    switch (r) {
    case 1: case 3: case 5: case 7: case 16: case 17: case 18: case 19: d[r] = v & 0xFFFF; break;
    case 8: case 9: case 10: case 11: d[r] = (uint32_t)(int32_t)(int16_t)v; break;
    case 15: d[12] = d[13]; d[13] = d[14]; d[14] = v; break;
    case 23: case 29: case 31: break;
    case 28: d[9] = (v & 31) << 7; d[10] = ((v >> 5) & 31) << 7; d[11] = ((v >> 10) & 31) << 7; break;
    default: d[r] = v;
    }
}
AINL void lg_write_ctrl(CPUState *c, int r, uint32_t v)
{
    switch (r) {
    case 4: case 12: case 20: case 26: v &= 0xFFFF; break;
    case 27: case 29: case 30: v = (uint32_t)(int32_t)(int16_t)v; break;
    case 31: v &= 0x7FFFF000u; break;
    }
    c->gte_ctrl[r] = v; if (r < 5) gte_rot = 1;
}
#endif
