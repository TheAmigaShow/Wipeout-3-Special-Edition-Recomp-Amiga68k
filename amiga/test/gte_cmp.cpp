// Random comparison: framework GTE (reference) vs lean 32-bit GTE.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define CPUState RefCPU
extern "C" {
#include "cpu_state.h"
void gte_execute(CPUState*,uint32_t); void gte_canonicalize_cpu_state(CPUState*); uint32_t gte_read_data(CPUState*,uint8_t); void gte_write_data(CPUState*,uint8_t,uint32_t); void gte_write_ctrl(CPUState*,uint8_t,uint32_t); uint32_t gte_read_ctrl(CPUState*,uint8_t);
void lt_exec(uint32_t*d,uint32_t*k,uint32_t cmd); uint32_t lt_rd(uint32_t*,uint32_t*,int); uint32_t lt_rc(uint32_t*,uint32_t*,int); void lt_wd(uint32_t*,uint32_t*,int,uint32_t); void lt_wc(uint32_t*,uint32_t*,int,uint32_t);
}
static uint32_t s=0x1234567; static uint32_t rnd(){ s^=s<<13; s^=s>>17; s^=s<<5; return s; }
static uint32_t val(int mode){ uint32_t r=rnd(); switch(mode){case 0: return r; case 1: {int a=(int)(r%8193)-4096, b=(int)((r>>13)%8193)-4096; return (a&0xFFFF)|((uint32_t)b<<16);} case 2: {static const uint32_t e[]={0,1,0x7FFF7FFF,0x80008000,0x7FFFFFFF,0x80000000,0xFFFFFFFF,0x8000,0x7FFF,0xFFFF}; return e[r%10];} case 3: return (int32_t)r>>16; default: return (int32_t)r>>(r&31);} }
int main(int ac,char**av){ long n=ac>1?atol(av[1]):100000; static const uint8_t ops[]={0x01,0x06,0x0C,0x10,0x11,0x12,0x13,0x14,0x16,0x1B,0x1C,0x1E,0x20,0x28,0x29,0x2A,0x2D,0x2E,0x30,0x3D,0x3E,0x3F}; long bad=0,ovf=0; long per[64]={0};
 for(long i=0;i<n;i++){ static RefCPU a; memset(&a,0,sizeof a); int md=rnd()%4; 
  for(int r=0;r<32;r++){ int m= md==0?0: md==1? (r<6?1:4) : md==2? 2 : 4; gte_write_data(&a,r,val(m)); gte_write_ctrl(&a,r,val(md==1&&(r<5||(r>=8&&r<13)||(r>=16&&r<21))?1:md==1&&r==26?3:m)); }
  gte_canonicalize_cpu_state(&a); uint32_t d[32],k[32]; memcpy(d,a.gte_data,128); memcpy(k,a.gte_ctrl,128); d[15]=0xDEAD; 
  uint32_t cmd=(rnd()&0x1FFFFC0)|ops[rnd()%sizeof ops]; if(md==1&&(rnd()&1)) cmd=(cmd&~0x400u)|0x80000u;
  gte_execute(&a,cmd); lt_exec(d,k,cmd); int b=-1; 
  for(int r=0;r<32&&b<0;r++){ if(gte_read_data(&a,r)!=lt_rd(d,k,r)) b=r; else if(gte_read_ctrl(&a,r)!=lt_rc(d,k,r)) b=100+r; }
  int wr=rnd()&31; uint32_t wv=rnd(); gte_write_data(&a,wr,wv); lt_wd(d,k,wr,wv); gte_write_ctrl(&a,wr,wv); lt_wc(d,k,wr,wv); 
  for(int r=0;r<32&&b<0;r++){ if(gte_read_data(&a,r)!=lt_rd(d,k,r)) b=200+r; else if(gte_read_ctrl(&a,r)!=lt_rc(d,k,r)) b=300+r; }
  per[cmd&63]++; if(b>=0){ if(bad++<12) printf("op %02x cmd %07x mode %d reg %d ref %08x lean %08x\n",(unsigned)(cmd&63),(unsigned)cmd,md,b,(unsigned)(b<100?gte_read_data(&a,b):b<200?gte_read_ctrl(&a,b-100):0),(unsigned)(b<100?lt_rd(d,k,b):b<200?lt_rc(d,k,b-100):0)); } }
 printf("%ld cases, %ld mismatches\n",n,bad); return bad!=0; }
