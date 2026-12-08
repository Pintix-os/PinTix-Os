typedef unsigned char u8; typedef unsigned short u16;
typedef unsigned int u32; typedef unsigned long u64;

/* ---------- libc minima ---------- */
void *memcpy(void*d,const void*s,u64 n){ u8*a=d; const u8*b=s; while(n--) *a++=*b++; return d; }
void *memset(void*d,int c,u64 n){ u8*a=d; while(n--) *a++=(u8)c; return d; }
void *memmove(void*d,const void*s,u64 n){
    u8*a=d; const u8*b=s;
    if(a<b){ while(n--) *a++=*b++; } else { a+=n; b+=n; while(n--) *--a=*--b; }
    return d;
}

/* ---------- puertos ---------- */
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline void outw(u16 p, u16 v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }

/* ---------- estado global de pantalla ---------- */
#define VGA ((volatile u16*)0xB8000)
#define GRAY 0x07
#define GREEN 0x0A
#define WHITE 0x0F
#define GC 38            /* columnas del terminal grafico */
#define GR 9             /* filas del terminal grafico */
static int row, col; static u8 attr = GRAY;
static int gui_active, gui_term_vis, browser_open, gdirty, req_close;
static u8 gch[GR][GC], gat[GR][GC];

static int tcols(void){ return gui_active ? GC : 80; }
static int trows(void){ return gui_active ? GR : 25; }
static void cursor(void){
    u16 pos = row*80 + col;
    outb(0x3D4,14); outb(0x3D5,pos>>8); outb(0x3D4,15); outb(0x3D5,pos&255);
}
static void tput(int r,int c,u8 ch,u8 a){
    if(gui_active){ gch[r][c]=ch; gat[r][c]=a; gdirty=1; }
    else VGA[r*80+c]=(u16)ch|((u16)a<<8);
}
static void tcur(void){ if(gui_active) gdirty=1; else cursor(); }
static void scroll(void){
    int R=trows(), C=tcols();
    if(gui_active){
        for(int r=0;r<R-1;r++) for(int c=0;c<C;c++){ gch[r][c]=gch[r+1][c]; gat[r][c]=gat[r+1][c]; }
        for(int c=0;c<C;c++){ gch[R-1][c]=' '; gat[R-1][c]=GRAY; }
        gdirty=1;
    } else {
        for(int i=0;i<80*24;i++) VGA[i]=VGA[i+80];
        for(int i=80*24;i<80*25;i++) VGA[i]=(u16)' '|((u16)GRAY<<8);
    }
    row=R-1;
}
static void putc(char c){
    int C=tcols(), R=trows();
    if(c=='\n'){ col=0; row++; }
    else if(c=='\b'){ if(col>0){ col--; tput(row,col,' ',attr); } }
    else { tput(row,col,(u8)c,attr); if(++col>=C){ col=0; row++; } }
    if(row>=R) scroll();
    tcur();
}
static void puts(const char*s){ while(*s) putc(*s++); }
static void putcol(const char*s,u8 a){ u8 o=attr; attr=a; puts(s); attr=o; }
static void putnum(u64 n){ char b[24]; int i=0; if(!n){putc('0');return;} while(n){b[i++]='0'+n%10;n/=10;} while(i) putc(b[--i]); }
static void cls(void){
    for(int r=0;r<trows();r++) for(int c=0;c<tcols();c++) tput(r,c,' ',GRAY);
    row=col=0; tcur();
}

/* ---------- cadenas ---------- */
static int slen(const char*s){ int n=0; while(s[n]) n++; return n; }
static int seq(const char*a,const char*b){ while(*a&&*a==*b){a++;b++;} return *a==*b; }
static void scpy(char*d,const char*s,int max){ int i=0; while(s[i]&&i<max-1){d[i]=s[i];i++;} d[i]=0; }
static void sapp(char*d,const char*s,int max){ int l=slen(d); scpy(d+l,s,max-l); }

/* ---------- tiempo (RTC) ---------- */
static u8 cmos(u8 r){ outb(0x70,r); return inb(0x71); }
static int rtc_sec(void){ u8 s=cmos(0); return (s&15)+(s>>4)*10; }
static void sleep_sec(int n){
    int last=rtc_sec(), c=0;
    while(c<n){ int s=rtc_sec(); if(s!=last){ last=s; c++; } }
}
static void ldelay(void){ for(volatile u64 i=0;i<3000000;i++); }

/* ---------- multitarea cooperativa ---------- */
typedef struct { int pid; const char*name; const char*state; u64 runs; void(*step)(void); int*vis; } Task;
static u64 ticks;
static void t_update(void){ ticks++; }
static void t_klogd(void){ }
static Task tasks[] = {
    {1,"init","S",0,0,0}, {2,"kupdate","R",0,t_update,0},
    {3,"klogd","S",0,t_klogd,0}, {4,"sh","R",0,0,0},
    {5,"sg","R",0,0,&gui_active}, {6,"xnaver","R",0,0,&browser_open}
};
#define NTASKS (int)(sizeof(tasks)/sizeof(tasks[0]))
static void schedule(void){
    for(int i=0;i<NTASKS;i++) if(tasks[i].step){ tasks[i].step(); tasks[i].runs++; }
}

