#include "conquest/sixel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <termios.h>
#include <unistd.h>
#include <sys/select.h>

GraphicsBackend g_backend={BACKEND_HALFBLOCK,10,20,false,"halfblock",""};

/* ---- capability probe ---- */
static size_t read_reply(char *buf,size_t cap,int timeout_ms){
    size_t n=0;
    for(;;){
        fd_set set;FD_ZERO(&set);FD_SET(STDIN_FILENO,&set);
        struct timeval tv={timeout_ms/1000,(timeout_ms%1000)*1000};
        if(select(STDIN_FILENO+1,&set,NULL,NULL,&tv)<=0||n+1>=cap)break;
        ssize_t r=read(STDIN_FILENO,buf+n,cap-1-n);if(r<=0)break;n+=(size_t)r;
        /* done once both answers (DA1 ends in 'c', XTWINOPS in 't') arrived */
        buf[n]=0;if(strchr(buf,'c')&&strstr(buf,"t")&&strstr(buf,"\x1b[6;"))break;
        timeout_ms=150;
    }
    buf[n]=0;return n;
}
/* Tra 0 neu backend dung nhu yeu cau; -1 neu nguoi dung EP sixel nhung khong dung duoc (ly do o g_backend.detail,
 * KHONG am tham lui ve Half Block). auto/halfblock luon tra 0. */
int backend_detect(void){
    const char *mode=getenv("CONQUEST_RENDERER");
    const char *dbg=getenv("CONQUEST_DEBUG");if(dbg&&*dbg&&*dbg!='0')g_backend.debug=true;
    if(mode&&(!strcasecmp(mode,"halfblock")||!strcasecmp(mode,"half-block")))return 0;
    bool forced=mode&&!strcasecmp(mode,"sixel");
    if(!isatty(STDIN_FILENO)||!isatty(STDOUT_FILENO)){if(forced){snprintf(g_backend.detail,sizeof(g_backend.detail),"stdin/stdout is not a terminal");return -1;}return 0;}
    struct termios old,raw;if(tcgetattr(STDIN_FILENO,&old)!=0){if(forced){snprintf(g_backend.detail,sizeof(g_backend.detail),"cannot read terminal attributes (tcgetattr)");return -1;}return 0;}
    raw=old;cfmakeraw(&raw);tcsetattr(STDIN_FILENO,TCSADRAIN,&raw);
    tcflush(STDIN_FILENO,TCIFLUSH);
    (void)!write(STDOUT_FILENO,"\x1b[c\x1b[16t",8);
    char reply[256];read_reply(reply,sizeof(reply),500);
    tcsetattr(STDIN_FILENO,TCSADRAIN,&old);
    bool sixel=false;const char *da=strstr(reply,"\x1b[?");
    if(da){/* attribute list: ?61;4;6;...c — look for a ";4;" or ";4c" token */
        for(const char *p=da+3;*p&&*p!='c';){char *end;long v=strtol(p,&end,10);if(end==p)break;if(v==4)sixel=true;p=*end==';'?end+1:end;}}
    int cw=0,ch=0;const char *cs=strstr(reply,"\x1b[6;");if(cs)sscanf(cs,"\x1b[6;%d;%dt",&ch,&cw);
    if(!sixel&&!forced)return 0;
    bool reported=cw>=4&&ch>=8;
    if(!reported){cw=10;ch=20;}   /* terminal did not report; Windows Terminal lays Sixel out on a 10x20 grid */
    g_backend.kind=BACKEND_SIXEL;g_backend.cell_w=cw;g_backend.cell_h=ch;strcpy(g_backend.name,"sixel");
    snprintf(g_backend.detail,sizeof(g_backend.detail),"%s%s",sixel?"DA1=sixel":"DA1=no-sixel(forced)",reported?" 16t=reported":" 16t=none(10x20)");
    return 0;
}

/* ---- Sixel encoder ---- */
typedef struct { char *d;size_t n,cap; } Buf;
static void bput(Buf *b,const void *s,size_t n){
    if(b->n+n>b->cap){size_t c=b->cap?b->cap:1<<16;while(c<b->n+n)c*=2;b->d=realloc(b->d,c);b->cap=c;}
    memcpy(b->d+b->n,s,n);b->n+=n;
}
static void bfmt(Buf *b,const char *fmt,...) __attribute__((format(printf,2,3)));
#include <stdarg.h>
static void bfmt(Buf *b,const char *fmt,...){char t[64];va_list ap;va_start(ap,fmt);int n=vsnprintf(t,sizeof(t),fmt,ap);va_end(ap);if(n>0)bput(b,t,(size_t)n);}

