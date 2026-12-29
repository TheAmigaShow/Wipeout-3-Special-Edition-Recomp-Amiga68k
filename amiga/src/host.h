#ifndef HOST_H
#define HOST_H
void *host_alloc(unsigned long n); void host_fatal(const char *msg, uint32_t v);
void ps_init(void); void ps_load(uint32_t a, const uint8_t *s, uint32_t n);
extern uint32_t ps_unknown_io, ps_vblanks; void host_vblank(void);
#endif
