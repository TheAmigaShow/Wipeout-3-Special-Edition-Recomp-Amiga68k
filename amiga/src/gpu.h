#ifndef GPU_H
#define GPU_H
#include <stdint.h>
extern uint16_t vram[512][1024];
extern uint32_t gpu_npoly, gpu_npix; extern int gpu_nodraw, gpu_disp24; extern uint32_t gpu_flips; extern int gpu_high, gpu_hw, gpu_hh;     /* likewise: draw this size there */
extern int gpu_narrow;   /* set before gpu_init: draw 320 across where the game asks for 512 */
void gpu_init(void); void gpu_gp0(const uint32_t *w, uint32_t n); void gpu_gp1(uint32_t v); uint32_t gpu_read(void); uint32_t gpu_stat(void);
void gpu_display(int *x, int *y, int *w, int *h); uint16_t *gpu_pic(int y); int gpu_native(void); uint32_t gpu_ps1(uint32_t c); void gpu_bytes(int swapped);
/* PS1 BGR555 to RTG RGB565, big-endian words */
void gpu_present(uint16_t *dst, int pitch_px);
#endif