/* ---------- mouse PS/2 ---------- */
static u8 mpk[3]; static int mi, mx=160, my=100, mb, clk_new, clk_x, clk_y;
static void mouse_byte(u8 b){
    if(mi==0 && !(b&8)) return;
    mpk[mi++]=b;
    if(mi<3) return;
    mi=0;
    int dx=mpk[1], dy=mpk[2];
    if(mpk[0]&0x10) dx-=256;
    if(mpk[0]&0x20) dy-=256;
    mx+=dx; my-=dy;
    if(mx<0) mx=0; if(mx>319) mx=319;
    if(my<0) my=0; if(my>199) my=199;
    int btn=mpk[0]&1;
    if(btn && !mb){ clk_new=1; clk_x=mx; clk_y=my; }
    mb=btn; gdirty=1;
}
static void kbc_wait_in(void){ for(int i=0;i<100000 && (inb(0x64)&2);i++); }
static int kbc_wait_out(void){ for(int i=0;i<100000;i++) if(inb(0x64)&1) return 1; return 0; }
static void mouse_cmd(u8 v){
    kbc_wait_in(); outb(0x64,0xD4); kbc_wait_in(); outb(0x60,v);
    if(kbc_wait_out()) inb(0x60);
}
static void mouse_init(void){
    while(inb(0x64)&1) inb(0x60);
    kbc_wait_in(); outb(0x64,0xA8);
    kbc_wait_in(); outb(0x64,0x20); kbc_wait_out();
    u8 cfg=inb(0x60) & ~0x20;
    kbc_wait_in(); outb(0x64,0x60); kbc_wait_in(); outb(0x60,cfg);
    mouse_cmd(0xF6); mouse_cmd(0xF4);
    mi=0; mb=0; clk_new=0;
}

/* ---------- teclado PS/2 y distribuciones ---------- */
static const char km0[]  = "\0" "\033" "1234567890-=" "\b" "\t" "qwertyuiop[]" "\n" "\0"
                           "asdfghjkl;'`" "\0" "\\" "zxcvbnm,./" "\0" "*" "\0" " ";
static const char kms0[] = "\0" "\033" "!@#$%^&*()_+" "\b" "\t" "QWERTYUIOP{}" "\n" "\0"
                           "ASDFGHJKL:\"~" "\0" "|" "ZXCVBNM<>?" "\0" "*" "\0" " ";
static char km[2][88], kms[2][88];
static int layout;   /* 0 = en, 1 = es */
static void build_maps(void){
    for(int l=0;l<2;l++) for(int i=0;i<58;i++){ km[l][i]=km0[i]; kms[l][i]=kms0[i]; }
#define ES(sc,n,s) do{ km[1][sc]=(char)(n); kms[1][sc]=(char)(s); }while(0)
    ES(0x29,0xA7,0xA6); ES(0x03,'2','"');  ES(0x04,'3',0xFA); ES(0x05,'4','$');
    ES(0x06,'5','%');   ES(0x07,'6','&');  ES(0x08,'7','/');  ES(0x09,'8','(');
    ES(0x0A,'9',')');   ES(0x0B,'0','=');  ES(0x0C,'\'','?'); ES(0x0D,0xAD,0xA8);
    ES(0x1A,'`','^');   ES(0x1B,'+','*');  ES(0x27,0xA4,0xA5); ES(0x28,'\'','"');
    ES(0x2B,0x87,0x80); ES(0x33,',',';');  ES(0x34,'.',':');  ES(0x35,'-','_');
    ES(0x56,'<','>');
}
static int shift, ext, ctrl, altgr;
static int ps2_poll(void){
    u8 st=inb(0x64);
    if(!(st&1)) return 0;
    u8 sc=inb(0x60);
    if(st&0x20){ mouse_byte(sc); return 0; }
    if(sc==0xE0){ ext=1; return 0; }
    if(ext){
        ext=0;
        if(sc==0x38){ altgr=1; return 0; }
        if(sc==0xB8){ altgr=0; return 0; }
        switch(sc){
            case 0x48: return 0x11; case 0x50: return 0x12;
            case 0x4B: return 0x13; case 0x4D: return 0x14;
            case 0x53: return 0x15; case 0x49: return 0x16; case 0x51: return 0x17;
        }
        return 0;
    }
    if(sc==0x2A||sc==0x36){ shift=1; return 0; }
    if(sc==0xAA||sc==0xB6){ shift=0; return 0; }
    if(sc==0x1D){ ctrl=1; return 0; }
    if(sc==0x9D){ ctrl=0; return 0; }
    if((sc&0x80)||sc>=88) return 0;
    if(altgr && layout==1){
        switch(sc){
            case 0x02: return '|'; case 0x03: return '@'; case 0x04: return '#';
            case 0x05: return '~'; case 0x1A: return '['; case 0x1B: return ']';
            case 0x28: return '{'; case 0x2B: return '}'; case 0x29: return '\\';
        }
    }
    return (u8)(shift ? kms[layout][sc] : km[layout][sc]);
}
#define key_get ps2_poll

/* ---------- sistema de archivos en RAM ---------- */
#define NF 40
#define FSZ 2048
typedef struct { char name[24]; int used, dir, len; char data[FSZ]; } Node;
static Node fs[NF];
static int fs_find(const char*n){ for(int i=0;i<NF;i++) if(fs[i].used&&seq(fs[i].name,n)) return i; return -1; }
static int fs_add(const char*n,int dir){
    for(int i=0;i<NF;i++) if(!fs[i].used){ scpy(fs[i].name,n,24); fs[i].used=1; fs[i].dir=dir; fs[i].len=0; fs[i].data[0]=0; return i; }
    return -1;
}
static void fs_set(const char*n,const char*txt){
    int i=fs_add(n,0); if(i<0) return;
    int l=slen(txt); if(l>FSZ-1) l=FSZ-1;
    memcpy(fs[i].data,txt,l); fs[i].data[l]=0; fs[i].len=l;
}

