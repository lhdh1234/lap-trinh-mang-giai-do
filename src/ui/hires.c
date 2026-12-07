#include "conquest/hires.h"
#include "conquest/game_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char hires_report[160];
typedef uint8_t Rgb[3];
typedef struct { uint8_t *p; int w,h; } FB;
typedef struct { FB f; int P; int cx[LOCATIONS],cy[LOCATIONS],sw[LOCATIONS],sh[LOCATIONS]; } Scene;

static const Rgb GROUND={8,24,28},GROUND_LIGHT={12,33,36},GROUND_DARK={6,19,23},GROUND_TUFT={16,44,40};
static const Rgb GOLD_TXT={248,201,103},BADGE_BG={5,14,18};

static int clampi(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static uint32_t hash2(int x,int y){uint32_t h=(uint32_t)x*374761393u+(uint32_t)y*668265263u;h=(h^(h>>13))*1274126177u;return h^(h>>16);}
static void put_px(FB *f,int x,int y,const uint8_t *c){if(x>=0&&x<f->w&&y>=0&&y<f->h){uint8_t *q=f->p+((size_t)y*f->w+x)*3;q[0]=c[0];q[1]=c[1];q[2]=c[2];}}
static void fill(FB *f,int x,int y,int w,int h,const uint8_t *c){for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)put_px(f,i,j,c);}
static void darken(FB *f,int x,int y,int pct){if(x>=0&&x<f->w&&y>=0&&y<f->h){uint8_t *q=f->p+((size_t)y*f->w+x)*3;for(int k=0;k<3;k++)q[k]=(uint8_t)(q[k]*pct/100);}}

static void ground(FB *f,int T){
    for(int y=0;y<f->h;y++)for(int x=0;x<f->w;x++){
        uint32_t h=hash2(x/T,y/T);const uint8_t *c=GROUND;
        switch(h%23){case 0:case 1:c=GROUND_LIGHT;break;case 2:case 3:c=GROUND_DARK;break;case 4:c=((x/T+y/T)&1)?GROUND_TUFT:GROUND_LIGHT;break;default:break;}
        put_px(f,x,y,c);
    }
}
/* Paved rectangles of the current frame; scenery keeps clear of them. */
static int paved[48][4],paved_n;
/* Cobblestone paving: staggered slabs with mortar, three stone tones and a lit top edge. */
static void cobble(FB *f,int x0,int y0,int x1,int y1,int T){
    if(paved_n<48){paved[paved_n][0]=x0;paved[paved_n][1]=y0;paved[paved_n][2]=x1;paved[paved_n][3]=y1;paved_n++;}
    static const Rgb tone[3]={{104,98,86},{124,116,100},{88,82,72}},mortar={46,42,38},edge={150,140,118};
    for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
        int tx=(x-x0)/T,ty=(y-y0)/T,row=ty/3,stag=(row&1)*2;
        bool mort=(ty%3==0)||((tx+stag)%4==0);const uint8_t *c;
        if(mort)c=mortar;else if(ty%3==1)c=edge;else c=tone[hash2((tx+stag)/4,row)%3];
        if(x<x0+T||x>=x1-T)c=mortar;
        put_px(f,x,y,c);
    }
}
static void blit(FB *f,const SpriteImage *s,int cx,int cy,int P,int team,bool flip){
    int x0=cx-s->width*P/2,y0=cy-s->height*P/2;
    static const uint8_t red[3][3]={{113,53,55},{211,91,83},{241,139,112}};
    for(int sy=0;sy<s->height;sy++)for(int sx=0;sx<s->width;sx++){
        int ssx=flip?s->width-1-sx:sx;const uint8_t *px=s->rgba+((size_t)sy*s->width+ssx)*4;if(px[3]<96)continue;
        const uint8_t *c=px;
        if(team>=0&&team<4&&team!=0)for(int k=0;k<3;k++)if(px[0]==red[k][0]&&px[1]==red[k][1]&&px[2]==red[k][2]){
            c=graphics_palette_rgb((team==1?PIX_BLUE_DARK:team==2?PIX_PURPLE_DARK:PIX_NEUTRAL_DARK)+k);break;}
        fill(f,x0+sx*P,y0+sy*P,P,P,c);
    }
}
static void shadow(FB *f,int cx,int cy,int rx,int ry){
    for(int y=-ry;y<=ry;y++)for(int x=-rx;x<=rx;x++)if((long)x*x*ry*ry+(long)y*y*rx*rx<=(long)rx*rx*ry*ry)darken(f,cx+x,cy+y,52);
}