/* Palette by exact colour; if more than 255 distinct, drop low bits until it fits. */
static int build_palette(const uint8_t *rgb,int npx,uint8_t *idx,uint8_t pal[256][3]){
    for(int shift=0;shift<8;shift++){
        uint32_t keys[1024];int vals[1024];memset(vals,0xff,sizeof(vals));int count=0;bool ok=true;uint8_t mask=(uint8_t)(0xFF<<shift);
        for(int i=0;i<npx&&ok;i++){
            uint8_t r=rgb[i*3]&mask,g=rgb[i*3+1]&mask,b=rgb[i*3+2]&mask;uint32_t k=((uint32_t)r<<16)|((uint32_t)g<<8)|b;
            uint32_t h=(k*2654435761u)>>22;
            while(vals[h]>=0&&keys[h]!=k)h=(h+1)&1023;
            if(vals[h]<0){if(count>=255){ok=false;break;}keys[h]=k;vals[h]=count;pal[count][0]=r;pal[count][1]=g;pal[count][2]=b;count++;}
            idx[i]=(uint8_t)vals[h];
        }
        if(ok)return count;
    }
    return 0;
}

bool sixel_present(const uint8_t *rgb,int w,int h,int row,int col,int ex0,int ey0,int ex1,int ey1){
    int npx=w*h;uint8_t *idx=malloc((size_t)npx);uint8_t (*pal)[3]=malloc(256*3);uint8_t *mask=malloc((size_t)256*(size_t)w);
    if(!idx||!pal||!mask){free(idx);free(pal);free(mask);return false;}
    int ncol=build_palette(rgb,npx,idx,pal);
    for(int y=ey0;y<ey1&&y<h;y++)for(int x=ex0;x<ex1&&x<w;x++)if(y>=0&&x>=0)idx[(size_t)y*w+x]=255;   /* transparent: popup owns these cells */
    Buf b={0};char head[64];
    int n=snprintf(head,sizeof(head),"\x1b" "7\x1b[%d;%dH",row+1,col+1);bput(&b,head,(size_t)n);
    bfmt(&b,"\x1bP0;1;0q\"1;1;%d;%d",w,h);
    for(int i=0;i<ncol;i++)bfmt(&b,"#%d;2;%d;%d;%d",i,pal[i][0]*100/255,pal[i][1]*100/255,pal[i][2]*100/255);
    for(int y0=0;y0<h;y0+=6){
        int rows=h-y0<6?h-y0:6;bool present[256]={false};int list[256],nl=0;
        for(int dy=0;dy<rows;dy++)for(int x=0;x<w;x++){
            int c=idx[(size_t)(y0+dy)*w+x];if(c==255)continue;
            if(!present[c]){present[c]=true;list[nl++]=c;memset(mask+(size_t)c*w,0,(size_t)w);}
            mask[(size_t)c*w+x]|=(uint8_t)(1<<dy);
        }
        for(int li=0;li<nl;li++){
            int c=list[li];const uint8_t *m=mask+(size_t)c*w;int last=w-1;while(last>=0&&!m[last])last--;
            bfmt(&b,"#%d",c);
            for(int x=0;x<=last;){int run=1;while(x+run<=last&&m[x+run]==m[x])run++;char ch=(char)(m[x]+63);
                if(run>3)bfmt(&b,"!%d%c",run,ch);else for(int k=0;k<run;k++)bput(&b,&ch,1);x+=run;}
            bput(&b,li+1<nl?"$":"",li+1<nl?1:0);
        }
        bput(&b,"-",1);
    }
    bput(&b,"\x1b\\" "\x1b" "8",4);   /* ST, then DECRC: restore the cursor saved before the image */
    size_t off=0;while(off<b.n){ssize_t r=write(STDOUT_FILENO,b.d+off,b.n-off);if(r<=0)break;off+=(size_t)r;}
    free(b.d);free(idx);free(pal);free(mask);return off==b.n;
}
