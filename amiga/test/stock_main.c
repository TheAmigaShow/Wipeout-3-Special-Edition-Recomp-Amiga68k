/* Same scene through the framework's STOCK generated C and STOCK GTE, for comparison. */
#include "psx_runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/test_addr.h"
extern uint16_t vram[512][1024]; void ps_init(void), gpu_init(void), ps_load(uint32_t,const uint8_t*,uint32_t), ps_run(void*,uint32_t,uint32_t); uint32_t ps_slow_r(uint32_t,int); void ps_slow_w(uint32_t,uint32_t,int);
void *host_alloc(unsigned long n){return calloc(1,n);} void host_fatal(const char*m,uint32_t v){printf("FATAL %s %08x\n",m,v);exit(5);}
static uint32_t rw(uint32_t a){return ps_slow_r(a,4);} static uint16_t rh(uint32_t a){return ps_slow_r(a,2);} static uint8_t rb(uint32_t a){return ps_slow_r(a,1);}
static void ww(uint32_t a,uint32_t v){ps_slow_w(a,v,4);} static void wh(uint32_t a,uint16_t v){ps_slow_w(a,v,2);} static void wb(uint32_t a,uint8_t v){ps_slow_w(a,v,1);}
uint32_t psx_read_word(uint32_t a){return rw(a);} uint16_t psx_read_half(uint32_t a){return rh(a);} uint8_t psx_cyc_load_byte(CPUState*c,uint32_t a,uint32_t r,uint32_t m){return rb(a);} uint32_t psx_cyc_lwc2_read(CPUState*c,uint32_t a){return rw(a);}
void psx_check_interrupts_at(CPUState*c,uint32_t p){} void gte_precision_store_word(uint32_t a,uint8_t r); uint32_t g_debug_last_store_pc;
static const uint8_t exe[]={
#include "exe.inc"
};
int main(int ac,char**av){ static CPUState c; int n=atoi(av[1]),i,x,y; uint32_t h=2166136261u; c.read_word=rw;c.read_half=rh;c.read_byte=rb;c.write_word=ww;c.write_half=wh;c.write_byte=wb;
 ps_init();gpu_init();ps_load(PS_LOAD,exe,sizeof exe);
#define RUN(f,a) (c.gpr[4]=(a),c.gpr[29]=0x801FFF00u,c.gpr[31]=0x80000004u,ps_run(&c,f,0x80000004u))
 RUN(PS_INIT,0); for(i=0;i<n;i++){RUN(PS_FRAME,i); for(y=0;y<240;y++)for(x=0;x<512;x++)h=(h^vram[(i&1)*256+y][x])*16777619u;} printf("STOCK frames %d hash %08x\n",n,h); return 0; }
