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
static int mkbuf(u32 sz){char n[]="/tmp/buf00";n[8]='0'+nbuf/10;n[9]='0'+nbuf%10;nbuf++;int fd=sc(5,(long)n,01102,0644,0,0,0);long r=fd<0||fd>255?-1:sc(93,fd,sz,0,0,0,0);if(!r)r=sc(192,0,sz,3,1,fd,0);LOG("buf %s size=%u fd=%d\n",n,sz,fd);if((ul)r>=(ul)-4095){LOG("no buffer: %ld\n",r);if(fd>=0)sc(6,fd,0,0,0,0,0);return -1;}map[fd]=(u8*)r;return fd;}
/* ---- KMS output: the launcher passes an open card, a CRTC and three RGB565 buffers ---- */
static int kfd=-1,pend,kcur; static u32 flipno; static u32 crtc,kid[3]; static u16*kpx[3];
static int en[3]={1,0,0},px[3],py[3]; static u32*lut; static int lutn;
static u32 num(const char**p){u32 v=0;while(**p==' ')(*p)++;while(**p>='0'&&**p<='9')v=v*10+*(*p)++-'0';return v;}
static void kwait(void){while(pend){u8 b[256];
 /* never wait for ever: a flip that does not report within 200 ms counts as done */
 struct{int fd;short ev,re;}pf={kfd,1,0};long pr=sc(168,(long)&pf,1,200,0,0,0);if(pr==-4)continue;if(pr<=0){static int n;if(n++<20)LOG("flip event late (%ld)\n",pr);pend=0;break;}
 long n=sc(3,kfd,(long)b,256,0,0,0);if(n==-4)continue;if(n<=0){LOG("kms read %ld\n",n);pend=0;break;}
 /* each flip carries a number: a late report of an earlier one does not end the wait */
 for(long i=0;i+16<=n;){u32*e=(u32*)(b+i);if(e[1]<16)break;if(e[2]==flipno)pend=0;i+=e[1];}}}
/* ---- with two planes (POMERA_PLANES): the editor's body buffers are what the panel shows, and
   the text cursor is a 64x64 picture on the second plane. No frame is composed by the CPU ---- */
static int zc,cshown,ck,again; static u32 bfb[2],cfb[3],*cpx[3],pl0,pl1,prp[10],ccrc; static int bfd[2],bfront,cx,cy; static u32 sid; static u8*spx;
static int rfd[2],sfd; static struct{u8*p;ul len;long prot,fl,pg;}em[2]; /* the buffer behind each body number, the spare's, and the editor's own view of it */
static void eview(int i){if(em[i].p){long r=sc(192,(long)em[i].p,em[i].len,em[i].prot,em[i].fl|0x10,rfd[i],em[i].pg);if((ul)r>=(ul)-4095)LOG("remap %ld\n",r);}}
void*mmap(void*a,ul len,int prot,int fl,int fd,long off){int f=fd,k=-1;if(zc)for(int i=0;i<2;i++)if(fd==bfd[i]){k=i;f=rfd[i];}
 long r=sc(192,(long)a,len,prot,fl,f,off>>12);if(k>=0&&(ul)r<(ul)-4095){LOG("the editor maps body %d: %lu bytes prot %d\n",k,len,prot);em[k].p=(u8*)r;em[k].len=len;em[k].prot=prot;em[k].fl=fl;em[k].pg=off>>12;}return(void*)ret(r);}
int munmap(void*a,ul len){for(int i=0;i<2;i++)if(em[i].p==(u8*)a)em[i].p=0;return ret(sc(91,(long)a,len,0,0,0,0));} static u32 leaving,shown; /* the picture a queued change replaces: on the panel until then */
static void pinit(void){const char*e=getenv("POMERA_PLANES");if(!e||kfd<0)return;
 for(int i=0;i<2;i++){bfb[i]=num(&e);bfd[i]=num(&e);long m=sc(192,0,FB*2,3,1,bfd[i],0);if((ul)m>=(ul)-4095){LOG("plane map %ld\n",m);return;}map[bfd[i]&255]=(u8*)m;rfd[i]=bfd[i];memset((u8*)m,0,FB);}
 sid=num(&e);sfd=num(&e);{long m=sc(192,0,FB*2,3,1,sfd,0);if((ul)m>=(ul)-4095){LOG("spare map %ld\n",m);return;}spx=(u8*)m;}
 for(int i=0;i<3;i++){cfb[i]=num(&e);u32 o=num(&e);long m=sc(192,0,64*64*4,3,1,kfd,o>>12);if((ul)m>=(ul)-4095){LOG("cursor map %ld\n",m);return;}cpx[i]=(u32*)m;}
 pl0=num(&e);pl1=num(&e);for(int i=0;i<10;i++)prp[i]=num(&e);if(!prp[9])return;zc=1;bfront=-1;LOG("two planes: %u %u\n",pl0,pl1);}
