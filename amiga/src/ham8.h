#ifndef HAM8_H
#define HAM8_H
#include <stdint.h>
void ham8_picture(const uint16_t *src, int pitch, uint8_t *chunky, int w, int h);
extern int ham8_plain;                               /* the last picture: 1: in 256 colours or fewer, each pixel a colour's number; 0: in HAM8 */
extern uint32_t ham8_err;                            /* how far off it was, in HAM8: 16 times the average of those pixels that differ from the one before */
uint32_t ham8_key(void);                             /* another number for every other set of colours, or for the other kind */
int ham8_colours(uint32_t *rgb);                     /* its colours, 0xRRGGBB, and how many: 64 in HAM8, else up to 256 */
#endif
