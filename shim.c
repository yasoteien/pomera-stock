/* PoC: stock DM250 editor code under a foreign kernel. Freestanding, soft-float. */
typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8; typedef unsigned long ul;
extern int *__errno_location(void); extern void *dlsym(void*,const char*);
extern int dprintf(int,const char*,...); extern int strcmp(const char*,const char*); extern int strncmp(const char*,const char*,ul);
extern char *strstr(const char*,const char*); extern int setenv(const char*,const char*,int); extern char*getenv(const char*);
extern int usleep(u32); extern void *memset(void*,int,ul); extern void*memcpy(void*,const void*,ul);
static long sc(long n,long a,long b,long c,long d,long e,long f){register long r7 asm("r7")=n;register long r0 asm("r0")=a;register long r1 asm("r1")=b;register long r2 asm("r2")=c;register long r3 asm("r3")=d;register long r4 asm("r4")=e;register long r5 asm("r5")=f;asm volatile("svc 0":"+r"(r0):"r"(r7),"r"(r1),"r"(r2),"r"(r3),"r"(r4),"r"(r5):"memory","cc");return r0;}
static long ret(long r){if((ul)r>=(ul)-4095){*__errno_location()=-r;return -1;}return r;}
#define LOG(...) dprintf(2,"[shim] " __VA_ARGS__)
#define W 1024
#define H 600
#define FB (W*H*2)
static int fbfd=-1; static u32 cur[3]; static u32 nflip,nblt; static u8*map[256]; static int six[6];
static u32 seen[64];
static int first(u32 r){for(int i=0;i<64;i++){if(seen[i]==r)return 0;if(!seen[i]){seen[i]=r;return 1;}}return 0;}
static int nbuf;
static int mkbuf(u32 sz){char n[]="/tmp/buf00";n[8]='0'+nbuf/10;n[9]='0'+nbuf%10;nbuf++;int fd=sc(5,(long)n,01102,0644,0,0,0);sc(93,fd,sz,0,0,0,0);map[fd&255]=(u8*)sc(192,0,sz,3,1,fd,0);LOG("buf %s size=%u fd=%d\n",n,sz,fd);return fd;}
/* ---- KMS output: the launcher passes an open card, a CRTC and three RGB565 buffers ---- */
static int kfd=-1,pend,kcur; static u32 crtc,kid[3]; static u16*kpx[3];
static int en[3]={1,0,0},px[3],py[3]; static u32*lut; static int lutn;
static u32 num(const char**p){u32 v=0;while(**p==' ')(*p)++;while(**p>='0'&&**p<='9')v=v*10+*(*p)++-'0';return v;}
static void kinit(void){const char*e=getenv("POMERA_KMS");if(!e)return;kfd=num(&e);crtc=num(&e);for(int i=0;i<3;i++){kid[i]=num(&e);u32 o=num(&e);long m=sc(192,0,FB,3,1,kfd,o>>12);if((ul)m>=(ul)-4095){LOG("kms map %ld\n",m);kfd=-1;return;}kpx[i]=(u16*)m;}LOG("kms fd=%d crtc=%u\n",kfd,crtc);}
static void kwait(void){while(pend){u8 b[256];
 /* never wait for ever: a flip that does not report within 200 ms counts as done */
 struct{int fd;short ev,re;}pf={kfd,1,0};long pr=sc(168,(long)&pf,1,200,0,0,0);if(pr==0){static int n;if(n++<20)LOG("flip event late\n");pend=0;break;}
 long n=sc(3,kfd,(long)b,256,0,0,0);if(n==-4)continue;if(n<=0)LOG("kms read %ld\n",n);pend=0;}}