/* ---------- hardware info ---------- */
static void cpuid(u32 l,u32*a,u32*b,u32*c,u32*d){
    __asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"a"(l),"c"(0));
}
static void cpu_brand(char*out){
    u32 r[12]; for(int i=0;i<3;i++) cpuid(0x80000002+i,&r[i*4],&r[i*4+1],&r[i*4+2],&r[i*4+3]);
    char*p=(char*)r; int k=0; while(*p==' ') p++;
    while(*p&&k<47) out[k++]=*p++;
    out[k]=0;
}
static u64 mem_mb(void){
    u64 blk=cmos(0x34)|((u64)cmos(0x35)<<8);
    if(blk) return 16+blk/16;
    return 1+(cmos(0x30)|((u64)cmos(0x31)<<8))/1024;
}

/* ================= MODO GRAFICO (VGA 320x200x256) ================= */
#define SW 320
#define SH 200
static u8 fb[SW*SH] __attribute__((aligned(16)));
static u8 font[256*16];

static const u8 REG_G320[61] = {
    0x63,
    0x03,0x01,0x0F,0x00,0x0E,
    0x5F,0x4F,0x50,0x82,0x54,0x80,0xBF,0x1F,0x00,0x41,0x00,0x00,0x00,0x00,0x00,0x00,
    0x9C,0x0E,0x8F,0x28,0x40,0x96,0xB9,0xA3,0xFF,
    0x00,0x00,0x00,0x00,0x00,0x40,0x05,0x0F,0xFF,
    0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F,
    0x41,0x00,0x0F,0x00,0x00
};
static const u8 REG_T80[61] = {
    0x67,
    0x03,0x00,0x03,0x00,0x02,
    0x5F,0x4F,0x50,0x82,0x55,0x81,0xBF,0x1F,0x00,0x4F,0x0D,0x0E,0x00,0x00,0x00,0x50,
    0x9C,0x0E,0x8F,0x28,0x1F,0x96,0xB9,0xA3,0xFF,
    0x00,0x00,0x00,0x00,0x00,0x10,0x0E,0x00,0xFF,
    0x00,0x01,0x02,0x03,0x04,0x05,0x14,0x07,0x38,0x39,0x3A,0x3B,0x3C,0x3D,0x3E,0x3F,
    0x0C,0x00,0x0F,0x08,0x00
};
static void vga_regs(const u8*t){
    u8 c[25];
    outb(0x3C2,t[0]);
    for(int i=0;i<5;i++){ outb(0x3C4,i); outb(0x3C5,t[1+i]); }
    for(int i=0;i<25;i++) c[i]=t[6+i];
    c[0x03]|=0x80; c[0x11]&=~0x80;
    outb(0x3D4,0x03); outb(0x3D5,inb(0x3D5)|0x80);
    outb(0x3D4,0x11); outb(0x3D5,inb(0x3D5)&~0x80);
    for(int i=0;i<25;i++){ outb(0x3D4,i); outb(0x3D5,c[i]); }
    for(int i=0;i<9;i++){ outb(0x3CE,i); outb(0x3CF,t[31+i]); }
    for(int i=0;i<21;i++){ inb(0x3DA); outb(0x3C0,i); outb(0x3C0,t[40+i]); }
    inb(0x3DA); outb(0x3C0,0x20);
}
static void font_access(int on){
    if(on){
        outb(0x3C4,2); outb(0x3C5,4); outb(0x3C4,4); outb(0x3C5,7);
        outb(0x3CE,4); outb(0x3CF,2); outb(0x3CE,5); outb(0x3CF,0); outb(0x3CE,6); outb(0x3CF,4);
    } else {
        outb(0x3C4,2); outb(0x3C5,3); outb(0x3C4,4); outb(0x3C5,2);
        outb(0x3CE,4); outb(0x3CF,0); outb(0x3CE,5); outb(0x3CF,0x10); outb(0x3CE,6); outb(0x3CF,0x0E);
    }
}
static void font_save(void){
    volatile u8*p=(volatile u8*)0xA0000;
    font_access(1);
    for(int i=0;i<256;i++) for(int j=0;j<16;j++) font[i*16+j]=p[i*32+j];
    font_access(0);
}
static void font_restore(void){
    volatile u8*p=(volatile u8*)0xA0000;
    font_access(1);
    for(int i=0;i<256;i++){ for(int j=0;j<16;j++) p[i*32+j]=font[i*16+j]; for(int j=16;j<32;j++) p[i*32+j]=0; }
    font_access(0);
}
static void pal(int i,int r,int g,int b){ outb(0x3C8,i); outb(0x3C9,r); outb(0x3C9,g); outb(0x3C9,b); }
static void palette(void){
    static const u8 c[16][3]={{0,0,0},{0,0,42},{0,42,0},{0,42,42},{42,0,0},{42,0,42},{42,21,0},{42,42,42},
        {21,21,21},{21,21,63},{21,63,21},{21,63,63},{63,21,21},{63,21,63},{63,63,21},{63,63,63}};
    for(int i=0;i<16;i++) pal(i,c[i][0],c[i][1],c[i][2]);
    pal(16,30,48,63);   /* azul claro del escritorio */
}