/* 5x7 glyphs for the badge labels (M, C, digits). Rows are bit masks, MSB = left pixel. */
static const uint8_t *glyph(char ch){
    static const uint8_t M[7]={0x11,0x1B,0x15,0x15,0x11,0x11,0x11},C[7]={0x0E,0x11,0x10,0x10,0x10,0x11,0x0E};
    static const uint8_t D[10][7]={{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},{0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},{0x1F,0x01,0x02,0x04,0x08,0x08,0x08},{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}};
    if(ch=='M')return M;
    if(ch=='C')return C;
    if(ch>='0'&&ch<='9')return D[ch-'0'];
    return NULL;
}
static void label(FB *f,int cx,int top,const char *text,const uint8_t *fg,bool focused,int S){
    int n=(int)strlen(text),tw=n*6*S-S,th=7*S,pad=2*S,bw=tw+2*pad,bh=th+2*pad,x0=cx-bw/2,y0=top;
    x0=clampi(x0,2,f->w-bw-2);y0=clampi(y0,2,f->h-bh-2);
    fill(f,x0,y0,bw,bh,BADGE_BG);
    const uint8_t *edge=focused?GOLD_TXT:fg;int e=S>1?S/2:1;
    fill(f,x0,y0,bw,e,edge);fill(f,x0,y0+bh-e,bw,e,edge);fill(f,x0,y0,e,bh,edge);fill(f,x0+bw-e,y0,e,bh,edge);
    for(int i=0;i<n;i++){const uint8_t *g=glyph(text[i]);if(!g)continue;
        for(int r=0;r<7;r++)for(int c=0;c<5;c++)if(g[r]&(0x10>>c))fill(f,x0+pad+i*6*S+c*S,y0+pad+r*S,S,S,fg);}
}
/* Phòng thủ: tường chắn trước cổng lâu đài; màu và độ dày theo loại (Fence < Wood Wall < Stone Wall < Legend Wall). */
static void defense_art(FB *f,int cx,int cy,int sw,int sh,int P,int item){
    static const Rgb col[4]={{150,112,62},{122,82,44},{150,152,160},{248,201,103}},top[4]={{190,150,90},{160,116,70},{200,202,210},{255,236,170}};
    if(item<0||item>3)return;
    int t=P*(2+item*2),x0=cx-sw/2,y0=cy+sh/2-t;
    fill(f,x0,y0,sw,t,col[item]);fill(f,x0,y0,sw,P,top[item]);
    if(item==0)for(int x=x0;x<x0+sw;x+=P*4)fill(f,x,y0-P*2,P,P*2,col[0]);                    /* hàng rào: cọc nhô lên */
    else if(item>=2)for(int x=x0;x<x0+sw;x+=P*6)fill(f,x,y0+P,P,t-P,top[item]);                /* khe ghép đá */
}
static void route(Scene *g,int a,int b,bool vertical_first,int rw){
    int x1=g->cx[a],y1=g->cy[a],x2=g->cx[b],y2=g->cy[b],T=g->P;
    #define HBAND(xa,xb,y) cobble(&g->f,(xa<xb?xa:xb)-rw/2,(y)-rw/2,(xa<xb?xb:xa)+rw/2,(y)+rw/2,T)
    #define VBAND(x,ya,yb) cobble(&g->f,(x)-rw/2,(ya<yb?ya:yb)-rw/2,(x)+rw/2,(ya<yb?yb:ya)+rw/2,T)
    if(vertical_first){VBAND(x1,y1,y2);HBAND(x1,x2,y2);}else{HBAND(x1,x2,y1);VBAND(x2,y1,y2);}
}
static bool hits_site(const Scene *g,int x,int y,int w,int h,int margin){
    for(int i=0;i<LOCATIONS;i++){
        if(abs(x-g->cx[i])<(w+g->sw[i])/2+margin&&abs(y-g->cy[i])<(h+g->sh[i])/2+margin)return true;
    }
    return false;
}
static void scatter(Scene *g,const SpriteSet *sets,int nsets,const int (*pts)[2],size_t n,int max_w,int max_h,bool flip_odd,int lx,int ly){
    for(size_t i=0;i<n;i++){const SpriteImage *s=sprite_pick(&sets[i%nsets],max_w/g->P,max_h/g->P);
        int x=g->f.w*(pts[i][0]-2)/60,y=g->f.h*(pts[i][1]-3)/27;(void)lx;(void)ly;
        int bw=s->width*g->P,bh=s->height*g->P,m=g->P*2;bool free_=x-bw/2>=m&&x+bw/2<=g->f.w-m&&y-bh/2>=m&&y+bh/2<=g->f.h-m;
        for(int r=0;r<paved_n&&free_;r++)if(x+bw/2>paved[r][0]-m&&x-bw/2<paved[r][2]+m&&y+bh/2>paved[r][1]-m&&y-bh/2<paved[r][3]+m)free_=false;
        if(free_&&!hits_site(g,x,y,bw,bh,g->P*4)){shadow(&g->f,x,y+s->height*g->P/2-g->P,s->width*g->P*35/100,g->P*2);blit(&g->f,s,x,y,g->P,3,flip_odd&&(i%2));}}
}

