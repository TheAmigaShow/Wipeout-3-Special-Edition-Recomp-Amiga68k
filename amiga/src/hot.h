/* memory and interrupts for the routines made by tools/hot.py. The number at the front of an address is a constant:
 * K = the whole address is known, A = the register is known to be word-aligned, U = it is not. R is the block that
 * holds RAM and, 8 MB up, the scratchpad; the low 24 bits of a guest address are the place in it. */
#ifndef HOT_H
#define HOT_H
#ifdef HOT_CHECK
void hot_bad(const char *what, uint32_t a, int line);
#define HOT_KNOW(x) do { if (!(x)) hot_bad(#x, 0, __LINE__); } while (0)
AINL uint32_t hck(uint32_t a, int o, int al, int line) { uint32_t p = PHYS(a + o); if (!(p < RAM_SIZE || p - 0x1F800000u < 1024)) hot_bad("address", a + o, line); if (al && a & 3) hot_bad("alignment", a, line); return a; }
#define HA(r, o) ((hck(r, o, 1, __LINE__) & 0xFFFFFFu) + (o))
#define HU(r, o) ((hck(r, o, 0, __LINE__) & 0xFFFFFFu) + (o))
#define HK(k, r, v) (hck(r, 0, 0, __LINE__) != (v) ? (hot_bad("constant", r, __LINE__), 0) : (k))
#else
#define HOT_KNOW(x) ((void)0)
#define HA(r, o) (((r) & 0xFFFFFFu) + (o))
#define HU(r, o) (((r) & 0xFFFFFFu) + (o))
#define HK(k, r, v) (k)
#endif
#ifdef SIM_TIME
#define HOT_IRQ (UNLIKELY(ps_irq) || UNLIKELY((int32_t)(ps_blk - ps_next) >= 0))
#else
#define HOT_IRQ UNLIKELY(ps_irq)
#endif
#define HOT_BASE ps_ram
#define M32(p) (*(u32a *)(R + (p)))
#define M16(p) (*(u16a *)(R + (p)))
#define M8(p) (R[p])
/* swapping the halves of a word: on the whole address, or on the constant alone when the register is aligned */
#define O2(o) (((o) & ~3) + (((o) & 3) ^ SW2))
#define O1(o) (((o) & ~3) + (((o) & 3) ^ SW1))
#define KRW(k, r, v) M32(HK(k, r, v))
#define KRH(k, r, v) M16(HK(O2(k), r, v))
#define KRB(k, r, v) M8(HK(O1(k), r, v))
#define KWW(k, r, v, x) (M32(HK(k, r, v)) = (x))
#define KWH(k, r, v, x) (M16(HK(O2(k), r, v)) = (x))
#define KWB(k, r, v, x) (M8(HK(O1(k), r, v)) = (x))
#define ARW(r, o) M32(HA(r, o))
#define ARH(r, o) M16(HA(r, O2(o)))
#define ARB(r, o) M8(HA(r, O1(o)))
#define AWW(r, o, x) (M32(HA(r, o)) = (x))
#define AWH(r, o, x) (M16(HA(r, O2(o))) = (x))
#define AWB(r, o, x) (M8(HA(r, O1(o))) = (x))
#define URH(r, o) M16(HU(r, o) ^ SW2)
#define URB(r, o) M8(HU(r, o) ^ SW1)
#define UWH(r, o, x) (M16(HU(r, o) ^ SW2) = (x))
#define UWB(r, o, x) (M8(HU(r, o) ^ SW1) = (x))
/* GCC 13 for the 68k can go wrong with a half of something it keeps on the stack when that goes to an address register: it
 * takes the value from d0 although a call has been made since. Asking for a data register avoids it; tools/lint68.py looks for it */
#ifdef __mc68000__
#define SEXT(x) ({ int32_t t_ = (int16_t)(x); __asm__("" : "+d"(t_)); (uint32_t)t_; })
#else
#define SEXT(x) ((uint32_t)(int32_t)(int16_t)(x))
#endif
/* unaligned words. Nearly always offset 2 of a word: the 24-bit link of a drawing command */
AINL uint32_t hlwl(uint8_t *R, uint32_t p, uint32_t r) { uint32_t s = 24 - 8 * (p & 3), w; if (__builtin_expect(s == 8, 1)) return (r & 0xFF) | M32(p - 2) << 8; w = M32(p & ~3u); return s ? (r & ((1u << s) - 1)) | (w << s) : w; }
AINL uint32_t hlwr(uint8_t *R, uint32_t p, uint32_t r) { uint32_t s = 8 * (p & 3), w = M32(p & ~3u); return s ? (r & ~(0xFFFFFFFFu >> s)) | (w >> s) : w; }
AINL void hswl(uint8_t *R, uint32_t p, uint32_t r) { uint32_t s = 24 - 8 * (p & 3), b = p & ~3u; if (__builtin_expect(s == 8, 1)) { M32(p - 2) = (M32(p - 2) & 0xFF000000u) | r >> 8; return; } M32(b) = s ? (M32(b) & ~(0xFFFFFFFFu >> s)) | (r >> s) : r; }
AINL void hswr(uint8_t *R, uint32_t p, uint32_t r) { uint32_t s = 8 * (p & 3), b = p & ~3u; M32(b) = s ? (M32(b) & ((1u << s) - 1)) | (r << s) : r; }
/* aligned register: the shift is a constant, so say so */
#define AL3(r, o, f, x) ({ uint32_t q_ = HA(r, (o) & ~3); f(R, q_, (o) & 3, x); })
AINL uint32_t clwl(uint8_t *R, uint32_t b, int k, uint32_t r) { int s = 24 - 8 * k; return s ? (r & ((1u << s) - 1)) | (M32(b) << s) : M32(b); }
AINL uint32_t clwr(uint8_t *R, uint32_t b, int k, uint32_t r) { int s = 8 * k; return s ? (r & ~(0xFFFFFFFFu >> s)) | (M32(b) >> s) : M32(b); }
AINL void cswl(uint8_t *R, uint32_t b, int k, uint32_t r) { int s = 24 - 8 * k; M32(b) = s ? (M32(b) & ~(0xFFFFFFFFu >> s)) | (r >> s) : r; }
AINL void cswr(uint8_t *R, uint32_t b, int k, uint32_t r) { int s = 8 * k; M32(b) = s ? (M32(b) & ((1u << s) - 1)) | (r << s) : r; }
#define ALWL(r, o, x) AL3(r, o, clwl, x)
#define ALWR(r, o, x) AL3(r, o, clwr, x)
#define ASWL(r, o, x) AL3(r, o, cswl, x)
#define ASWR(r, o, x) AL3(r, o, cswr, x)
#define KLWL(k, r, v, x) clwl(R, HK((k) & ~3u, r, v), (k) & 3, x)
#define KLWR(k, r, v, x) clwr(R, HK((k) & ~3u, r, v), (k) & 3, x)
#define KSWL(k, r, v, x) cswl(R, HK((k) & ~3u, r, v), (k) & 3, x)
#define KSWR(k, r, v, x) cswr(R, HK((k) & ~3u, r, v), (k) & 3, x)
#define ULWL(r, o, x) hlwl(R, HU(r, o), x)
#define ULWR(r, o, x) hlwr(R, HU(r, o), x)
#define USWL(r, o, x) hswl(R, HU(r, o), x)
#define USWR(r, o, x) hswr(R, HU(r, o), x)
#endif
