#ifndef HW_H
#define HW_H
#include "lean.h"
extern uint32_t ps_istat, ps_imask, ps_sr;
uint32_t ps_time(void);                 /* guest CPU cycles, 33.8688 MHz, wraps */
void ps_raise(int line); void ps_irq_update(void); void ps_events(void);
int ps_bios(CPUState *cpu);             /* handles pc at A0/B0/C0; 0 = not a BIOS vector */
void ps_exception(CPUState *cpu); void bios_deliver(CPUState *cpu, uint32_t cls, uint32_t spec);
uint32_t cd_r(int reg); void cd_w(int reg, uint32_t v); void cd_dma(uint32_t addr, uint32_t words); void cd_events(uint32_t now); int cd_next(uint32_t *when);
int host_sector(uint32_t lba, uint8_t *raw2352);   /* 0 = no data */
void mdec_w(int reg, uint32_t v); void mdec_in(uint32_t a, uint32_t n); int mdec_out(uint32_t a, uint32_t n); uint32_t mdec_stat(void); void mdec_events(void);
void ps_dma_done(int ch);
void sio_events(uint32_t now); int sio_next(uint32_t *when); uint32_t sio_r(uint32_t reg); void sio_w(uint32_t reg, uint32_t v);
extern int host_pads; uint32_t host_pad(int port);            /* pressed buttons, PS1 bit order, 1 = down */
void host_log(const char *fmt, ...);
#define RAMW(p) (*(u32a *)(ps_ram + ((p) & 0x1FFFFC)))
#define CLK 33868800u
#ifdef SIM_TIME
#define PS_KICK() (ps_next = ps_blk)    /* reconsider the event schedule soon */
#else
#define PS_KICK() (ps_irq = 1)
#endif
#endif