static void show(void);
static void show2(void){kwait();u32 ob[2],np[2],pr[20],n=0,k=0;unsigned long long v[20];
 if(bfront!=cur[0]){ob[n]=pl0;np[n++]=1;pr[k]=prp[0];v[k++]=bfb[cur[0]];}
 int on=en[2]&&lut&&px[2]-110<W&&py[2]-10<H,nk=ck,nx=px[2]-110,ny=py[2]-10;u32 hash=ccrc;
 if(on){const u8*c=map[six[4+cur[2]]];u32 h=5381;for(int i=0;i<1024;i++)h=h*33^((u32*)c)[i];for(int i=0;i<256;i++)h=h*33^lut[i];
  if(!cshown||h!=ccrc){nk=(ck+1)%3;hash=h;for(int i=0;i<4096;i++){u32 p=lut[c[i]];cpx[nk][i]=p>>24?p:0;} /* the VOP wants colour not multiplied by alpha */}}
 if(on!=cshown||(on&&(nk!=ck||nx!=cx||ny!=cy))){ob[n]=pl1;np[n]=on?10:2;const long long w[10]={on?cfb[nk]:0,on?crtc:0,0,0,64<<16,64<<16,nx,ny,64,64};for(u32 i=0;i<np[n];i++){pr[k]=prp[i];v[k++]=w[i];}n++;}
 if(!n)return;
 struct{u32 flags,n;unsigned long long ob,np,pr,v,res,ud;}q={0x201,n,(ul)ob,(ul)np,(ul)pr,(ul)v,0,++flipno};long r=sc(54,kfd,0xC03864BC,(long)&q,0,0,0);
 /* still busy (a flip reported late) or interrupted: once more a little later, and again when the editor is idle
    (never a commit that waits: a display that does not answer would hold up the keyboard) */
 for(int t=0;(r==-16||r==-4||r==-11)&&t<2;t++){long ts[2]={0,17000000};sc(162,(long)ts,0,0,0,0,0);r=sc(54,kfd,0xC03864BC,(long)&q,0,0,0);}
 if(r==-16||r==-4||r==-11){static int n;if(n++<20)LOG("atomic %ld: later\n",r);again=1;return;}
 if(r){LOG("atomic %ld: one plane from here on\n",r);zc=0;
  if(cshown){struct{u32 plane,crtc,fb,flags;int x,y;u32 w,h,sx,sy,sh,sw;}s={pl1};sc(54,kfd,0xC03064B7,(long)&s,0,0,0);} /* the old way draws the cursor into the picture */
  /* and reads the body back, which is slow from the display's memory: move the bodies to ordinary memory */
  for(int i=0;i<2;i++){int fd=mkbuf(FB*2);if(fd<0)continue;u8*m=map[fd];memcpy(m,map[bfd[i]&255],FB*2);map[bfd[i]&255]=m;rfd[i]=fd;eview(i);}
  show();return;}
 pend=1;leaving=bfront<0||bfront==cur[0]?0:shown;shown=bfb[cur[0]];bfront=cur[0];cshown=on;ccrc=hash;ck=nk;cx=nx;cy=ny;}
/* The editor wants to draw while the buffer is still on the panel. Waiting here would hold up
   its keyboard, so a whole new picture goes into the spare buffer, which takes the place. */
static void body(int i,int whole){static int low,part;if(whole<0&&!low){low=1;LOG("body used below the visible half\n");}if(low)whole=0; /* used below the visible half: leave the buffers where they are */
 if(!pend||!leaving||bfb[i]!=leaving)return;if(!whole){if(part++%100==0)LOG("part of a body drawn while shown: %d\n",part);kwait();return;}
 u8*m=map[bfd[i]&255];u32 f=bfb[i];int d=rfd[i];map[bfd[i]&255]=spx;bfb[i]=sid;rfd[i]=sfd;spx=m;sid=f;sfd=d;eview(i);}
