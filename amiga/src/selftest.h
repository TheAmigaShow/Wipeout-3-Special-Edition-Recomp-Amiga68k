/* deterministic checks shared by host and Amiga builds */
static uint32_t st_s; static uint32_t st_r(void) { st_s ^= st_s << 13; st_s ^= st_s >> 17; st_s ^= st_s << 5; return st_s; }
static uint32_t selftest_gte(int n)
{
    static CPUState c; static const uint32_t ops[] = { 0x0280030, 0x0180001, 0x1400006, 0x158002D, 0x168002E, 0x118043F, 0x0780010, 0x0E80413, 0x0486012, 0x0406012, 0x178000C, 0x0B8003E };
    uint32_t h = 2166136261u; int i, r; st_s = 0x2116F720;
    for (i = 0; i < n; i++) {
        int m = i % 3;
        for (r = 0; r < 31; r++) { uint32_t v = st_r(), w = st_r(); if (m) { v = (int32_t)v >> (v & 31); w = (int32_t)w >> (w & 31); } if (m == 2 && r < 24) { w &= 0x1FFF1FFF; if (r < 6) v &= 0x0FFF0FFF; } lg_write_data(&c, r, v); lg_write_ctrl(&c, r, w); }
        switch (i % 12) {
#define X(k, v) case k: GTE_CMD(&c, v); break;
        X(0, 0x0280030) X(1, 0x0180001) X(2, 0x1400006) X(3, 0x158002D) X(4, 0x168002E) X(5, 0x118043F) X(6, 0x0780010) X(7, 0x0E80413) X(8, 0x0486012) X(9, 0x0406012) X(10, 0x178000C) X(11, 0x0B8003E)
        }
        for (r = 0; r < 32; r++) { h = (h ^ lg_read_data(&c, r)) * 16777619u; h = (h ^ lg_read_ctrl(&c, r)) * 16777619u; }
    }
    return h;
}
static uint32_t hash_vram(int y0, uint32_t h) { int x, y; for (y = 0; y < 240; y++) for (x = 0; x < 512; x++) h = (h ^ vram[y0 + y][x]) * 16777619u; return h; }
