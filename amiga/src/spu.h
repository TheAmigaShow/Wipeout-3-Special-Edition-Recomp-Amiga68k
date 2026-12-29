#ifndef SPU_H
#define SPU_H
#include <stdint.h>
/* the game's side */
void spu_init(void);
void spu_w(uint32_t off, uint32_t v);          /* off = 0..0x1FE from 1F801C00 */
uint32_t spu_r(uint32_t off);
void spu_dma(uint32_t a, uint32_t words, int to);
extern int spu_on;                             /* 0 = nobody is playing the sound: every voice reads as finished */
/* the player's side: may run in another task that interrupts the game's */
#define SPU_MAX 1024
void spu_render(int16_t *out, int frames, const int16_t *cd);   /* frames: even, up to SPU_MAX; cd may be 0 */
void spu_card(int16_t *out, int frames, const int16_t *cd);     /* the same with an AmiGUS playing the voices: out gets the music alone */
void spu_card_init(void), spu_card_stop(void); extern volatile uint8_t *spu_cardbase;
extern int spu_voices;                         /* how many sounded in the last render */
#endif