static void show(void){if(kfd<0)return;kwait();int k=(kcur+1)%3;u16*o=kpx[k];memcpy(o,map[six[cur[0]]],FB);
 if(en[1]){static int w;if(!w++)LOG("win1 is in use\n");}
 if(en[2]&&lut){const u8*c=map[six[4+cur[2]]];int x0=px[2]-110,y0=py[2]-10;
  for(int y=0;y<64;y++){int Y=y0+y;if(Y<0||Y>=H)continue;for(int x=0;x<64;x++){int X=x0+x;if(X<0||X>=W)continue;u32 p=lut[c[y*64+x]],a=p>>24;if(!a)continue;const u16*bg=(u16*)map[six[cur[0]]]+Y*W+X;u32 b=*bg,rr=p>>16&255,gg=p>>8&255,bb=p&255;
   if(a<255){u32 i=255-a;rr=(rr*a+((b>>11)*255/31)*i)/255;gg=(gg*a+((b>>5&63)*255/63)*i)/255;bb=(bb*a+((b&31)*255/31)*i)/255;}o[Y*W+X]=(rr>>3)<<11|(gg>>2)<<5|bb>>3;}}}
 struct{u32 crtc,fb,flags,res;u32 ud[2];}f={crtc,kid[k],1,0,{0,0}};long r=sc(54,kfd,0xC01864B0,(long)&f,0,0,0);if(r){static int n;if(n++<5)LOG("page flip %ld\n",r);}else pend=1;kcur=k;}
static int fbopen(void){kinit();fbfd=sc(5,(long)"/dev/null",2,0,0,0,0);LOG("fb0 -> fd %d\n",fbfd);return fbfd;}
static int keyfd=-1;
/* The editor calls sync() around every mount and save, which waits for the whole machine's
   writes (seconds on a busy SD card, even while it starts). Documents are written out one by
   one when they are closed instead; nothing else has to wait. */
static u8 docfd[1024];
void sync(void){}
int close(int fd){if(fd>=0&&fd<1024&&docfd[fd]){docfd[fd]=0;LOG("document written out\n");sc(118,fd,0,0,0,0,0);}return ret(sc(6,fd,0,0,0,0,0));}
int open(const char*p,int fl,int m){
 fl&=~01000000; /* O_NOATIME is for the owner only; the stock files stay root-owned */
 if(!strcmp(p,"/dev/fb0"))return fbopen();
 if(!strncmp(p,"/dev/input/event",16)){const char*q=p[16]=='0'?"/tmp/ev0":"/tmp/ev1";LOG("%s -> fifo\n",p);int k=ret(sc(5,(long)q,02|04000,0,0,0,0));if(p[16]=='0')keyfd=k;return k;}
 long r=sc(5,(long)p,fl,m,0,0,0);if((ul)r>=(ul)-4095)LOG("open %s fl=%o err=%ld\n",p,fl,-r);else if((fl&3)&&r<1024)docfd[r]=!strncmp(p,"/home/public/",13);return ret(r);}