/* ---- primitivas de dibujo ---- */
static void fill(int x,int y,int w,int h,u8 c){
    for(int j=y;j<y+h;j++){ if(j<0||j>=SH) continue; for(int i=x;i<x+w;i++) if(i>=0&&i<SW) fb[j*SW+i]=c; }
}
static void glyph(int x,int y,u8 ch,u8 fg,int bg){
    for(int r=0;r<16;r++){
        u8 bits=font[ch*16+r]; int py=y+r; if(py<0||py>=SH) continue;
        for(int b=0;b<8;b++){
            int px=x+b; if(px<0||px>=SW) continue;
            if(bits&(0x80>>b)) fb[py*SW+px]=fg; else if(bg>=0) fb[py*SW+px]=(u8)bg;
        }
    }
}
static void gtext(int x,int y,const char*s,u8 fg,int bg){ while(*s){ glyph(x,y,(u8)*s,fg,bg); x+=8; s++; } }
static void frame3d(int x,int y,int w,int h,int raised){
    u8 hi=raised?15:8, lo=raised?8:15;
    fill(x,y,w,1,hi); fill(x,y,1,h,hi); fill(x,y+h-1,w,1,lo); fill(x+w-1,y,1,h,lo);
}
#define WX 4
#define WY 6
#define WW 312
#define WH 166
#define CX 8
#define CY 24
#define BTN_X 298
#define BTN_Y 10
static void button(int x,int y,int kind){
    fill(x,y,14,12,7); frame3d(x,y,14,12,1);
    if(kind==0){ for(int i=0;i<6;i++){ fill(x+4+i,y+3+i,2,1,0); fill(x+8-i,y+3+i,2,1,0); } }
    else if(kind==1){ fill(x+3,y+3,8,2,0); fill(x+3,y+8,8,1,0); fill(x+3,y+3,1,6,0); fill(x+10,y+3,1,6,0); }
    else { fill(x+3,y+8,8,2,0); }
}
static void draw_window(const char*title){
    fill(WX,WY,WW,WH,7); frame3d(WX,WY,WW,WH,1);
    fill(WX+2,WY+2,WW-4,16,8);
    gtext(WX+6,WY+2,title,15,-1);
    button(BTN_X,BTN_Y,0); button(BTN_X-16,BTN_Y,1); button(BTN_X-32,BTN_Y,2);
    frame3d(CX-1,CY-1,306,146,0);
}

/* ---- navegador html (xnaver) ---- */
#define BC 38
#define BL 120
static u8 bch[BL][BC], bat[BL][BC], blk[BL][BC];
static char bhref[16][24], btitle[28], bname[24], hist[8][24];
static int nbl, nhist, blines, bscroll, lr, lc, wl, needsp, cur_link, in_title, skipmode;
static char wb[64]; static u8 wattr, cur_at; static int wlink;

