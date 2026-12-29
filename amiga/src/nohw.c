/* stand-ins for tests that run without BIOS, CD or real time */
#include "hw.h"
#include "host.h"
int ps_bios(CPUState *c) { (void)c; return 0; }
void ps_exception(CPUState *c) { (void)c; ps_irq = 0; }
int psx_syscall(CPUState *c, uint32_t n) { (void)c; (void)n; return 0; }
uint32_t cd_r(int r) { (void)r; return 0; } void cd_w(int r, uint32_t v) { (void)r; (void)v; } void cd_dma(uint32_t a, uint32_t n) { (void)a; (void)n; }
void cd_events(uint32_t t) { (void)t; } int cd_next(uint32_t *w) { (void)w; return 0; }
void host_log(const char *f, ...) { (void)f; } void host_vblank(void) {}
#ifndef SIM_TIME
uint32_t ps_time(void) { return 0; } int host_poll(uint32_t p) { (void)p; return 0; } int host_behind(uint32_t n) { (void)n; return 0; }
#endif
void mdec_w(int r, uint32_t v) { (void)r; (void)v; } void mdec_in(uint32_t a, uint32_t n) { (void)a; (void)n; } int mdec_out(uint32_t a, uint32_t n) { (void)a; (void)n; return 1; } uint32_t mdec_stat(void) { return 0x80040000u; } void mdec_events(void) {}
void sio_events(uint32_t t) { (void)t; } int sio_next(uint32_t *w) { (void)w; return 0; } uint32_t sio_r(uint32_t r) { (void)r; return 0xFF; } void sio_w(uint32_t r, uint32_t v) { (void)r; (void)v; }
void spu_init(void) {} void spu_w(uint32_t o, uint32_t v) { (void)o; (void)v; } uint32_t spu_r(uint32_t o) { (void)o; return 0; } void spu_dma(uint32_t a, uint32_t n, int to) { (void)a; (void)n; (void)to; }
