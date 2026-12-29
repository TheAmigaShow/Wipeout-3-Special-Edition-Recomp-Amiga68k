/* Original PS1 test scene: twisting track plus lit torus. Exercises GTE, OT, DMA, GP0. */
typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8; typedef short s16; typedef int s32;
#include "sintab.h"
#define GP0 (*(volatile u32*)0x1F801810)
#define GP1 (*(volatile u32*)0x1F801814)
#define D2M (*(volatile u32*)0x1F8010A0)
#define D2B (*(volatile u32*)0x1F8010A4)
#define D2C (*(volatile u32*)0x1F8010A8)
#define D6M (*(volatile u32*)0x1F8010E0)
#define D6B (*(volatile u32*)0x1F8010E4)
#define D6C (*(volatile u32*)0x1F8010E8)
#define DPCR (*(volatile u32*)0x1F8010F0)
#define SPAD ((s16*)0x1F800000)
#define SIN(a) sintab[(a)&1023]
#define COS(a) sintab[((a)+256)&1023]
typedef struct{s16 x,y,z,p;} V;
typedef struct{s16 m[3][3]; s16 pad; s32 t[3];} M;
#define MTC2(v,r) __asm__ volatile("mtc2 %0,$" #r "\n nop\n nop"::"r"(v))
#define CTC2(v,r) __asm__ volatile("ctc2 %0,$" #r "\n nop\n nop"::"r"(v))
#define MFC2(d,r) __asm__ volatile("mfc2 %0,$" #r "\n nop\n nop":"=r"(d))
#define LWC2(r,o,p) __asm__ volatile("lwc2 $" #r "," #o "(%0)\n nop\n nop"::"r"(p):"memory")
#define SWC2(r,o,p) __asm__ volatile("swc2 $" #r "," #o "(%0)\n nop"::"r"(p):"memory")
#define COP2(c) __asm__ volatile("nop\n nop\n cop2 " #c "\n nop":::"memory")
#define OTN 1024
static u32 ot[2][OTN]; static u32 pkt[2][24*1200]; static u32*pp; static u32*cot;
static V tv[24*16], tn[24*16];
static void mul(M*r,const M*a,const M*b){int i,j;for(i=0;i<3;i++)for(j=0;j<3;j++)r->m[i][j]=(a->m[i][0]*b->m[0][j]+a->m[i][1]*b->m[1][j]+a->m[i][2]*b->m[2][j])>>12;}
static void roty(M*m,int a){s16 s=SIN(a),c=COS(a);m->m[0][0]=c;m->m[0][1]=0;m->m[0][2]=s;m->m[1][0]=0;m->m[1][1]=4096;m->m[1][2]=0;m->m[2][0]=-s;m->m[2][1]=0;m->m[2][2]=c;}
static void rotx(M*m,int a){s16 s=SIN(a),c=COS(a);m->m[0][0]=4096;m->m[0][1]=0;m->m[0][2]=0;m->m[1][0]=0;m->m[1][1]=c;m->m[1][2]=-s;m->m[2][0]=0;m->m[2][1]=s;m->m[2][2]=c;}
static void rotz(M*m,int a){s16 s=SIN(a),c=COS(a);m->m[0][0]=c;m->m[0][1]=-s;m->m[0][2]=0;m->m[1][0]=s;m->m[1][1]=c;m->m[1][2]=0;m->m[2][0]=0;m->m[2][1]=0;m->m[2][2]=4096;}
static void setrt(const M*m){const u32*p=(const u32*)m->m; CTC2(p[0],0);CTC2(p[1],1);CTC2(p[2],2);CTC2(p[3],3);CTC2((s32)m->m[2][2],4);CTC2(m->t[0],5);CTC2(m->t[1],6);CTC2(m->t[2],7);}
static void setl(const M*m){const u32*p=(const u32*)m->m; CTC2(p[0],8);CTC2(p[1],9);CTC2(p[2],10);CTC2(p[3],11);CTC2((s32)m->m[2][2],12);}
static void link(u32 z,u32*p,u32 n){p[0]=(n<<24)|(cot[z]&0xFFFFFF);cot[z]=(u32)p&0xFFFFFF;}
/* textured, depth-cued quad */
static void quadt(const V*a,const V*b,const V*c,const V*d,u32 rgb,u32 uv,u32 clut){
 u32*p=pp; s32 f,o; u32 col;
 LWC2(0,0,a);LWC2(1,4,a);LWC2(2,0,b);LWC2(3,4,b);LWC2(4,0,c);LWC2(5,4,c);
 COP2(0x0280030); __asm__ volatile("cfc2 %0,$31\n nop":"=r"(f)); if(f&0x00060000)return;
 COP2(0x1400006); MFC2(o,24); if(o<=0)return;
 SWC2(12,8,p);SWC2(13,16,p);SWC2(14,24,p);
 LWC2(0,0,d);LWC2(1,4,d); COP2(0x0180001); __asm__ volatile("cfc2 %0,$31\n nop":"=r"(f)); if(f&0x00060000)return;
 SWC2(14,32,p); COP2(0x168002E); MFC2(o,7); if(o<=0||o>=OTN)return;
 MTC2(rgb,6); COP2(0x0780010); MFC2(col,22);
 p[1]=(0x2C<<24)|(col&0xFFFFFF); p[3]=uv|(clut<<16); p[5]=(uv+0x1F)|(0x010A<<16); p[7]=uv+0x1F00; p[9]=uv+0x1F1F;
 link(o,p,9); pp=p+10;
}
static void quadg(int i0,int i1,int i2,int i3){
 u32*p=pp; s32 f,o; const V*a=tv+i0,*b=tv+i1,*c=tv+i2,*d=tv+i3;
 LWC2(0,0,a);LWC2(1,4,a);LWC2(2,0,b);LWC2(3,4,b);LWC2(4,0,c);LWC2(5,4,c);
 COP2(0x0280030); __asm__ volatile("cfc2 %0,$31\n nop":"=r"(f)); if(f&0x00060000)return;
 COP2(0x1400006); MFC2(o,24); if(o<=0)return;
 SWC2(12,8,p);SWC2(13,16,p);SWC2(14,24,p);
 LWC2(0,0,d);LWC2(1,4,d); COP2(0x0180001); SWC2(14,32,p); COP2(0x168002E); MFC2(o,7); if(o<=0||o>=OTN)return;
 a=tn+i0;b=tn+i1;c=tn+i2;d=tn+i3; MTC2(0x38FFFFFF,6);
 LWC2(0,0,a);LWC2(1,4,a);LWC2(2,0,b);LWC2(3,4,b);LWC2(4,0,c);LWC2(5,4,c); COP2(0x118043F);
 SWC2(20,4,p);SWC2(21,12,p);SWC2(22,20,p);
 LWC2(0,0,d);LWC2(1,4,d); COP2(0x108041B); SWC2(22,28,p);
 link(o,p,8); pp=p+9;
}
static void trackpt(int i,int side,V*o,int n){ int a=i*22; int cx=(SIN(a)*9)>>6, cy=(COS(a*2)*2)>>6; int bank=SIN(a+128)>>6; int w=side*150;
 o->x=cx+((w*COS(bank))>>12); o->y=cy+((w*SIN(bank))>>12); o->z=0; }