int open64(const char*p,int fl,int m){return open(p,fl,m);}
static int fbctl(u32 rq,u32*a){
 if(first(rq))LOG("fb ioctl %x first use\n",rq);
 switch(rq){
 case 0x4600:memset(a,0,160);a[0]=W;a[1]=H;a[2]=W;a[3]=H*2;a[6]=16;a[8]=11;a[9]=5;a[11]=5;a[12]=6;a[14]=0;a[15]=5;return 0;
 case 0x4022:for(int i=0;i<6;i++){if(!six[i])six[i]=mkbuf(FB*2);a[i]=six[i];}return 0;
 case 0x4020:a[1]=mkbuf(a[0]);return 0;
 case 0x4025:a[0]=2;a[1]=!cur[0];a[2]=!cur[1];a[3]=!cur[2];return 0;
 case 0x4049:a[0]=mkbuf(4096);lut=(u32*)map[a[0]&255];return 0;
 case 0x4042:en[0]=*(u8*)a;return 0; case 0x4044:en[1]=*(u8*)a;return 0; case 0x4046:en[2]=*(u8*)a;return 0;
 case 0x4043:px[0]=((u16*)a)[0];py[0]=((u16*)a)[1];return 0; case 0x4045:px[1]=((u16*)a)[0];py[1]=((u16*)a)[1];return 0;
 case 0x4047:px[2]=((u16*)a)[0];py[2]=((u16*)a)[1];if(nflip<12)LOG("hwc pos %d,%d en=%d\n",px[2],py[2],en[2]);return 0;
 case 0x4010:{u8*d=map[a[0]&255]+a[1],*s=map[a[4]&255]+a[5];u32 mode=a[9];u16*h=(u16*)a;int w=h[16],n=h[17];if(nblt++<6)LOG("blt d=%u+%x %d,%d /%dx%d s=%u+%x %d,%d /%dx%d %dx%d mode=%x\n",a[0],a[1],h[4],h[5],h[6],h[7],a[4],a[5],h[12],h[13],h[14],h[15],w,n,mode);
  for(int y=0;y<n;y++)memcpy(d+((h[7]+y)*h[4]+h[6])*2,s+((h[15]+y)*h[12]+h[14])*2,w*2);return 0;}
 case 0x4030:{u8*f=(u8*)a;for(int i=0;i<3;i++)if(f[i+1])cur[i]=!cur[i];if(nflip++<8||nflip%100==0)LOG("flip #%u %d %d %d %d front=%u\n",nflip,f[0],f[1],f[2],f[3],cur[0]);
  static u32*fr;if(!fr){int fd=sc(5,(long)"/tmp/front",01102,0644,0,0,0);sc(93,fd,4096,0,0,0,0);fr=(u32*)sc(192,0,4096,3,1,fd,0);}
  show();
  fr[0]=cur[0];fr[1]=cur[1];fr[2]=cur[2];fr[3]=nflip;return 0;}
 case 0x4031:if(kfd>=0){kwait();return 0;}{/* stand-in for the panel's vsync: 59.993 Hz */
  static long long due;long ts[2];sc(263,1,(long)ts,0,0,0,0);long long now=ts[0]*1000000000LL+ts[1];const long long P=16668611LL;
  if(due<=now-P||due>now+P)due=now;due+=P;long long w=due-now;if(w>0){long t[2]={0,(long)w};sc(162,(long)t,0,0,0,0,0);}return 0;}
 default:return 0;}}
int ioctl(int fd,ul rq,void*a){if(fd==fbfd&&fd>=0){int r=fbctl(rq,a);return ret(r);}long r=sc(54,fd,rq,(long)a,0,0,0);return ret(r);}
/* The editor polls the keyboard with a zero timeout and never sleeps. Wait up to
   one frame there instead: a key still returns at once, idle costs next to nothing. */
static u32 info[600];
static int dirty(void){memset(info,0,sizeof info);int r=((int(*)(int,void*))0xcb934)(0,info);LOG("editor info r=%d flags=%x %x %x\n",r,info[0],info[1],info[2]);return r||(info[0]&1);}
static void openfile(void){static struct{u32 fs;char dir[726],name[145],ext[5];}p;const char*e=getenv("POMERA_OPEN");if(!e)return;char*o[3]={p.dir,p.name,p.ext};int m[3]={725,144,3},k=0,i=0;
 for(;*e&&k<3;e++){if(*e=='\n'){k++;i=0;continue;}if(i<m[k])o[k][i++]=*e;}
 dirty();for(u32 f=3;f<4;f++){p.fs=f;int r=((int(*)(int,void*))0xcaf04)(0,&p);LOG("open fs=%u %s/%s.%s -> %d\n",f,p.dir,p.name,p.ext,r);if(!r)break;}dirty();}
static volatile int leave; static void onterm(int s){leave=1;}
int select(int n,void*r,void*w,void*e,long*tv){long t[2]={0,16000};
 /* asked to leave: on the editor's own thread, its own power-off (saves the open text and
    the settings, then calls /sbin/poweroff, which system() above turns into an exit) */
 /* pomera FILE: once the editor is up, have its own loader open it (editor 0) */
 static int turns; if(n==keyfd+1&&keyfd>=0&&turns<40&&++turns==20)openfile();
 /* a request that comes while the editor is still starting would be lost: wait for its main
    loop, and repeat until it is gone */
 if(leave&&n==keyfd+1&&turns>=25){static int k;if(k++%30==0){LOG("leaving\n");sc(10,(long)"/tmp/clean",0,0,0,0,0);if(!dirty())sc(6,sc(5,(long)"/tmp/clean",0101,0600,0,0,0),0,0,0,0,0);((int(*)(int))0xd3844)(0);}}
 if(keyfd>=0&&n==keyfd+1&&r&&!w&&!e&&tv&&!tv[0]&&!tv[1])tv=t;long x=sc(142,n,(long)r,(long)w,(long)e,(long)tv,0);
 if(x==-4){if(r)memset(r,0,(n+31)/32*4);return 0;}      /* a signal is not a broken keyboard */
 return ret(x);}