static void b_reset(void){
    for(int r=0;r<BL;r++) for(int c=0;c<BC;c++){ bch[r][c]=' '; bat[r][c]=0xF0; blk[r][c]=0; }
    lr=lc=wl=needsp=nbl=cur_link=in_title=skipmode=0; cur_at=0xF0; btitle[0]=0;
}
static void b_put(u8 ch,u8 at,u8 lk){ if(lr<BL&&lc<BC){ bch[lr][lc]=ch; bat[lr][lc]=at; blk[lr][lc]=lk; } lc++; }
static void b_nl(void){ lr++; lc=0; needsp=0; if(lr>=BL) lr=BL-1; }
static void b_flush(void){
    if(!wl) return;
    if(lc>0){ if(lc+1+wl>BC) b_nl(); else if(needsp) b_put(' ',0xF0,0); }
    for(int i=0;i<wl;i++){ if(lc>=BC) b_nl(); b_put((u8)wb[i],wattr,(u8)wlink); }
    wl=0; needsp=0;
}
static void b_text(char c){
    if(in_title){ int l=slen(btitle); if(l<26){ btitle[l]=c; btitle[l+1]=0; } return; }
    if(c==' '){ b_flush(); needsp=1; return; }
    if(wl>=40) b_flush();
    if(!wl){ wattr=cur_at; wlink=cur_link; }
    wb[wl++]=c;
}
static char lc_(char c){ return (c>='A'&&c<='Z')? c+32 : c; }
static int tag_is(const char*t,const char*n){
    int i=0; while(n[i]){ if(lc_(t[i])!=n[i]) return 0; i++; }
    return t[i]==0||t[i]==' ';
}
static void b_tag(char*t){
    int cl=(t[0]=='/'); char*nm=t+cl;
    if(skipmode){ if(cl&&(tag_is(nm,"script")||tag_is(nm,"style"))) skipmode=0; return; }
    if(tag_is(nm,"script")||tag_is(nm,"style")){ if(!cl) skipmode=1; return; }
    if(tag_is(nm,"title")){ b_flush(); in_title=!cl; return; }
    b_flush();
    if(lc_(nm[0])=='h' && nm[1]>='1' && nm[1]<='6' && (nm[2]==0||nm[2]==' ')){
        if(!cl){ if(lc>0) b_nl(); cur_at=0xF4; } else { if(lc>0) b_nl(); b_nl(); cur_at=0xF0; }
    }
    else if(tag_is(nm,"p")){ if(lc>0) b_nl(); if(cl) b_nl(); }
    else if(tag_is(nm,"br")) b_nl();
    else if(tag_is(nm,"hr")){ if(lc>0) b_nl(); for(int i=0;i<BC;i++) b_put(0xC4,0xF8,0); b_nl(); }
    else if(tag_is(nm,"li")){ if(!cl){ if(lc>0) b_nl(); b_put(0x07,0xF0,0); b_put(' ',0xF0,0); } }
    else if(tag_is(nm,"ul")||tag_is(nm,"ol")||tag_is(nm,"div")||tag_is(nm,"tr")){ if(lc>0) b_nl(); }
    else if(tag_is(nm,"a")){
        if(cl){ cur_link=0; cur_at=0xF0; }
        else {
            for(char*p=t;*p;p++) if(lc_(p[0])=='h'&&lc_(p[1])=='r'&&lc_(p[2])=='e'&&lc_(p[3])=='f'&&p[4]=='='){
                char*q=p+5; char qc=0; if(*q=='"'||*q=='\''){ qc=*q; q++; }
                int k=0; while(*q && *q!=qc && !(qc==0&&*q==' ') && k<23) bhref[nbl][k++]=*q++;
                bhref[nbl][k]=0;
                if(nbl<15){ nbl++; cur_link=nbl; cur_at=0xF1; }
                break;
            }
        }
    }
    else if(tag_is(nm,"b")||tag_is(nm,"strong")){ if(!cur_link) cur_at = cl?0xF0:0xF6; }
}
static void b_parse(const char*s,int n){
    b_reset();
    for(int i=0;i<n;i++){
        char c=s[i];
        if(c=='<'){
            char t[64]; int k=0; i++;
            while(i<n && s[i]!='>'){ if(k<63){ char d=s[i]; if(d=='\n'||d=='\t'||d=='\r') d=' '; t[k++]=d; } i++; }
            t[k]=0; b_tag(t);
        }
        else if(skipmode) continue;
        else if(c=='&'){
            char e[8]; int k=0, j=i+1;
            while(j<n && s[j]!=';' && s[j]!=' ' && k<6) e[k++]=s[j++];
            e[k]=0;
            if(j<n && s[j]==';'){
                char r='?';
                if(seq(e,"lt")) r='<'; else if(seq(e,"gt")) r='>'; else if(seq(e,"amp")) r='&';
                else if(seq(e,"quot")) r='"'; else if(seq(e,"nbsp")) r=' ';
                b_text(r); i=j;
            } else b_text('&');
        }
        else if(c=='\n'||c=='\r'||c=='\t') b_text(' ');
        else b_text(c);
    }
    b_flush();
    blines=lr+(lc>0?1:0);
}
static void b_load(const char*name){
    scpy(bname,name,24);
    int i=fs_find(name);
    if(i<0||fs[i].dir){
        char tmp[96]; scpy(tmp,"<h1>404 Not Found</h1><p>No such page: ",96);
        sapp(tmp,name,96); sapp(tmp,"</p>",96);
        b_parse(tmp,slen(tmp));
    } else b_parse(fs[i].data,fs[i].len);
    bscroll=0; gdirty=1;
}
static void b_navigate(const char*href){
    if(href[0]=='.'&&href[1]=='/') href+=2;
    if(nhist<8) scpy(hist[nhist++],bname,24);
    else { for(int i=0;i<7;i++) scpy(hist[i],hist[i+1],24); scpy(hist[7],bname,24); }
    b_load(href);
}

/* ---- dibujo de ventanas, escritorio y raton ---- */
static const char*arrow[14]={
    "X.........","XX........","XWX.......","XWWX......","XWWWX.....","XWWWWX....","XWWWWWX...",
    "XWWWWWWX..","XWWWWXXXX.","XWXXWX....","XX.XWX....","X...XWX...","....XWX...",".....XX..." };