void hires_render(uint8_t *rgb,int W,int H,const UIState *st,const GraphicsAssets *a){
    Scene g;memset(&g,0,sizeof(g));g.f=(FB){rgb,W,H};
    /* One integer art-pixel scale for the whole scene keeps the pixel grid consistent. */
    int P=clampi((W+150)/330,1,4);g.P=P;FB *f=&g.f;
    ground(f,P);paved_n=0;
    for(int i=0;i<LOCATIONS;i++){g.cx[i]=W*(locations[i].x-2)/60;g.cy[i]=H*(locations[i].y-3)/27;}
    /* Choose the largest castle/mine pair that never overlaps; all castles share a size. */
    const SpriteImage *castle=&a->castle.lod[0],*mine=&a->mine.lod[0];
    int cmw=W*22/100/P,cmh=H*27/100/P,mmw=W*13/100/P,mmh=H*16/100/P;bool done=false;
    for(int m=a->mine.count-1;m>=0&&!done;m--){const SpriteImage *ms=&a->mine.lod[m];if(m&&(ms->width>mmw||ms->height>mmh))continue;
        for(int k=a->castle.count-1;k>=0&&!done;k--){const SpriteImage *cs=&a->castle.lod[k];if(k&&(cs->width>cmw||cs->height>cmh))continue;bool ok=true;
            for(int i=0;i<LOCATIONS&&ok;i++)if(locations[i].type==LOC_CASTLE)for(int j=0;j<LOCATIONS;j++)if(locations[j].type==LOC_MINE&&
                abs(g.cx[i]-g.cx[j])<(cs->width+ms->width)*P/2+P*3&&abs(g.cy[i]-g.cy[j])<(cs->height+ms->height)*P/2+P*3){ok=false;break;}
            if(ok||(k==0&&m==0)){castle=cs;mine=ms;done=true;}}}
    for(int i=0;i<LOCATIONS;i++){bool cs=locations[i].type==LOC_CASTLE;g.sw[i]=(cs?castle:mine)->width*P;g.sh[i]=(cs?castle:mine)->height*P;}
    const SpriteImage *kn=sprite_pick(&a->knight,W,H*11/100/P);int kw=kn->width*P,kh=kn->height*P;
    /* Roads: paving first so scenery and sites sit on top. */
    int rw=5*P;static const int mine_routes[][2]={{0,6},{1,6},{2,7},{3,8},{4,7},{5,8}},side_routes[][2]={{0,2},{1,3},{2,4},{3,5}};
    for(int r=0;r<6;r++)route(&g,mine_routes[r][0],mine_routes[r][1],false,rw);
    for(int r=0;r<4;r++)route(&g,side_routes[r][0],side_routes[r][1],true,rw);
    int mx=W*30/60,my=H*13/27;/* centre crossing (logical 32,16) */
    cobble(f,g.cx[6]-rw/2,g.cy[6],g.cx[6]+rw/2,my+rw/2,P);
    cobble(f,(g.cx[7]<mx?g.cx[7]:mx)-rw/2,my-rw/2,(g.cx[7]<mx?mx:g.cx[7])+rw/2,my+rw/2,P);cobble(f,g.cx[7]-rw/2,my,g.cx[7]+rw/2,g.cy[7],P);
    cobble(f,(g.cx[8]<mx?g.cx[8]:mx)-rw/2,my-rw/2,(g.cx[8]<mx?mx:g.cx[8])+rw/2,my+rw/2,P);cobble(f,g.cx[8]-rw/2,my,g.cx[8]+rw/2,g.cy[8],P);
    /* Scenery (skipped where it would touch a site). */
    static const int mountains[][2]={{5,5},{57,5},{4,26},{58,25},{23,28},{43,28}};
    scatter(&g,a->mountain,3,mountains,6,W*12/100,H*16/100,false,0,0);
    static const int trees[][2]={{17,8},{20,9},{23,8},{40,8},{43,9},{46,8},{4,17},{7,18},{10,19},{51,17},{54,18},{57,19},{15,27},{18,28},{48,27},{51,28},{3,8},{61,8},{27,22},{38,23},{3,22},{61,22},{29,29},{36,29},{3,29},{61,29},{13,16},{50,13}};
    scatter(&g,a->pine,3,trees,28,W*8/100,H*14/100,true,0,0);
    static const int grassspots[][2]={{17,11},{27,13},{44,13},{50,18},{17,22},{34,26},{41,8},{9,27},{52,11},{27,7},{33,21},{48,26}};
    scatter(&g,a->grass,3,grassspots,12,W*4/100,H*4/100,false,0,0);
    static const int rocks[][2]={{16,18},{35,27},{54,17},{8,8},{39,9}};
    scatter(&g,&a->rock,1,rocks,5,W*3/100,H*3/100,false,0,0);
    /* Sites. */
    for(int i=0;i<LOCATIONS;i++){bool cs=locations[i].type==LOC_CASTLE;const SpriteImage *s=cs?castle:mine;
        shadow(f,g.cx[i],g.cy[i]+g.sh[i]/2-P,g.sw[i]*52/100,P*3);
        blit(f,s,g.cx[i],g.cy[i],P,cs?site_team(st,i):3,false);
        if(cs&&st->real&&st->game)defense_art(f,g.cx[i],g.cy[i],g.sw[i],g.sh[i],P,st->game->castle[i-GM_MINES].item);}
    /* Player: stands on the node, or beside the site while interacting. */
    int px=W*(st->px-2)/60,py=H*(st->py-3)/27;
    for(int i=0;i<LOCATIONS;i++)if(abs(px-g.cx[i])<(g.sw[i]+kw)/2+P*2&&abs(py-g.cy[i])<(g.sh[i]+kh)/2+P*2){
        int right=g.cx[i]+g.sw[i]/2+kw/2+P*4,left=g.cx[i]-g.sw[i]/2-kw/2-P*4;px=(right+kw/2+P*4<W)?right:left;py=g.cy[i];break;}
    if(st->game)for(int k=0;k<st->game->nplayers;k++){if(st->game->p[k].me)continue;   /* other players, as the server placed them */
        int qx=W*(st->game->p[k].x-2)/60,qy=H*(st->game->p[k].y-3)/27;
        for(int i=0;i<LOCATIONS;i++)if(abs(qx-g.cx[i])<(g.sw[i]+kw)/2+P*2&&abs(qy-g.cy[i])<(g.sh[i]+kh)/2+P*2){
            int right=g.cx[i]+g.sw[i]/2+kw/2+P*4,left=g.cx[i]-g.sw[i]/2-kw/2-P*4;qx=(right+kw/2+P*4<W)?right:left;qy=g.cy[i]+((k%2)?1:-1)*(kh/2+P);break;}
        shadow(f,qx,qy+kh/2-P,kw*55/100,P*2);blit(f,kn,qx,qy,P,st->game->p[k].team,false);}
    shadow(f,px,py+kh/2-P,kw*55/100,P*2);blit(f,kn,px,py,P,st->game?st->game->my_team:0,false);
    {int l=px-kw/2-P*3,r=px+kw/2+P*3,t=py-kh/2-P*3,b=py+kh/2+P*3,L=P*5,T=P;const uint8_t *gold=graphics_palette_rgb(PIX_GOLD);
     fill(f,l,t,L,T,gold);fill(f,l,t,T,L,gold);fill(f,r-L,t,L,T,gold);fill(f,r-T,t,T,L,gold);
     fill(f,l,b-T,L,T,gold);fill(f,l,b-L,T,L,gold);fill(f,r-L,b-T,L,T,gold);fill(f,r-T,b-L,T,L,gold);}
    /* Labels. */
    int focused=current_location(st),S=P>1?P:1;
    for(int i=0;i<LOCATIONS;i++){
        int ot=site_team(st,i);const uint8_t *fg=locations[i].type==LOC_CASTLE?graphics_palette_rgb((ot==1?PIX_BLUE_LIGHT:ot==2?PIX_PURPLE_LIGHT:ot==3?PIX_NEUTRAL_LIGHT:PIX_RED_LIGHT)):GOLD_TXT;
        int top=g.cy[i]+g.sh[i]/2+P*2;if(top+9*S+4*S>H)top=g.cy[i]-g.sh[i]/2-11*S-P*2;
        label(f,g.cx[i],top,locations[i].name,fg,i==focused,S);
    }
    snprintf(hires_report,sizeof(hires_report),"fb=%dx%d scale=x%d castle=%dx%d mine=%dx%d knight=%dx%d",W,H,P,castle->width,castle->height,mine->width,mine->height,kn->width,kn->height);
}