/* The file list skips symbolic links: report what they point to instead. */
extern int dirfd(void*);
static void lnk(void*d,u8*type,const char*name){if(*type!=10)return;u32 st[26];if(sc(327,dirfd(d),(long)name,(long)st,0,0,0))return;u32 m=st[4]&0170000;if(m==0040000)*type=4;else if(m==0100000)*type=8;}
void*readdir(void*d){static void*(*r)(void*);if(!r)r=dlsym((void*)-1,"readdir");u8*e=r(d);if(e)lnk(d,e+10,(char*)e+11);return e;}
void*readdir64(void*d){static void*(*r)(void*);if(!r)r=dlsym((void*)-1,"readdir64");u8*e=r(d);if(e)lnk(d,e+18,(char*)e+19);return e;}
int mount(const char*s,const char*t,const char*f,ul fl,const void*d){LOG("mount %s %s %s fl=%lx %s\n",s?s:"-",t,f?f:"-",fl,d?(char*)d:"");return 0;}
int umount(const char*t){return 0;}
int system(const char*c){LOG("system: %s\n",c);if(strstr(c,"/sbin/poweroff")||strstr(c,"/sbin/reboot")){kwait();sc(248,0,0,0,0,0,0);}return 0;}
int reboot(int c){LOG("reboot %x\n",c);sc(248,9,0,0,0,0,0);return 0;}
void*popen(const char*c,const char*m){static void*(*r)(const char*,const char*);LOG("popen: %s\n",c);if(!r)r=dlsym((void*)-1,"popen");return r("true",m);}
static void segv(int n,void*si,u32*uc){u32*m=uc+5;LOG("SIG%d pc=%x lr=%x sp=%x fault=%x r0=%x r1=%x r2=%x r3=%x r4=%x r5=%x\n",n,m[18],m[17],m[16],m[20],m[3],m[4],m[5],m[6],m[7],m[8]);
 u32*sp=(u32*)m[16];for(int i=0,k=0;i<400&&k<24;i++)if(sp[i]>0x35000&&sp[i]<0x400000){dprintf(2," %x",sp[i]);k++;}dprintf(2,"\n");sc(248,99,0,0,0,0,0);}
int sigaction(int n,const void*a,void*o){return 0;}
void*signal(int n,void*h){return 0;}
int pthread_attr_setstacksize(void*a,ul z){static int(*r)(void*,ul);if(!r)r=dlsym((void*)-1,"pthread_attr_setstacksize");LOG("stacksize %lu\n",z);return r(a,z<(1u<<20)?(1u<<20):z);}
static int mymain(int c,char**v,char**e){static const char*av[]={"pomera","-mode","normal"};setenv("TZ","Asia/Tokyo",1);LOG("calling ox2SysMain\n");{static u8 alt[65536];u32 ss[3]={(u32)alt,0,65536};sc(186,(long)ss,0,0,0,0,0);u32 a[5]={(u32)segv,4|0x08000000,0,0,0};sc(174,11,(long)a,0,8,0,0);sc(174,4,(long)a,0,8,0,0);sc(174,7,(long)a,0,8,0,0);a[0]=(u32)onterm;a[1]=0;sc(174,15,(long)a,0,8,0,0);}
 int(*f)(int,const char**)=(void*)0xd4ca8;int r=f(3,av);LOG("ox2SysMain returned %d\n",r);return r;}
int __libc_start_main(void*m,int c,char**v,void*i,void*f,void*rf,void*se){int(*r)(void*,int,char**,void*,void*,void*,void*)=dlsym((void*)-1,"__libc_start_main");
 /* only the editor itself is redirected */
 return r(strstr(v[0],"FactoryMode")?(void*)mymain:m,c,v,i,f,rf,se);}