static const char hexd[]="0123456789ABCDEF";
static void draw_term(void){
    draw_window("Shell");
    fill(CX,CY,304,144,0);
    for(int r=0;r<GR;r++) for(int c=0;c<GC;c++){
        u8 ch=gch[r][c], at=gat[r][c];
        if(ch==' ' && (at>>4)==0) continue;
        glyph(CX+c*8,CY+r*16,ch,at&15,at>>4);
    }
    if(!browser_open) fill(CX+col*8,CY+row*16+13,8,3,7);
}
static void draw_browser(void){
    char t[40]; scpy(t,"Xnaver",40);
    if(btitle[0]){ sapp(t," - ",40); sapp(t,btitle,40); }
    t[30]=0;
    draw_window(t);
    fill(CX,CY,304,144,15);
    fill(CX,CY,304,16,7); frame3d(CX,CY,304,16,1);
    gtext(CX+4,CY,bname,0,-1);
    for(int r=1;r<9;r++){
        int ln=bscroll+r-1; if(ln>=BL) break;
        for(int c=0;c<BC;c++){
            u8 ch=bch[ln][c], at=bat[ln][c];
            if(ch==' ' && (at>>4)==15) continue;
            glyph(CX+c*8,CY+r*16,ch,at&15,at>>4);
            if(blk[ln][c]) fill(CX+c*8,CY+r*16+15,8,1,at&15);
        }
    }
}
static void gui_render(void){
    fill(0,0,SW,180,16);
    if(gui_term_vis) draw_term();
    if(browser_open) draw_browser();
    fill(0,180,SW,20,7); fill(0,180,SW,1,15);
    button(4,184,1);
    gtext(22,182,"Pintix 2.3",0,-1);
    if(gui_term_vis){ fill(120,182,48,16,7); frame3d(120,182,48,16,browser_open?1:0); gtext(124,182,"Shell",0,-1); }
    if(browser_open){ fill(172,182,56,16,7); frame3d(172,182,56,16,0); gtext(176,182,"Xnaver",0,-1); }
    u8 h=cmos(4), m=cmos(2); char ck[6]={hexd[(h>>4)&15],hexd[h&15],':',hexd[(m>>4)&15],hexd[m&15],0};
    gtext(SW-48,182,ck,0,-1);
    for(int r=0;r<14;r++) for(int c=0;c<10;c++){
        char a=arrow[r][c]; if(a=='.') continue;
        int x=mx+c,y=my+r; if(x<SW&&y<SH) fb[y*SW+x]=(a=='X')?0:15;
    }
    volatile u32*d=(volatile u32*)0xA0000; u32*s=(u32*)fb;
    for(int i=0;i<SW*SH/4;i++) d[i]=s[i];
    gdirty=0;
}
static void gui_enter(int termvis){
    const char*logs[]={ "sg: starting graphical interface",
        "vga0: saving console font (256 glyphs)", "vga0: switching to mode 320x200, 256 colors",
        "mouse0 at isa0 port 0x60 (aux) ... ok", "sg: desktop ready" };
    for(int i=0;i<5;i++){ puts(logs[i]); putc('\n'); ldelay(); }
    font_save();
    vga_regs(REG_G320);
    palette();
    mouse_init();
    gui_active=1; gui_term_vis=termvis; req_close=0;
    cls(); gdirty=1; gui_render();
}
static void gui_leave(void){
    mouse_cmd(0xF5);
    gui_active=0; gui_term_vis=0; browser_open=0;
    vga_regs(REG_T80);
    font_restore();
    attr=GRAY; cls();
}
static void browser_run(const char*name){
    b_load(name); nhist=0; browser_open=1; gdirty=1;
    int quit=0;
    while(!quit && gui_active){
        int c=key_get();
        if(clk_new){
            clk_new=0; int x=clk_x, y=clk_y;
            if(x>=BTN_X&&x<BTN_X+14&&y>=BTN_Y&&y<BTN_Y+12) quit=1;
            else if(x>=CX&&x<CX+304&&y>=CY+16&&y<CY+144){
                int ln=bscroll+(y-CY)/16-1, cc=(x-CX)/8;
                if(ln<BL && blk[ln][cc]){ char h[24]; scpy(h,bhref[blk[ln][cc]-1],24); b_navigate(h); }
            }
        }
        if(c==0x11 && bscroll>0){ bscroll--; gdirty=1; }
        if(c==0x12 && bscroll<blines-8){ bscroll++; gdirty=1; }
        if(c==0x16){ bscroll-=8; if(bscroll<0) bscroll=0; gdirty=1; }
        if(c==0x17){ bscroll+=8; if(bscroll>blines-8) bscroll=blines-8; if(bscroll<0) bscroll=0; gdirty=1; }
        if(c=='\b' && nhist>0){ nhist--; char h[24]; scpy(h,hist[nhist],24); b_load(h); }
        if(c==27||c=='q') quit=1;
        schedule();
        if(gdirty) gui_render();
    }
    browser_open=0; gdirty=1;
}

/* ---------- lectura de linea ---------- */
static int readline(char*buf,int max,int hide){
    int n=0;
    for(;;){
        int c=key_get();
        if(gui_active){
            if(clk_new){
                clk_new=0;
                if(gui_term_vis && clk_x>=BTN_X&&clk_x<BTN_X+14&&clk_y>=BTN_Y&&clk_y<BTN_Y+12) req_close=1;
            }
            if(req_close){ buf[0]=0; return -1; }
        }
        if(!c){ schedule(); if(gui_active&&gdirty) gui_render(); continue; }
        if(c=='\n'){ putc('\n'); buf[n]=0; return n; }
        if(c=='\b'){ if(n>0){ n--; putc('\b'); } continue; }
        if(c>=32 && c<256 && n<max-1){ buf[n++]=(char)c; putc(hide?'#':(char)c); }
    }
}

