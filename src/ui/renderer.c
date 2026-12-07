#include "conquest/ui.h"
#include "conquest/graphics.h"
#include "conquest/sixel.h"
#include "conquest/hires.h"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static int frame_ms; /* last Sixel frame: compose + encode + write, shown with --debug */
typedef struct { int y,x,h,w; } CellRect;
static CellRect board_rect,popup_rect; /* cells; board_rect is the Sixel target, popup_rect is excluded from it */
enum { C_CYAN=1,C_GOLD,C_WHITE,C_MUTED,C_RED,C_BLUE,C_PURPLE,C_GREEN,C_CASTLE_RED,C_CASTLE_BLUE,C_CASTLE_PURPLE,C_CASTLE_NEUTRAL };
static void init_colors(void){start_color();use_default_colors();if(COLORS>=256&&COLOR_PAIRS>255){init_pair(C_CYAN,80,-1);init_pair(C_GOLD,221,-1);init_pair(C_WHITE,253,-1);init_pair(C_MUTED,250,-1);init_pair(C_RED,210,-1);init_pair(C_BLUE,117,-1);init_pair(C_PURPLE,183,-1);init_pair(C_GREEN,78,-1);init_pair(C_CASTLE_RED,210,-1);init_pair(C_CASTLE_BLUE,117,-1);init_pair(C_CASTLE_PURPLE,183,-1);init_pair(C_CASTLE_NEUTRAL,250,-1);}else{init_pair(C_CYAN,COLOR_CYAN,-1);init_pair(C_GOLD,COLOR_YELLOW,-1);init_pair(C_WHITE,COLOR_WHITE,-1);init_pair(C_MUTED,COLOR_WHITE,-1);init_pair(C_RED,COLOR_RED,-1);init_pair(C_BLUE,COLOR_BLUE,-1);init_pair(C_PURPLE,COLOR_MAGENTA,-1);init_pair(C_GREEN,COLOR_GREEN,-1);init_pair(C_CASTLE_RED,COLOR_RED,-1);init_pair(C_CASTLE_BLUE,COLOR_CYAN,-1);init_pair(C_CASTLE_PURPLE,COLOR_MAGENTA,-1);init_pair(C_CASTLE_NEUTRAL,COLOR_WHITE,-1);}}
static void centered(int y,int x,int w,const char*t,int c){int n=(int)strlen(t);draw_text(y,x+(w-n)/2,t,c);}
static int clamp_int(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static int raw_x(int value,int width){return (value-2)*(width-2)/60;}
static int raw_y(int value,int height){return (value-3)*(height-2)/27;}
static int owner_color(const char *owner){if(!owner||!*owner||strstr(owner,"None"))return C_CASTLE_NEUTRAL;if(strstr(owner,"Blue"))return C_CASTLE_BLUE;if(strstr(owner,"Purple"))return C_CASTLE_PURPLE;if(strstr(owner,"Red"))return C_CASTLE_RED;return C_CASTLE_NEUTRAL;}
int owner_team(const char *owner){if(!owner||!*owner||strstr(owner,"None"))return 3;if(strstr(owner,"Blue"))return 1;if(strstr(owner,"Purple"))return 2;return 0;}
static void road(PixelCanvas *c,int x1,int y1,int x2,int y2){if(y1==y2){int step=x2>=x1?1:-1,n=0;for(int x=x1;step>0?x<=x2:x>=x2;x+=step)if((n++%4)<2){pixel_canvas_rect(c,x,y1-1,1,3,PIX_DIRT_DARK);pixel_canvas_pixel(c,x,y1,PIX_DIRT_LIGHT);}}else if(x1==x2){int step=y2>=y1?1:-1,n=0;for(int y=y1;step>0?y<=y2:y>=y2;y+=step)if((n++%5)<3){pixel_canvas_rect(c,x1,y,1,3,PIX_DIRT_DARK);pixel_canvas_pixel(c,x1,y+1,PIX_DIRT_LIGHT);}}}
static void connect_nodes(PixelCanvas *c,int x1,int y1,int x2,int y2,bool vertical_first){if(vertical_first){road(c,x1,y1,x1,y2);road(c,x1,y2,x2,y2);}else{road(c,x1,y1,x2,y1);road(c,x2,y1,x2,y2);}}
typedef struct { PixelCanvas *c; int iw, ih; int cx[LOCATIONS], cy[LOCATIONS], sw[LOCATIONS], sh[LOCATIONS]; } Scene;
static int sx(const Scene *g,int logical){return raw_x(logical,g->iw);}
static int sy(const Scene *g,int logical){return raw_y(logical,g->ih)*2;}
/* Sprites are drawn at native size, centred on (x,y); they are picked from LODs, never scaled. */
static void put(const Scene *g,const SpriteImage *s,int x,int y,int team,bool flip){
    pixel_canvas_blit(g->c,s,x-s->width/2,y-s->height/2,s->width,s->height,team,flip);
}
static bool hits_site(const Scene *g,int x,int y,int w,int h,int margin){
    for(int i=0;i<LOCATIONS;i++)if(abs(x-g->cx[i])<(w+g->sw[i])/2+margin&&abs(y-g->cy[i])<(h+g->sh[i])/2+margin)return true;
    return false;
}
/* Scenery is skipped where it would touch a site; the margin keeps roads and labels readable. */
static void scatter(const Scene *g,const SpriteSet *sets,int nsets,const int (*pts)[2],size_t n,int max_w,int max_h,bool flip_odd){
    for(size_t i=0;i<n;i++){const SpriteImage *s=sprite_pick(&sets[i%nsets],max_w,max_h);int x=sx(g,pts[i][0]),y=sy(g,pts[i][1]);
        if(!hits_site(g,x,y,s->width,s->height,2))put(g,s,x,y,3,flip_odd&&(i%2));}
}
/* Largest castle (and, if needed, smaller mine) LODs such that no castle overlaps a mine; all castles share one size. */
static void fit_sites(const Scene *g,const GraphicsAssets *a,int cw,int ch,int mw,int mh,const SpriteImage **castle,const SpriteImage **mine){
    *castle=&a->castle.lod[0];*mine=&a->mine.lod[0];
    for(int m=a->mine.count-1;m>=0;m--){const SpriteImage *ms=&a->mine.lod[m];if(m&&(ms->width>mw||ms->height>mh))continue;
        for(int k=a->castle.count-1;k>=0;k--){const SpriteImage *s=&a->castle.lod[k];if(k&&(s->width>cw||s->height>ch))continue;bool ok=true;
            for(int i=0;i<LOCATIONS&&ok;i++)if(locations[i].type==LOC_CASTLE)for(int j=0;j<LOCATIONS;j++)if(locations[j].type==LOC_MINE&&
                abs(g->cx[i]-g->cx[j])<(s->width+ms->width)/2+1&&abs(g->cy[i]-g->cy[j])<(s->height+ms->height)/2+1){ok=false;break;}
            if(ok||(k==0&&m==0)){*castle=s;*mine=ms;return;}}}
}
static void board(int y,int x,int h,int w,const UIState*s,const GraphicsAssets*a){
    draw_box(y,x,h,w,C_CYAN," BATTLEFIELD ");if(h<8||w<30)return;
    int ox=x+2,oy=y+2,iw=w-4,ih=h-4;
    if(g_backend.kind==BACKEND_SIXEL){board_rect=(CellRect){oy,ox,ih,iw};return;} /* pixels are drawn after refresh() */
    PixelCanvas c={0};if(!pixel_canvas_create(&c,iw,ih*2))return;pixel_canvas_clear(&c,PIX_BG);
    Scene g={&c,iw,ih,{0},{0},{0},{0}};int ph=ih*2;
    for(int i=0;i<LOCATIONS;i++){g.cx[i]=sx(&g,locations[i].x);g.cy[i]=sy(&g,locations[i].y)+1;}
    /* Target sizes come from the board; each sprite is then picked from its native LODs. */
    const SpriteImage *mine,*castle;
    fit_sites(&g,a,clamp_int(iw*34/100,8,38),clamp_int(ph*45/100,8,34),clamp_int(iw*13/100,5,20),clamp_int(ph*22/100,5,16),&castle,&mine);
    for(int i=0;i<LOCATIONS;i++){bool cs=locations[i].type==LOC_CASTLE;g.sw[i]=(cs?castle:mine)->width;g.sh[i]=(cs?castle:mine)->height;}
    const SpriteImage *kn=sprite_pick(&a->knight,iw,clamp_int(ph/5,8,18));int kw=kn->width,kh=kn->height;
    int *cx=g.cx,*cy=g.cy;
    static const int mine_routes[][2]={{0,6},{1,6},{2,7},{3,8},{4,7},{5,8}};
    for(size_t r=0;r<6;r++)connect_nodes(&c,cx[mine_routes[r][0]],cy[mine_routes[r][0]],cx[mine_routes[r][1]],cy[mine_routes[r][1]],false);
    static const int side_routes[][2]={{0,2},{1,3},{2,4},{3,5}};
    for(size_t r=0;r<4;r++)connect_nodes(&c,cx[side_routes[r][0]],cy[side_routes[r][0]],cx[side_routes[r][1]],cy[side_routes[r][1]],true);
    int center_x=sx(&g,32),center_y=sy(&g,16)+1;road(&c,cx[6],cy[6],center_x,center_y);connect_nodes(&c,center_x,center_y,cx[7],cy[7],false);connect_nodes(&c,center_x,center_y,cx[8],cy[8],false);
    static const int mountains[][2]={{5,5},{57,5},{4,26},{58,25},{23,28},{43,28}};
    int scenery=iw>=90?2:iw>=55?1:0; /* denser scenery only when the board has room */
    if(scenery>1)scatter(&g,a->mountain,3,mountains,6,clamp_int(iw/7,6,24),ph/4,false);
    static const int trees[][2]={{17,8},{20,9},{23,8},{40,8},{43,9},{46,8},{4,17},{7,18},{10,19},{51,17},{54,18},{57,19},{15,27},{18,28},{48,27},{51,28},{3,8},{61,8},{27,22},{38,23},{3,22},{61,22},{29,29},{36,29},{3,29},{61,29},{13,16},{50,13}};
    if(scenery>0)scatter(&g,a->pine,3,trees,30,clamp_int(iw/12,4,9),ph/4,true);
    static const int grassspots[][2]={{17,11},{27,13},{44,13},{50,18},{17,22},{34,26},{41,8},{9,27},{52,11},{27,7},{33,21},{48,26}};
    if(scenery>1)scatter(&g,a->grass,3,grassspots,12,clamp_int(iw/14,4,8),ph/8,false);
    static const int rocks[][2]={{16,18},{35,27},{54,17},{8,8},{39,9}};
    if(scenery>1)scatter(&g,&a->rock,1,rocks,5,clamp_int(iw/14,4,8),ph/8,false);
    int site_w[LOCATIONS],site_h[LOCATIONS];for(int i=0;i<LOCATIONS;i++){site_w[i]=g.sw[i];site_h[i]=g.sh[i];}
    int label_y[LOCATIONS];
    for(int i=0;i<LOCATIONS;i++){
        bool cs=locations[i].type==LOC_CASTLE;put(&g,cs?castle:mine,cx[i],cy[i],cs?owner_team(locations[i].owner):3,false);
        label_y[i]=oy+(cy[i]+site_h[i]/2)/2+1;if(label_y[i]>=oy+ih)label_y[i]=oy+(cy[i]-site_h[i]/2)/2-1;if(label_y[i]<oy)label_y[i]=oy;
    }
    int px=sx(&g,s->px),py=sy(&g,s->py)+1;
    for(int i=0;i<LOCATIONS;i++)if(abs(px-cx[i])<(site_w[i]+kw)/2+1&&abs(py-cy[i])<(site_h[i]+kh)/2+1){
        int right=cx[i]+(site_w[i]+1)/2+(kw+1)/2+2,left=cx[i]-(site_w[i]+1)/2-(kw+1)/2-2;px=(right+kw/2+2<iw)?right:left;py=cy[i];break;}
    {int l=px-kw/2-2,r=px+kw/2+2,t=py-kh/2-2,b=py+kh/2+2;
     pixel_canvas_rect(&c,l,t,2,1,PIX_GOLD);pixel_canvas_rect(&c,l,t,1,2,PIX_GOLD);pixel_canvas_rect(&c,r-1,t,2,1,PIX_GOLD);pixel_canvas_rect(&c,r,t,1,2,PIX_GOLD);
     pixel_canvas_rect(&c,l,b,2,1,PIX_GOLD);pixel_canvas_rect(&c,l,b-1,1,2,PIX_GOLD);pixel_canvas_rect(&c,r-1,b,2,1,PIX_GOLD);pixel_canvas_rect(&c,r,b-1,1,2,PIX_GOLD);}
    put(&g,kn,px,py,0,false);
    graphics_draw_canvas(&c,ox,oy);int focused=current_location(s);
    for(int i=0;i<LOCATIONS;i++)draw_site_label(label_y[i],cx[i]+ox,ox,iw,locations[i].name,i==focused?C_GOLD:(locations[i].type==LOC_CASTLE?owner_color(locations[i].owner):C_GOLD),i==focused);
    pixel_canvas_destroy(&c);
}
static void leaderboard(int y,int x,int h,int w){draw_box(y,x,h,w,C_CYAN," LEADERBOARD ");if(h<6)return;if(w<42){draw_text(y+1,x+2,"# TEAM  G   I   S   W",C_GOLD);for(int i=0;i<3&&y+2+i<y+h-1;i++){char b[64];snprintf(b,sizeof(b),"%d %-5s %3d %3d %3d %3d",i+1,teams[i].name+5,teams[i].gold,teams[i].iron,teams[i].stone,teams[i].wood);attron(COLOR_PAIR(i==0?C_RED:i==1?C_BLUE:C_PURPLE));mvaddnstr(y+2+i,x+2,b,w-4);attroff(COLOR_PAIR(i==0?C_RED:i==1?C_BLUE:C_PURPLE));}return;}draw_text(y+1,x+2,"#  TEAM          GOLD IRON STONE WOOD",C_GOLD);for(int i=0;i<3&&y+2+i<y+h-1;i++){char b[96];snprintf(b,sizeof(b),"%d  %-12s %4d %4d %5d %4d",i+1,teams[i].name,teams[i].gold,teams[i].iron,teams[i].stone,teams[i].wood);attron(COLOR_PAIR(i==0?C_RED:i==1?C_BLUE:C_PURPLE));mvaddnstr(y+2+i,x+2,b,w-4);attroff(COLOR_PAIR(i==0?C_RED:i==1?C_BLUE:C_PURPLE));}}
static void side_panel(int y,int x,int h,int w,int li){leaderboard(y,x,7,w);if(li<0||h<13)return;const Location*l=&locations[li];int top=y+8;draw_box(top,x,h-8,w,C_GOLD,l->type==LOC_CASTLE?" CASTLE ":" MINE ");if(l->type==LOC_CASTLE){mvprintw(top+2,x+2,"%s  Owner: %s",l->name,l->owner);mvprintw(top+3,x+2,"Defense: %d DEF",l->defense);mvprintw(top+4,x+2,"Item: %s",l->item);mvprintw(top+5,x+2,"[F] Defense shop");}else{mvprintw(top+2,x+2,"%s  Resource site",l->name);mvprintw(top+4,x+2,"[Q] Open quiz");}}
/* Opaque popup body. Under Sixel the terminal drops image pixels only for cells that are actually written, and
 * ncurses skips blank->blank cells; U+00A0 differs from ' ' in its model, so every popup cell is rewritten. */
static void fill_rect(int y,int x,int h,int w){
    char row[320];int n=0;bool nb=g_backend.kind==BACKEND_SIXEL&&MB_CUR_MAX>1;
    for(int i=0;i<w&&n+2<(int)sizeof(row);i++){if(nb){row[n++]=(char)0xC2;row[n++]=(char)0xA0;}else row[n++]=' ';}
    row[n]=0;for(int r=0;r<h;r++)mvaddstr(y+r,x,row);
}
static void popup(const UIState*s,int rows,int cols){const char*title=s->chat_open?" TEAM CHAT ":s->bag_open?" TEAM INVENTORY ":s->shop_open?" CASTLE SHOP ":" MINING QUIZ ";int w=cols>56?52:cols-6,h=s->chat_open?7:10,y=(rows-h)/2,x=(cols-w)/2;popup_rect=(CellRect){y,x,h,w};fill_rect(y,x,h,w);draw_box(y,x,h,w,C_GOLD,title);if(s->chat_open){draw_text(y+2,x+2,"Mock chat. Type and press Enter to send.",C_WHITE);mvprintw(y+4,x+2,"> %s",s->chat);}else if(s->bag_open){draw_text(y+2,x+2,"TEAM RED   Gold 45 | Iron 95 | Stone 280 | Wood 620",C_RED);draw_text(y+4,x+2,"Items: Catapult x1",C_WHITE);draw_text(y+6,x+2,"Press B or Esc to close",C_MUTED);}else if(s->shop_open){draw_text(y+2,x+2,"Fence 200 DEF   Wood wall 1000 DEF",C_WHITE);draw_text(y+4,x+2,"Stone wall 3000 DEF   Legend wall 8000 DEF",C_WHITE);draw_text(y+6,x+2,"Mock shop. Esc closes.",C_MUTED);}else{draw_text(y+2,x+2,"Which resource is produced by this site?",C_WHITE);draw_text(y+4,x+2,"1) Wood     2) Stone     3) Iron",C_GOLD);draw_text(y+6,x+2,"Mock quiz. Esc closes.",C_MUTED);}}
static void present_sixel(const UIState *s,const GraphicsAssets *assets,int rows,int cols);
void render_ui(const UIState*s,const GraphicsAssets *assets){int rows,cols;getmaxyx(stdscr,rows,cols);erase();board_rect=popup_rect=(CellRect){0,0,0,0};init_colors();if(rows<24||cols<80){centered(rows/2,0,cols,"Terminal too small. Resize to at least 80x24.",C_GOLD);refresh();return;}
 draw_box(0,0,3,cols,C_CYAN,NULL);if(cols<104){draw_text(1,2,"CONQUEST",C_GOLD);mvprintw(1,14,"#003");mvprintw(1,25,"03:17:26");mvprintw(1,42,"Team Red");}else{draw_text(1,2,"CONQUEST: ĐẤU TRƯỜNG LÂU ĐÀI",C_GOLD);mvprintw(1,cols/3,"Match #003");mvprintw(1,cols/2,"Time 03:17:26");mvprintw(1,cols*3/4,"Team: Team Red");}
 int bottom=rows-5,available=bottom-4,side=cols/3;if(side<(cols<100?30:36))side=cols<100?30:36;if(cols-side<44)side=cols-44;board(4,1,available,cols-side-2,s,assets);side_panel(4,cols-side,available,side-1,current_location(s));
 draw_box(bottom,1,3,cols-2,C_CYAN," MATCH LOG ");mvaddnstr(bottom+1,14,s->notice,cols-18);
 mvhline(rows-1,0,ACS_HLINE,cols);if(cols<105)mvprintw(rows-2,2,"[WASD] Move [Q] Use [F] Shop [B] Bag [Enter] Chat [Esc] Quit");else mvprintw(rows-2,2,"[WASD/Arrows] Move   [Q] Interact   [F] Shop   [B] Inventory   [Enter] Chat   [Esc] Close/Quit");
 if(s->bag_open||s->chat_open||s->quiz_open||s->shop_open)popup(s,rows,cols);
 if(g_backend.debug){char dbg[512];snprintf(dbg,sizeof(dbg)," backend=%s cell=%dx%d %s frame=%dms %s ",g_backend.name,g_backend.cell_w,g_backend.cell_h,g_backend.detail,frame_ms,g_backend.kind==BACKEND_SIXEL?hires_report:"canvas=half-block 1 art px per cell column / half row");mvaddnstr(rows-1,2,dbg,cols-4);}
 refresh();present_sixel(s,assets,rows,cols);}

/* Sixel path: ncurses owns the text cells; the Battlefield is painted as one RGB image over its blank cells.
 * The image is re-sent only when something it shows changes (or ncurses repainted around it). */
static void present_sixel(const UIState *s,const GraphicsAssets *assets,int rows,int cols){
    static unsigned long last_key;static uint8_t *fb;static size_t fb_cap;
    if(g_backend.kind!=BACKEND_SIXEL||board_rect.w<=0||board_rect.h<=0)return;
    unsigned long key=1469598103u;int vals[]={rows,cols,s->px,s->py,s->bag_open,s->chat_open,s->quiz_open,s->shop_open,board_rect.y,board_rect.x,board_rect.w,board_rect.h};
    for(size_t i=0;i<sizeof(vals)/sizeof(vals[0]);i++)key=(key^(unsigned long)vals[i])*1099511628211ul;
    if(key==last_key)return;
    int W=board_rect.w*g_backend.cell_w,H=board_rect.h*g_backend.cell_h;
    H-=H%6; /* whole sixel bands only: the image never spills into the border row below */
    size_t need=(size_t)W*H*3;if(need>fb_cap){uint8_t *n=realloc(fb,need);if(!n)return;fb=n;fb_cap=need;}
    struct timespec t0,t1;clock_gettime(CLOCK_MONOTONIC,&t0);
    hires_render(fb,W,H,s,assets);
    int ex0=0,ey0=0,ex1=0,ey1=0;
    if(popup_rect.w>0){ex0=(popup_rect.x-board_rect.x)*g_backend.cell_w;ex1=(popup_rect.x+popup_rect.w-board_rect.x)*g_backend.cell_w;
        ey0=(popup_rect.y-board_rect.y)*g_backend.cell_h;ey1=(popup_rect.y+popup_rect.h-board_rect.y)*g_backend.cell_h;}
    if(sixel_present(fb,W,H,board_rect.y,board_rect.x,ex0,ey0,ex1,ey1))last_key=key;
    clock_gettime(CLOCK_MONOTONIC,&t1);
    frame_ms=(int)((t1.tv_sec-t0.tv_sec)*1000+(t1.tv_nsec-t0.tv_nsec)/1000000);
}