static void kinit(void){static int once;const char*e=getenv("POMERA_KMS");if(!e||once++)return;kfd=num(&e);crtc=num(&e);for(int i=0;i<3;i++){kid[i]=num(&e);u32 o=num(&e);long m=sc(192,0,FB,3,1,kfd,o>>12);if((ul)m>=(ul)-4095){LOG("kms map %ld\n",m);kfd=-1;return;}kpx[i]=(u16*)m;}LOG("kms fd=%d crtc=%u\n",kfd,crtc);pinit();}
static void show(void){if(kfd<0)return;if(zc){show2();return;}kwait();int k=(kcur+1)%3;u16*o=kpx[k];memcpy(o,map[six[cur[0]]],FB);
 if(en[1]){static int w;if(!w++)LOG("win1 is in use\n");}
 if(en[2]&&lut){const u8*c=map[six[4+cur[2]]];int x0=px[2]-110,y0=py[2]-10;
  for(int y=0;y<64;y++){int Y=y0+y;if(Y<0||Y>=H)continue;for(int x=0;x<64;x++){int X=x0+x;if(X<0||X>=W)continue;u32 p=lut[c[y*64+x]],a=p>>24;if(!a)continue;const u16*bg=(u16*)map[six[cur[0]]]+Y*W+X;u32 b=*bg,rr=p>>16&255,gg=p>>8&255,bb=p&255;
   if(a<255){u32 i=255-a;rr=(rr*a+((b>>11)*255/31)*i)/255;gg=(gg*a+((b>>5&63)*255/63)*i)/255;bb=(bb*a+((b&31)*255/31)*i)/255;}o[Y*W+X]=(rr>>3)<<11|(gg>>2)<<5|bb>>3;}}}
 struct{u32 crtc,fb,flags,res;u32 ud[2];}f={crtc,kid[k],1,0,{++flipno,0}};long r=sc(54,kfd,0xC01864B0,(long)&f,0,0,0);if(r){static int n;if(n++<5)LOG("page flip %ld\n",r);}else pend=1;kcur=k;}
static int fbopen(void){kinit();fbfd=sc(5,(long)"/dev/null",2,0,0,0,0);LOG("fb0 -> fd %d\n",fbfd);return fbfd;}
static int keyfd=-1;
/* The editor calls sync() around every mount and save, which waits for the whole machine's
   writes (seconds on a busy SD card, even while it starts). Documents are written out one by
   one when they are closed instead; nothing else has to wait. */