/* ---------- editor de texto ---------- */
static char edbuf[FSZ];
static void idle(void){ schedule(); if(gui_active&&gdirty) gui_render(); }
static void editor(Node*nd){
    int len=nd->len, pos=len, top=0, left=0;
    memcpy(edbuf,nd->data,len);
    for(;;){
        int R=trows(), C=tcols(), cl=0, cc=0;
        for(int i=0;i<pos;i++){ if(edbuf[i]=='\n'){ cl++; cc=0; } else cc++; }
        if(cl<top) top=cl;
        if(cl>=top+R-1) top=cl-(R-2);
        left = (cc>=C)? cc-C+1 : 0;
        for(int r=0;r<R;r++) for(int c=0;c<C;c++) tput(r,c,' ',GRAY);
        int l=0,c2=0;
        for(int i=0;i<len;i++){
            if(edbuf[i]=='\n'){ l++; c2=0; continue; }
            if(l>=top && l<top+R-1 && c2>=left && c2-left<C) tput(l-top,c2-left,(u8)edbuf[i],GRAY);
            c2++;
        }
        const char*st="Esc=save+exit  Ctrl+Q=quit";
        for(int i=0;st[i]&&i<C;i++) tput(R-1,i,(u8)st[i],0x70);
        row=cl-top; col=cc-left; tcur();
        if(gui_active) gui_render();
        int k=0;
        while(!(k=key_get())){ idle(); if(gui_active&&req_close) k=27; }
        if(k==27){ memcpy(nd->data,edbuf,len); nd->data[len]=0; nd->len=len; return; }
        if(ctrl && (k=='q'||k=='Q')) return;
        if(ctrl && (k=='s'||k=='S')){ memcpy(nd->data,edbuf,len); nd->data[len]=0; nd->len=len; continue; }
        if(k==0x13){ if(pos>0) pos--; }
        else if(k==0x14){ if(pos<len) pos++; }
        else if(k==0x11||k==0x12){
            int ls=pos; while(ls>0 && edbuf[ls-1]!='\n') ls--;
            int cx=pos-ls;
            if(k==0x11){
                if(ls>0){ int pe=ls-1, ps=pe; while(ps>0 && edbuf[ps-1]!='\n') ps--; int pl=pe-ps; pos=ps+(cx<pl?cx:pl); }
            } else {
                int le=pos; while(le<len && edbuf[le]!='\n') le++;
                if(le<len){ int ns=le+1, ne=ns; while(ne<len && edbuf[ne]!='\n') ne++; int nl=ne-ns; pos=ns+(cx<nl?cx:nl); }
            }
        }
        else if(k==0x15){ if(pos<len){ memmove(edbuf+pos,edbuf+pos+1,len-pos-1); len--; } }
        else if(k=='\b'){ if(pos>0){ memmove(edbuf+pos-1,edbuf+pos,len-pos); pos--; len--; } }
        else if((k=='\n'||k>=32||k=='\t') && !ctrl){
            int add = (k=='\t')?2:1;
            if(len+add<FSZ-1){
                memmove(edbuf+pos+add,edbuf+pos,len-pos);
                if(k=='\t'){ edbuf[pos]=' '; edbuf[pos+1]=' '; } else edbuf[pos]=(char)k;
                pos+=add; len+=add;
            }
        }
    }
}

/* ---------- apagado / reinicio ---------- */
static void poweroff(void){
    puts("syncing disks... done\n");
    puts("The system is halted. You may now turn off the power.\n");
    if(gui_active){ gdirty=1; gui_render(); }
    outw(0x604,0x2000); outw(0xB004,0x2000); outw(0x4004,0x3400);
    for(;;) __asm__ volatile("hlt");
}
static void do_reboot(void){
    puts("Stopping system daemons: update klogd ... done\n"); ldelay();
    puts("Unmounting filesystems: ramfs0 ... done\n"); ldelay();
    puts("syncing disks... done\n"); ldelay();
    puts("Restarting system.\n");
    if(gui_active){ gdirty=1; gui_render(); }
    ldelay();
    for(int i=0;i<100000;i++){ if(!(inb(0x64)&2)) break; }
    outb(0x64,0xFE);
    for(;;) __asm__ volatile("hlt");
}