static void upload(int x,int y,int w,int h,const u16*d){int i;GP0=0xA0000000;GP0=(y<<16)|x;GP0=(h<<16)|w;for(i=0;i<w*h;i+=2)GP0=d[i]|(d[i+1]<<16);}
void init(void){ static u16 t[64*64]; int i,j; 
 GP1=0; GP1=0x03000000; GP1=0x08000002; DPCR=0x07777777|0x08000800;
 for(j=0;j<64;j++)for(i=0;i<64;i++){int c=((i>>3)^(j>>3))&1; int e=(i%32<2||i%32>29||j%32<2||j%32>29); int r=c?9:6,g=c?10:7,b=c?13:9; if(e){r=28;g=17;b=3;} if((i>28&&i<36)&&(j&8)){r=6;g=26;b=29;} t[j*64+i]=r|(g<<5)|(b<<10);}
 upload(640,0,64,64,t);
 for(i=0;i<24;i++)for(j=0;j<16;j++){V*v=tv+i*16+j,*n=tn+i*16+j; int a=(i*1024)/24,b=j*64; int r=170+((60*COS(b))>>12); v->x=(r*COS(a))>>12;v->y=(60*SIN(b))>>12;v->z=(r*SIN(a))>>12; n->x=(COS(b)*COS(a))>>12;n->y=SIN(b);n->z=(COS(b)*SIN(a))>>12;}
}
void frame(int n){ M m,a,b,l; int i,s,db=n&1; V p0[5],p1[5]; int t=n*24,seg=t>>7; V cam,la; 
 cot=ot[db]; pp=pkt[db]; D6M=(u32)&cot[OTN-1]; D6B=OTN; D6C=0x11000002;
 CTC2(256<<16,24);CTC2(120<<16,25);CTC2(300,26);CTC2(-4000,27);CTC2(0x01400000,28);CTC2(341/2,29);CTC2(64,30); CTC2(0x180,21);CTC2(0x100,22);CTC2(0x300,23);
 trackpt(0,0,&cam,0); { int a0=seg, fr=t&127; V q; trackpt(a0,0,&cam,0); trackpt(a0+1,0,&q,0); cam.x+=((q.x-cam.x)*fr)>>7; cam.y+=((q.y-cam.y)*fr)>>7; trackpt(a0+5,0,&la,0);} 
 roty(&a,-((la.x-cam.x)>>2)); rotz(&b,-(SIN((seg*22)+(((t&127)*22)>>7)+128)>>6)); mul(&m,&b,&a); m.t[0]=0;m.t[1]=0;m.t[2]=0;
 { /* translation: T = R*(-cam) with camera height */ s32 cx=-cam.x, cy=-(cam.y-110), cz=0; for(i=0;i<3;i++) m.t[i]=(m.m[i][0]*cx+m.m[i][1]*cy+m.m[i][2]*cz)>>12; }
 setrt(&m);
 for(i=0;i<44;i++){ for(s=0;s<5;s++){trackpt(seg+i,s-2,&p0[s],n);p0[s].z=i*128-(t&127)+40;trackpt(seg+i+1,s-2,&p1[s],n);p1[s].z=i*128+128-(t&127)+40;}
  for(s=0;s<4;s++) quadt(&p1[s],&p1[s+1],&p0[s],&p0[s+1],((seg+i)&3)?0x808080:0xA0A0A0,(((seg+i)&1)<<13)|((s&1)<<5),0);
 }
 rotx(&a,n*7); roty(&b,n*11); mul(&m,&a,&b); m.t[0]=(SIN(n*6)*120)>>12; m.t[1]=-60+((SIN(n*9)*30)>>12); m.t[2]=720; setrt(&m);
 { M w; w.m[0][0]=2300;w.m[0][1]=-2600;w.m[0][2]=-2200; w.m[1][0]=-3000;w.m[1][1]=1200;w.m[1][2]=-1000; w.m[2][0]=0;w.m[2][1]=3000;w.m[2][2]=1500; mul(&l,&w,&m); setl(&l); }
 CTC2(3600|(600<<16),16);CTC2(400|(1500<<16),17);CTC2(2600|(900<<16),18);CTC2(500|(2200<<16),19);CTC2(2600,20); CTC2(0x200,13);CTC2(0x200,14);CTC2(0x380,15);
 for(i=0;i<24;i++)for(s=0;s<16;s++){int i2=(i+1)%24,s2=(s+1)&15; quadg(i*16+s,i*16+s2,i2*16+s,i2*16+s2);}
 GP1=0x05000000|(db?0:(256<<10));
 GP0=0xE3000000|((db*256)<<10); GP0=0xE4000000|((db*256+239)<<10)|511; GP0=0xE5000000|((db*256)<<11); GP0=0xE100060A; 
 GP0=0x02301008; GP0=(db*256)<<16; GP0=(240<<16)|512;
 D2M=(u32)&cot[OTN-1]; D2B=0; D2C=0x01000401; while(D2C&0x01000000);
}
void start(void){ int n=0; init(); for(;;) frame(n++); }