static u8 docfd[1024];
void sync(void){}
static void kforget(void);
int close(int fd){if(fd>=0&&fd==keyfd){keyfd=-1;kforget();}if(fd>=0&&fd<1024&&docfd[fd]){docfd[fd]=0;LOG("document written out\n");sc(118,fd,0,0,0,0,0);}return ret(sc(6,fd,0,0,0,0,0));}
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
 case 0x4022:for(int i=0;i<6;i++){if(!six[i])six[i]=zc&&i<2?bfd[i]:mkbuf(FB*2);a[i]=six[i];}return 0;
 case 0x4020:a[1]=mkbuf(a[0]);return 0;
 case 0x4025:a[0]=2;a[1]=!cur[0];a[2]=!cur[1];a[3]=!cur[2];return 0;
 case 0x4049:a[0]=mkbuf(4096);lut=(u32*)map[a[0]&255];return 0;
 case 0x4042:en[0]=*(u8*)a;return 0; case 0x4044:en[1]=*(u8*)a;return 0; case 0x4046:en[2]=*(u8*)a;return 0;
 case 0x4043:px[0]=((u16*)a)[0];py[0]=((u16*)a)[1];return 0; case 0x4045:px[1]=((u16*)a)[0];py[1]=((u16*)a)[1];return 0;
 case 0x4047:px[2]=((u16*)a)[0];py[2]=((u16*)a)[1];if(nflip<12)LOG("hwc pos %d,%d en=%d\n",px[2],py[2],en[2]);return 0;
 case 0x4010:{u8*d=map[a[0]&255]+a[1],*s=map[a[4]&255]+a[5];u32 mode=a[9];u16*h=(u16*)a;int w=h[16],n=h[17];if(nblt++<6)LOG("blt d=%u+%x %d,%d /%dx%d s=%u+%x %d,%d /%dx%d %dx%d mode=%x\n",a[0],a[1],h[4],h[5],h[6],h[7],a[4],a[5],h[12],h[13],h[14],h[15],w,n,mode);
  if(zc)for(int i=0;i<2;i++)if((int)a[0]==bfd[i])body(i,a[1]+((h[7]+n)*h[4])*2u>FB?-1:w==W&&n==H&&!a[1]&&!h[6]&&!h[7]);d=map[a[0]&255]+a[1];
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
/* The editor reads every key event that has arrived and only then looks which letters are down:
   one pressed and released while it was busy (converting, drawing) is never seen, nor one released
   and pressed again. So a turn has one change of one key, and select then says "nothing more".
   The editor also drops a key that comes back within 50 ms of its release, as a bouncing contact.
   Being busy squeezes the time it sees, so kk or nn typed at an ordinary speed lost a letter: such
   a press waits until 55 ms have passed for the editor. A real bounce (under 15 ms) is still its. */
static u32 kq[256][4]; static u32 kqh,kqn; static int kturn,kchg; static u32 kupat[256],kupev[256]; static u8 kup[256];   /* events waiting; events and key changes in this turn; for each key let go: when the editor was told and when it was (ms) */
static u32 ms(void){long t[2]={0,0};sc(263,1,(long)t,0,0,0,0);return t[0]*1000u+t[1]/1000000;}
static void kforget(void){kqn=0;kturn=kchg=0;memset(kup,0,sizeof kup);}
static void kfill(void){while(kqn<256){u32 v[4];if(sc(3,keyfd,(long)v,16,0,0,0)!=16)break;memcpy(kq[(kqh+kqn++)&255],v,16);}}
static int turn(u32*r){kturn=kchg=0;r[keyfd/32]=0;return 0;}
static int keywait(u32*r){kfill();
 if(!kqn){if(again){again=0;if(zc)show2();}if(!kturn){struct{int fd;short ev,re;}p={keyfd,1,0};sc(168,(long)&p,1,16,0,0,0);kfill();}if(!kqn)return turn(r);}
 u32*v=kq[kqh&255],c=v[2]>>16&255;if((v[2]&0xffff)==1&&v[3]<2&&kchg)return turn(r);
 if((v[2]&0xffff)==1&&v[3]==1&&kup[c]&&(!(v[0]|v[1])||v[0]*1000+v[1]/1000-kupev[c]>=15)&&ms()-kupat[c]<55){long t[2]={0,2000000};sc(162,(long)t,0,0,0,0,0);return turn(r);}
 return 1;}
long read(int fd,void*b,ul n){if(fd<0||fd!=keyfd||n!=16){static long(*rd)(int,void*,ul);if(!rd)rd=dlsym((void*)-1,"read");return rd(fd,b,n);}
 if(!kqn)kfill();if(!kqn)return ret(-11);u32*v=kq[kqh&255];memcpy(b,v,16);kqh++;kqn--;kturn++;if((v[2]&0xffff)==1&&v[3]<2)kchg++;if((v[2]&0xffff)==1&&!v[3]){u32 c=v[2]>>16&255;kup[c]=1;kupat[c]=ms();kupev[c]=v[0]*1000+v[1]/1000;}return 16;}
int select(int n,void*r,void*w,void*e,long*tv){
 /* asked to leave: on the editor's own thread, its own power-off (saves the open text and
    the settings, then calls /sbin/poweroff, which system() above turns into an exit) */
 /* pomera FILE: once the editor is up, have its own loader open it (editor 0) */
 static int turns; if(n==keyfd+1&&keyfd>=0&&turns<40&&++turns==20)openfile();
 /* a request that comes while the editor is still starting would be lost: wait for its main
    loop, and repeat until it is gone */
 if(leave&&keyfd>=0&&n==keyfd+1&&turns>=25){static int k;if(k++%30==0){LOG("leaving\n");sc(10,(long)"/tmp/clean",0,0,0,0,0);if(!dirty())sc(6,sc(5,(long)"/tmp/clean",0101,0600,0,0,0),0,0,0,0,0);((int(*)(int))0xd3844)(0);}}
 if(keyfd>=0&&n==keyfd+1&&r&&!w&&!e&&tv&&!tv[0]&&!tv[1])return keywait(r);
 if(keyfd>=0&&n>keyfd&&r&&((u32*)r)[keyfd/32]>>keyfd%32&1){static int l;if(!l++)LOG("another way of waiting for a key: n=%d\n",n);
  if(kqn){memset(r,0,(n+31)/32*4);if(w)memset(w,0,(n+31)/32*4);if(e)memset(e,0,(n+31)/32*4);((u32*)r)[keyfd/32]=1u<<keyfd%32;return 1;}}
 long x=sc(142,n,(long)r,(long)w,(long)e,(long)tv,0);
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