/* ---------- comandos ---------- */
static void shell(void);
static void c_help(void){
    puts("Pintix 2.3 command summary\n\n");
    puts("NAME     ARGUMENTS   DESCRIPTION\n");
    puts("-------  ----------  ------------------------\n");
    puts("help                 this list of commands\n");
    puts("lof                  list files/directories\n");
    puts("cf       file        create an empty file\n");
    puts("df       file        delete a file\n");
    puts("cdf      name        create a directory\n");
    puts("ddf      name        delete a directory\n");
    puts("Editor   file        edit a file (Esc saves)\n");
    puts("setkm    es|en       set keyboard layout\n");
    puts("sdata                machine data\n");
    puts("osdata               operating system data\n");
    puts("spa                  active processes\n");
    puts("sgstart              start graphical interface\n");
    puts("xnaver   file.html   open html in browser\n");
    puts("exit                 close graphical interface\n");
    puts("reboot               restart the system\n");
    puts("poweroff             halt the system\n");
}
static void c_lof(void){
    int n=0;
    for(int i=0;i<NF;i++) if(fs[i].used){
        if(fs[i].dir){ putcol("d ",WHITE); puts(fs[i].name); puts("/\n"); }
        else { puts("- "); puts(fs[i].name); puts("  "); putnum(fs[i].len); puts("b\n"); }
        n++;
    }
    putnum(n); puts(" entries\n");
}
static void c_sdata(void){
    char b[48]; cpu_brand(b);
    puts("hostname : pintix\n");
    puts("machine  : x86_64 (amd64)\n");
    puts("cpu0     : "); puts(b); putc('\n');
    puts("real mem : "); putnum(mem_mb()); puts(" MB\n");
    puts("display  : vga 80x25 / 320x200\n");
    puts("keyboard : "); puts(layout?"es":"en"); putc('\n');
}
static void c_osdata(void){
    puts("Pintix 2.3 (amd64) #1\n");
    puts("kernel   : monolithic, in C\n");
    puts("sched    : cooperative\n");
    puts("rootfs   : ramfs (volatile)\n");
    puts("gui      : sg 320x200, xnaver\n");
}
static void c_spa(void){
    puts("  PID  STAT  RUNS    COMMAND\n");
    for(int i=0;i<NTASKS;i++){
        if(tasks[i].vis && !*tasks[i].vis) continue;
        puts("  "); putnum(tasks[i].pid); puts("    ");
        puts(tasks[i].state); puts("     "); putnum(tasks[i].runs);
        puts("      "); puts(tasks[i].name); putc('\n');
    }
}
static void run(char*line){
    char*arg=line; while(*arg&&*arg!=' ') arg++;
    if(*arg){ *arg++=0; while(*arg==' ') arg++; }
    if(!*line) return;
    if(seq(line,"help")) c_help();
    else if(seq(line,"lof")) c_lof();
    else if(seq(line,"sdata")) c_sdata();
    else if(seq(line,"osdata")) c_osdata();
    else if(seq(line,"spa")) c_spa();
    else if(seq(line,"poweroff")) poweroff();
    else if(seq(line,"reboot")) do_reboot();
    else if(seq(line,"cf")||seq(line,"cdf")){
        int d=seq(line,"cdf");
        if(!*arg) puts("usage: cf|cdf name\n");
        else if(fs_find(arg)>=0) puts("already exists\n");
        else if(fs_add(arg,d)<0) puts("no space left on device\n");
    }
    else if(seq(line,"df")||seq(line,"ddf")){
        int d=seq(line,"ddf"), i=*arg?fs_find(arg):-1;
        if(!*arg) puts("usage: df|ddf name\n");
        else if(i<0) puts("no such file or directory\n");
        else if(fs[i].dir!=d) puts(d?"not a directory\n":"is a directory (use ddf)\n");
        else fs[i].used=0;
    }
    else if(seq(line,"setkm")){
        if(seq(arg,"es")){ layout=1; puts("keyboard layout: es\n"); }
        else if(seq(arg,"en")){ layout=0; puts("keyboard layout: en\n"); }
        else puts("usage: setkm es|en\n");
    }
    else if(seq(line,"Editor")||seq(line,"editor")){
        if(!*arg){ puts("usage: Editor file\n"); return; }
        int i=fs_find(arg);
        if(i>=0 && fs[i].dir){ puts("is a directory\n"); return; }
        if(i<0) i=fs_add(arg,0);
        if(i<0){ puts("no space left on device\n"); return; }
        editor(&fs[i]);
        attr=GRAY; cls();
    }
    else if(seq(line,"sgstart")){
        if(gui_active){ puts("sg: already running\n"); return; }
        gui_enter(1);
        shell();
        gui_leave();
    }
    else if(seq(line,"xnaver")){
        if(!*arg){ puts("usage: xnaver file.html\n"); return; }
        int i=fs_find(arg);
        if(i<0||fs[i].dir){ puts("xnaver: file not found\n"); return; }
        if(gui_active) browser_run(arg);
        else { gui_enter(0); browser_run(arg); gui_leave(); }
    }
    else if(seq(line,"exit")){
        if(gui_active) req_close=1; else puts("exit: use poweroff to halt\n");
    }
    else { puts(line); puts(": command not found\n"); }
}
static void shell(void){
    char line[80];
    for(;;){
        puts("pintix:/$ ");
        if(readline(line,80,0)<0) return;
        run(line);
    }
}

/* ---------- arranque ---------- */
static void boot(void){
    cls();
    puts("Booting The System. . . ");
    int c=col, r=row;
    putcol("[Wait]",WHITE);
    sleep_sec(3);
    col=c; row=r; putcol("[OK]",GREEN); puts("  \n");
    puts("(ID 0.1) Process 1 Booting. (000001 boot)\n\n");
    const char*logs[]={
        "Pintix 2.3 (amd64) #1: kernel build",
        "cpu0: x86_64 long mode enabled",
        0,
        "avail mem = ok",
        "tty0 at vga0: console 80x25",
        "kbd0 at isa0 port 0x60/0x64",
        "rtc0 at isa0 port 0x70/0x71",
        "ramfs0: root filesystem mounted",
        "checking root filesystem... ok",
        "clearing /tmp",
        "starting kernel daemons: update klogd",
        "starting local daemons: none",
    };
    for(int i=0;i<12;i++){
        if(!logs[i]){ puts("real mem  = "); putnum(mem_mb()); puts(" MB\n"); }
        else { puts(logs[i]); putc('\n'); }
        ldelay();
    }
    putc('\n');
    puts("!\xad" "Welcome to Pintix 2.3, a Own-OS in C.\n");
    puts("to start please log in into your account\n\n");
}

void kmain(void){
    build_maps();
    fs_add("bin",1); fs_add("etc",1); fs_add("home",1); fs_add("tmp",1);
    fs_set("README","Pintix 2.3\nTry: xnaver index.html\n");
    fs_set("index.html",
        "<html><head><title>Pintix Home</title></head><body>"
        "<h1>Welcome to Pintix</h1>"
        "<p>This page is shown by <b>Xnaver</b>, the offline browser.</p>"
        "<hr><ul><li><a href='about.html'>About this system</a></li>"
        "<li><a href='nothing.html'>A missing page</a></li></ul>"
        "<p>Make your own pages with the command Editor.</p></body></html>");
    fs_set("about.html",
        "<html><head><title>About</title></head><body>"
        "<h1>About Pintix 2.3</h1>"
        "<p>A small operating system written in C.</p>"
        "<ul><li>x86_64 kernel</li><li>cooperative multitasking</li>"
        "<li>text console and simple GUI</li></ul>"
        "<p><a href='index.html'>Back to home</a></p></body></html>");
    boot();
    char user[32], pass[32];
    for(;;){
        puts("login: ");    readline(user,32,0);
        puts("password: "); readline(pass,32,1);
        if(seq(user,"user")&&seq(pass,"user")) break;
        puts("Login incorrect\n\n");
    }
    putc('\n');
    shell();
}
