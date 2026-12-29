/* the memory card's file calls, tried the way a game would */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../src/hw.h"
#include "../src/card.h"
static int bad; static uint32_t evs[8], nev; static CPUState c;
void bios_deliver(CPUState *cpu, uint32_t cls, uint32_t spec) { evs[nev++ & 7] = spec; (void)cls; }
void *host_alloc(unsigned long n) { return calloc(1, n); } void *hf_open(const char *n) { return fopen(n, "rb"); } long hf_read(void *f, uint32_t p, void *b, long n) { fseek(f, p, 0); return fread(b, 1, n, f); }
uint32_t hf_size(void *f) { fseek(f, 0, 2); return ftell(f); } void hf_close(void *f) { fclose(f); } int hf_save(const char *n, const void *b, long k) { FILE *f = fopen(n, "wb"); fwrite(b, 1, k, f); fclose(f); return 1; }
#define T(x) do { if (!(x)) { bad++; printf("line %d: " #x "\n", __LINE__); } } while (0)
static void str(uint32_t a, const char *s) { do WB(a++, *s); while (*s++); }
#define B(f, a, b, d) card_bios(&c, f, a, b, d)
int main(int ac, char **av)
{
    uint32_t i, h, N = 0x1000, D = 0x2000, S = 0x4000, L = 0x20000; char q[32]; static uint32_t want[4096];
    if (ac > 1) { B(0xAAB, 0, 0, 0); str(N, "bu00:*"); for (i = B(0xB42, N, D, 0); i; i = B(0xB43, D, 0, 0)) { for (h = 0; h < 20; h++) q[h] = RB(D + h); q[20] = 0; printf("%s %u bytes\n", q, RW(D + 24)); } return 0; }
    remove("W3-card1.mcd"); B(0xAAB, 0, 0, 0); T(evs[0] == 0x2000); B(0xB4E, 0, 63, 0); T(evs[1] == 4); B(0xAAC, 0, 0, 0); T(evs[2] == 4); B(0xAAB, 0, 0, 0); T(evs[3] == 4); B(0xAAB, 16, 0, 0); T(evs[4] == 0x100);
    str(N, "bu00:*"); T(!B(0xB42, N, D, 0)); str(N, "bu00:BESCES-02845A"); T(B(0xB32, N, 1, 0) == ~0u); T(B(0xB32, N, 16 << 16 | 0x200, 0) == ~0u);
    h = B(0xB32, N, 2 << 16 | 0x200, 0); T(h != ~0u); B(0xB36, h, 0, 0); T(B(0xB32, N, 1 << 16 | 0x200, 0) == ~0u); for (i = 0; i < 4096; i++) WW(S + i * 4, want[i] = rand()); h = B(0xB32, N, 2, 0); T(B(0xB35, h, S, 16384) == 16384); T(B(0xB35, h, S, 128) == 0); B(0xB36, h, 0, 0);
    h = B(0xB32, N, 0x8001, 0); nev = 0; T(B(0xB34, h, L, 16384) == 0); T(evs[0] == 4); for (i = 0; i < 4096; i++) if (RW(L + i * 4) != want[i]) break; T(i == 4096); B(0xB36, h, 0, 0);
    for (i = 0; i < 13; i++) { sprintf(q, "bu00:FILE%u", i); str(N, q); h = B(0xB32, N, 1 << 16 | 0x200, 0); T(h != ~0u); B(0xB36, h, 0, 0); } str(N, "bu00:ONEMORE"); T(B(0xB32, N, 1 << 16 | 0x200, 0) == ~0u); str(N, "bu00:FILE?"); h = 0; for (i = B(0xB42, N, D, 0); i; i = B(0xB43, D, 0, 0)) h++; T(h == 10);
    str(N, "bu00:BESCES-02845A"); T(B(0xB45, N, 0, 0) == 1); T(B(0xB45, N, 0, 0) == 0); str(N, "bu00:THREE"); T(B(0xB32, N, 3 << 16 | 0x200, 0) == ~0u); h = B(0xB32, N, 2 << 16 | 0x200, 0); T(h != ~0u); T(B(0xB35, h, S, 128) == 128); B(0xB36, h, 0, 0);
    { FILE *f = fopen("W3-card1.mcd", "rb"); static uint8_t m[131073]; T(fread(m, 1, 131073, f) == 131072); T(m[0] == 'M' && m[1] == 'C' && m[127] == 0x0E); for (i = 0; i < 16; i++) { uint8_t x = 0; for (h = 0; h < 127; h++) x ^= m[i * 128 + h]; T(x == m[i * 128 + 127]); } }
    str(N, "bu00:"); T(B(0xB41, N, 0, 0) == 1); str(N, "bu00:*"); T(!B(0xB42, N, D, 0)); printf("memory card: %d problems\n", bad); return bad != 0;
}
