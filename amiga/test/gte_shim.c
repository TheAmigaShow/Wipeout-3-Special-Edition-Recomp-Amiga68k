#include "lean.h"
#include <string.h>
static CPUState c;
#define IN memcpy(c.gte_data,d,128); memcpy(c.gte_ctrl,k,128)
#define OUT memcpy(d,c.gte_data,128); memcpy(k,c.gte_ctrl,128)
void lt_exec(uint32_t*d,uint32_t*k,uint32_t cmd){IN; GTE_CMD(&c,cmd); OUT;}
uint32_t lt_rd(uint32_t*d,uint32_t*k,int r){IN; return lg_read_data(&c,r);} uint32_t lt_rc(uint32_t*d,uint32_t*k,int r){IN; return lg_read_ctrl(&c,r);}
void lt_wd(uint32_t*d,uint32_t*k,int r,uint32_t v){IN; lg_write_data(&c,r,v); OUT;} void lt_wc(uint32_t*d,uint32_t*k,int r,uint32_t v){IN; lg_write_ctrl(&c,r,v); OUT;}
