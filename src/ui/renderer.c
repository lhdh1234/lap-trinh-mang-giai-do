#include "conquest/ui.h"
#include "conquest/graphics.h"
#include "conquest/sixel.h"
#include "conquest/hires.h"
#include "conquest/game_config.h"
#include "conquest/game_map.h"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static int frame_ms; /* last Sixel frame: compose + encode + write, shown with --debug */
typedef struct { int y,x,h,w; } CellRect;
static CellRect board_rect,popup_rect; /* cells; board_rect is the Sixel target, popup_rect is excluded from it */
static void init_colors(void){start_color();use_default_colors();if(COLORS>=256&&COLOR_PAIRS>255){init_pair(C_CYAN,80,-1);init_pair(C_GOLD,221,-1);init_pair(C_WHITE,253,-1);init_pair(C_MUTED,250,-1);init_pair(C_RED,210,-1);init_pair(C_BLUE,117,-1);init_pair(C_PURPLE,183,-1);init_pair(C_GREEN,78,-1);init_pair(C_CASTLE_RED,210,-1);init_pair(C_CASTLE_BLUE,117,-1);init_pair(C_CASTLE_PURPLE,183,-1);init_pair(C_CASTLE_NEUTRAL,250,-1);}else{init_pair(C_CYAN,COLOR_CYAN,-1);init_pair(C_GOLD,COLOR_YELLOW,-1);init_pair(C_WHITE,COLOR_WHITE,-1);init_pair(C_MUTED,COLOR_WHITE,-1);init_pair(C_RED,COLOR_RED,-1);init_pair(C_BLUE,COLOR_BLUE,-1);init_pair(C_PURPLE,COLOR_MAGENTA,-1);init_pair(C_GREEN,COLOR_GREEN,-1);init_pair(C_CASTLE_RED,COLOR_RED,-1);init_pair(C_CASTLE_BLUE,COLOR_CYAN,-1);init_pair(C_CASTLE_PURPLE,COLOR_MAGENTA,-1);init_pair(C_CASTLE_NEUTRAL,COLOR_WHITE,-1);}}
void ui_init_colors(void){init_colors();}
static unsigned long last_sixel_key; /* hash of what the Sixel image currently shows; 0 forces a re-send */
void ui_reset_graphics(void){last_sixel_key=0;}
static void centered(int y,int x,int w,const char*t,int c){int n=(int)strlen(t);draw_text(y,x+(w-n)/2,t,c);}
static int clamp_int(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static int raw_x(int value,int width){return (value-2)*(width-2)/60;}
static int raw_y(int value,int height){return (value-3)*(height-2)/27;}
static int owner_color(const char *owner){if(!owner||!*owner||strstr(owner,"None"))return C_CASTLE_NEUTRAL;if(strstr(owner,"Blue"))return C_CASTLE_BLUE;if(strstr(owner,"Purple"))return C_CASTLE_PURPLE;if(strstr(owner,"Red"))return C_CASTLE_RED;return C_CASTLE_NEUTRAL;}
int owner_team(const char *owner){if(!owner||!*owner||strstr(owner,"None"))return 3;if(strstr(owner,"Blue"))return 1;if(strstr(owner,"Purple"))return 2;return 0;}
int site_team(const UIState *s,int i){if(locations[i].type!=LOC_CASTLE)return 3;if(s->real){if(!s->game)return 3;int o=s->game->castle[i-GM_MINES].owner;return o<0||o>2?3:o;}return owner_team(locations[i].owner);}
/* Phòng thủ vẽ như bức tường chắn trước cổng lâu đài: màu và độ dày theo loại (Fence < Wood < Stone < Legend). */
static void draw_defense_art(PixelCanvas *c,int cx,int cy,int w,int h,int item){
    static const int col[4]={PIX_DIRT_DARK,PIX_DIRT,PIX_STONE,PIX_GOLD};static const int th[4]={1,2,3,4};
    if(item<0||item>3)return;
    int t=th[item];pixel_canvas_rect(c,cx-w/2,cy+h/2-t,w,t,col[item]);pixel_canvas_rect(c,cx-w/2,cy+h/2-t,w,1,PIX_OUTLINE);}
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
        bool cs=locations[i].type==LOC_CASTLE;put(&g,cs?castle:mine,cx[i],cy[i],cs?site_team(s,i):3,false);
        if(cs&&s->real&&s->game)draw_defense_art(&c,cx[i],cy[i],site_w[i],site_h[i],s->game->castle[i-GM_MINES].item);
        label_y[i]=oy+(cy[i]+site_h[i]/2)/2+1;if(label_y[i]>=oy+ih)label_y[i]=oy+(cy[i]-site_h[i]/2)/2-1;if(label_y[i]<oy)label_y[i]=oy;
    }
    int px=sx(&g,s->px),py=sy(&g,s->py)+1;
    for(int i=0;i<LOCATIONS;i++)if(abs(px-cx[i])<(site_w[i]+kw)/2+1&&abs(py-cy[i])<(site_h[i]+kh)/2+1){
        int right=cx[i]+(site_w[i]+1)/2+(kw+1)/2+2,left=cx[i]-(site_w[i]+1)/2-(kw+1)/2-2;px=(right+kw/2+2<iw)?right:left;py=cy[i];break;}
    {int l=px-kw/2-2,r=px+kw/2+2,t=py-kh/2-2,b=py+kh/2+2;
     pixel_canvas_rect(&c,l,t,2,1,PIX_GOLD);pixel_canvas_rect(&c,l,t,1,2,PIX_GOLD);pixel_canvas_rect(&c,r-1,t,2,1,PIX_GOLD);pixel_canvas_rect(&c,r,t,1,2,PIX_GOLD);
     pixel_canvas_rect(&c,l,b,2,1,PIX_GOLD);pixel_canvas_rect(&c,l,b-1,1,2,PIX_GOLD);pixel_canvas_rect(&c,r-1,b,2,1,PIX_GOLD);pixel_canvas_rect(&c,r,b-1,1,2,PIX_GOLD);}
    if(s->game)for(int k=0;k<s->game->nplayers;k++){if(s->game->p[k].me)continue;   /* other players, as the server placed them */
        int qx=sx(&g,s->game->p[k].x),qy=sy(&g,s->game->p[k].y)+1;
        for(int i=0;i<LOCATIONS;i++)if(abs(qx-cx[i])<(site_w[i]+kw)/2+1&&abs(qy-cy[i])<(site_h[i]+kh)/2+1){
            int right=cx[i]+(site_w[i]+1)/2+(kw+1)/2+2,left=cx[i]-(site_w[i]+1)/2-(kw+1)/2-2;qx=(right+kw/2+2<iw)?right:left;qy=cy[i]+((k%2)?1:-1)*(kh/2+1);break;}
        put(&g,kn,qx,qy,s->game->p[k].team,false);}
    put(&g,kn,px,py,s->game?s->game->my_team:0,false);
    graphics_draw_canvas(&c,ox,oy);int focused=current_location(s);
    for(int i=0;i<LOCATIONS;i++){char lb[64];const char*txt=locations[i].name;int col=locations[i].type==LOC_CASTLE?(s->real?C_CASTLE_NEUTRAL:owner_color(locations[i].owner)):C_GOLD;
        if(s->real&&s->game&&locations[i].type==LOC_CASTLE){const UICastle*cc=&s->game->castle[i-GM_MINES];int st=site_team(s,i);col=st==0?C_CASTLE_RED:st==1?C_CASTLE_BLUE:st==2?C_CASTLE_PURPLE:C_CASTLE_NEUTRAL;
            if(cc->owner<0)snprintf(lb,sizeof(lb),"%s trung lập",locations[i].name);else if(cc->def>0)snprintf(lb,sizeof(lb),"%s Đội %d DEF %u",locations[i].name,cc->owner+1,cc->def);else snprintf(lb,sizeof(lb),"%s Đội %d DEF 0",locations[i].name,cc->owner+1);txt=lb;}
        draw_site_label(label_y[i],cx[i]+ox,ox,iw,txt,i==focused?C_GOLD:col,i==focused);}
    pixel_canvas_destroy(&c);
}
/* Bảng xếp hạng: Rank | Team | Castles | Gold | Iron | Stone | Wood. Độ rộng cột tính theo số chữ số lớn nhất và độ rộng panel;
 * tiêu đề và giá trị cùng dùng một bảng độ rộng nên luôn thẳng hàng. Số lâu đài là cột riêng (không ghép vào tên đội). */
static void leaderboard(int y,int x,int h,int w,const UIState*s){draw_box(y,x,h,w,C_CYAN," LEADERBOARD ");if(h<6)return;
    Team rows[3];int tid[3];long val[3][5];                       /* castles, gold, iron, stone, wood */
    for(int i=0;i<3;i++){tid[i]=s->game?s->game->rank[i]:i;rows[i]=teams[tid[i]];
        int nc=0;if(s->game){for(int k=0;k<3;k++)if(s->game->castle[k].owner==tid[i])nc++;}else{for(int k=0;k<LOCATIONS;k++)if(locations[k].type==LOC_CASTLE&&owner_team(locations[k].owner)==tid[i])nc++;}
        val[i][0]=nc;val[i][1]=rows[i].gold;val[i][2]=rows[i].iron;val[i][3]=rows[i].stone;val[i][4]=rows[i].wood;
        if(s->game){val[i][1]=(long)s->game->res[tid[i]][3];val[i][2]=(long)s->game->res[tid[i]][2];val[i][3]=(long)s->game->res[tid[i]][1];val[i][4]=(long)s->game->res[tid[i]][0];}}
    static const char*full[5]={"Castles","Gold","Iron","Stone","Wood"},*abbr[5]={"C","G","I","S","W"};
    int iw=w-4,cw[5],tw=6,rw=4,mode;                              /* Team: Red/Blue/Purple (tối đa 6 ký tự); mode 2 = panel rất hẹp (80x24) */
    for(mode=0;mode<3;mode++){
        rw=mode==2?1:4;tw=mode==2?3:6;
        const char**hd=mode==0?full:abbr;int tot=rw+1+tw;
        for(int j=0;j<5;j++){int m=(int)strlen(hd[j]);for(int i=0;i<3;i++){char t[24];int n=snprintf(t,sizeof(t),"%ld",val[i][j]);if(n>m)m=n;}cw[j]=m;tot+=1+m;}
        if(tot<=iw||mode==2)break;}
    const char**hd=mode==0?full:abbr;
    char b[160];int n=snprintf(b,sizeof(b),"%-*s %-*s",rw,mode==0?"Rank":"#",tw,"Team");
    for(int j=0;j<5&&n<(int)sizeof(b)-24;j++)n+=snprintf(b+n,sizeof(b)-(size_t)n," %*s",cw[j],hd[j]);
    draw_text(y+1,x+2,b,C_GOLD);
    for(int i=0;i<3&&y+2+i<y+h-1;i++){int col=tid[i]==0?C_RED:tid[i]==1?C_BLUE:C_PURPLE;
        const char*tn=strncmp(rows[i].name,"Team ",5)==0?rows[i].name+5:rows[i].name;
        n=snprintf(b,sizeof(b),"%-*d %-*.*s",rw,i+1,tw,tw,tn);
        for(int j=0;j<5&&n<(int)sizeof(b)-24;j++)n+=snprintf(b+n,sizeof(b)-(size_t)n," %*ld",cw[j],val[i][j]);
        attron(COLOR_PAIR(col));mvaddnstr(y+2+i,x+2,b,iw);attroff(COLOR_PAIR(col));}}
static void line_trunc(int y,int x,int w,const char*t,int color);
static void game_site_panel(int top,int x,int h,int w,int li,const UIState*s){const UIGame*g=s->game;const Location*l=&locations[li];
    static const char*nm[3]={"Gỗ  ","Đá  ","Sắt "};static const int yl[3]={GE_YIELD_WOOD,GE_YIELD_STONE,GE_YIELD_IRON};
    int last=top+h-9;(void)w;
    if(l->type==LOC_CASTLE){const UICastle*cc=&g->castle[li-GM_MINES];int mt=g->my_team;bool mine_=cc->owner==mt,neutral=cc->owner<0;
        char b[128];
        if(neutral)snprintf(b,sizeof(b),"%s  Trung lập (chưa có chủ)",l->name);else snprintf(b,sizeof(b),"%s  Chủ: Đội %d%s",l->name,cc->owner+1,mine_?" (đội bạn)":"");
        line_trunc(top+1,x+2,w-4,b,mine_?C_GREEN:C_WHITE);
        if(cc->item>=0&&cc->item<g->ncat)snprintf(b,sizeof(b),"DEF %u  %s",cc->def,g->cat[cc->item].name);else snprintf(b,sizeof(b),"DEF 0  (không phòng thủ)");
        if(top+2<=last)line_trunc(top+2,x+2,w-4,b,C_WHITE);
        if(top+3<=last){snprintf(b,sizeof(b),neutral?"Vàng: chưa có (cần chiếm)":"Vàng: +%d/%ds cho đội chủ",(int)GE_YIELD_GOLD,(int)(GE_TICK_MS/1000));line_trunc(top+3,x+2,w-4,b,C_MUTED);}
        /* chỉ liệt kê hành động hợp lệ ở trạng thái hiện tại (server vẫn kiểm tra lại) */
        int r=top+4;
        if(mine_){if(r<=last&&cc->item<0)line_trunc(r++,x+2,w-4,"[F] Shop  [B] Kho  [E] Xây phòng thủ",C_GOLD);
                  else if(r<=last)line_trunc(r++,x+2,w-4,"[X] Phá bỏ phòng thủ  [F] Shop  [B] Kho",C_GOLD);}
        else{if(cc->def>0){if(r<=last)line_trunc(r++,x+2,w-4,"[T] Tấn công (vũ khí chọn trong Kho)",C_GOLD);if(r<=last)line_trunc(r++,x+2,w-4,"Còn phòng thủ: chưa thể chiếm",C_MUTED);}
              else if(r<=last)line_trunc(r++,x+2,w-4,"[Q] Câu đố chiếm lâu đài",C_GOLD);}
        if(r<=last&&!mine_)line_trunc(r++,x+2,w-4,"[F] Shop  [B] Kho",C_MUTED);
        return;}
    mvprintw(top+1,x+2,"%s  Mỏ tài nguyên",l->name);
    for(int r=0;r<3&&top+2+r<=last;r++){bool has=(g->rights[g->my_team]>>(li*GE_MINE_RES+r))&1u;
        attron(COLOR_PAIR(has?C_GREEN:C_WHITE));mvprintw(top+2+r,x+2,"[%d] %s +%-2d/%ds  %s",r+1,nm[r],yl[r],(int)(GE_TICK_MS/1000),has?"đã có quyền":"chưa có quyền");attroff(COLOR_PAIR(has?C_GREEN:C_WHITE));}
    if(top+5<=last)mvprintw(top+5,x+2,"[Q] Mở câu đố khai thác");
}
static void side_panel(int y,int x,int h,int w,int li,const UIState*s){leaderboard(y,x,7,w,s);if(li<0||h<13)return;const Location*l=&locations[li];int top=y+8;draw_box(top,x,h-8,w,C_GOLD,l->type==LOC_CASTLE?" CASTLE ":" MINE ");if(s->game){game_site_panel(top,x,h,w,li,s);return;}if(l->type==LOC_CASTLE){mvprintw(top+2,x+2,"%s  Owner: %s",l->name,l->owner);mvprintw(top+3,x+2,"Defense: %d DEF",l->defense);mvprintw(top+4,x+2,"Item: %s",l->item);mvprintw(top+5,x+2,"[F] Defense shop");}else{mvprintw(top+2,x+2,"%s  Resource site",l->name);mvprintw(top+4,x+2,"[Q] Open quiz");}}
/* Opaque popup body. Under Sixel the terminal drops image pixels only for cells that are actually written, and
 * ncurses skips blank->blank cells; U+00A0 differs from ' ' in its model, so every popup cell is rewritten. */
static void fill_rect(int y,int x,int h,int w){
    char row[320];int n=0;bool nb=g_backend.kind==BACKEND_SIXEL&&MB_CUR_MAX>1;
    for(int i=0;i<w&&n+2<(int)sizeof(row);i++){if(nb){row[n++]=(char)0xC2;row[n++]=(char)0xA0;}else row[n++]=' ';}
    row[n]=0;for(int r=0;r<h;r++)mvaddstr(y+r,x,row);
}
/* UTF-8 helpers: widths are counted in code points, never in bytes, so Vietnamese text is never cut inside a character. */
static int cp_len(const char*t,int n){int c=0;for(int i=0;i<n;i++)if(((unsigned char)t[i]&0xC0)!=0x80)c++;return c;}
static int bytes_for_cp(const char*t,int cps){int i=0,c=0;while(t[i]){if(((unsigned char)t[i]&0xC0)!=0x80){if(c==cps)break;c++;}i++;}return i;}
static void line_trunc(int y,int x,int w,const char*t,int color){char b[320];int n=(int)strlen(t);
    if(cp_len(t,n)<=w){snprintf(b,sizeof(b),"%s",t);}else{int k=bytes_for_cp(t,w-1);snprintf(b,sizeof(b),"%.*s…",k,t);}draw_text(y,x,b,color);}
static int wrap_text(int y,int x,int w,int maxrows,const char*t,int color){char line[320]="";int rows=0,lcp=0;const char*p=t;
    for(;;){while(*p==' ')p++;if(!*p)break;const char*e=p;while(*e&&*e!=' '&&*e!='\n')e++;int wl=(int)(e-p),wcp=cp_len(p,wl);
        while(wcp>w){int k=bytes_for_cp(p,w);if(lcp){if(rows<maxrows)draw_text(y+rows,x,line,color);rows++;line[0]=0;lcp=0;}
            if(rows<maxrows){char tmp[320];snprintf(tmp,sizeof(tmp),"%.*s",k,p);draw_text(y+rows,x,tmp,color);}rows++;p+=k;wl-=k;wcp-=w;}
        if(lcp&&lcp+1+wcp>w){if(rows<maxrows)draw_text(y+rows,x,line,color);rows++;line[0]=0;lcp=0;}
        size_t L=strlen(line);if(lcp){line[L++]=' ';}snprintf(line+L,sizeof(line)-L,"%.*s",wl,p);lcp+=(lcp?1:0)+wcp;
        p=e;if(*p=='\n'){if(rows<maxrows)draw_text(y+rows,x,line,color);rows++;line[0]=0;lcp=0;p++;}}
    if(lcp){if(rows<maxrows)draw_text(y+rows,x,line,color);rows++;}
    return rows>maxrows?maxrows:rows;}
static void popup_quiz(const UIState*s,int rows,int cols){const UIGame*g=s->game;static const char*nm[3]={"Gỗ  ","Đá  ","Sắt "};
    int w=cols>76?72:cols-6,h=g->mode==2?15:10,y=(rows-h)/2,x=(cols-w)/2,iw=w-4;popup_rect=(CellRect){y,x,h,w};fill_rect(y,x,h,w);
    if(g->mode==1){const int li=current_location(s);draw_box(y,x,h,w,C_GOLD," KHAI THÁC MỎ ");mvprintw(y+1,x+2,"%s: chọn tài nguyên để mở câu đố",li>=0?locations[li].name:"?");
        static const int yl[3]={GE_YIELD_WOOD,GE_YIELD_STONE,GE_YIELD_IRON};static const char*lv[3]={"dễ        ","trung bình","trung bình"};
        for(int r=0;r<3;r++){bool has=li>=0&&((g->rights[g->my_team]>>(li*GE_MINE_RES+r))&1u);char b[160];
            snprintf(b,sizeof(b),"[%d] %s  câu %s  +%-2d/%ds  %s",r+1,nm[r],lv[r],yl[r],(int)(GE_TICK_MS/1000),has?"đã có quyền":"chưa có quyền");line_trunc(y+3+r,x+2,iw,b,has?C_GREEN:C_WHITE);}
        draw_text(y+7,x+2,"Trả lời đúng để đội được khai thác. Sai thì thử lại.",C_MUTED);draw_text(y+8,x+2,"[1-3] Chọn   [Esc] Đóng",C_MUTED);return;}
    bool cq=g->quiz_mine>=GM_MINES&&g->quiz_mine<LOCATIONS;draw_box(y,x,h,w,C_GOLD,cq?" CÂU ĐỐ CHIẾM LÂU ĐÀI ":" CÂU ĐỐ KHAI THÁC ");char hd[96];
    if(cq)snprintf(hd,sizeof(hd),"%s · câu khó · trả lời đúng để chiếm",locations[g->quiz_mine].name);else snprintf(hd,sizeof(hd),"%s · %s",g->quiz_mine>=0&&g->quiz_mine<GM_MINES?locations[g->quiz_mine].name:"?",nm[g->quiz_res%3]);draw_text(y+1,x+2,hd,C_CYAN);
    wrap_text(y+3,x+2,iw,4,g->qtext,C_WHITE);
    for(int i=0;i<4;i++){char b[160];snprintf(b,sizeof(b),"%c) %s",'A'+i,g->qopt[i]);line_trunc(y+8+i,x+2,iw,b,C_GOLD);}
    draw_text(y+13,x+2,"[A-D] hoặc [1-4] Trả lời   [Esc] Đóng",C_MUTED);}
static bool can_afford(const UIGame*g,int i,unsigned qty){const UIItem*it=&g->cat[i];int t=g->my_team;
    return (unsigned long long)it->cost[0]*qty<=g->res[t][0]&&(unsigned long long)it->cost[1]*qty<=g->res[t][1]&&(unsigned long long)it->cost[2]*qty<=g->res[t][2];}
/* Shop: giá/chỉ số/kho đều do server gửi (ITEM_CATALOG, INVENTORY_STATE); UI chỉ hiển thị, không trừ tiền. */
static void popup_shop(const UIState*s,int rows,int cols){const UIGame*g=s->game;int w=cols>76?72:cols-6,h=15,y=(rows-h)/2,x=(cols-w)/2,iw=w-4,t=g->my_team;
    popup_rect=(CellRect){y,x,h,w};fill_rect(y,x,h,w);draw_box(y,x,h,w,C_GOLD," CỬA HÀNG LÂU ĐÀI ");
    char b[200];snprintf(b,sizeof(b),"Đội: Gỗ %u | Đá %u | Sắt %u | Vàng %u",g->res[t][0],g->res[t][1],g->res[t][2],g->res[t][3]);line_trunc(y+1,x+2,iw,b,C_WHITE);
    snprintf(b,sizeof(b),"Số lượng mỗi lần mua: %d   (giá tính theo số lượng)",g->qty);line_trunc(y+2,x+2,iw,b,C_MUTED);
    line_trunc(y+3,x+2,iw,"     Vật phẩm      Chỉ số    Gỗ    Đá   Sắt   Kho",C_CYAN);
    if(g->ncat<UI_ITEMS){line_trunc(y+5,x+2,iw,"Chưa nhận danh mục vật phẩm từ server.",C_RED);}
    for(int i=0;i<g->ncat&&i<UI_ITEMS;i++){const UIItem*it=&g->cat[i];bool ok=can_afford(g,i,(unsigned)g->qty);
        snprintf(b,sizeof(b),"[%d] %-12s %s %5u %5u %5u %5u %5u  %s",i+1,it->name,it->kind?"ATK":"DEF",it->power,it->cost[0],it->cost[1],it->cost[2],g->inv[i],ok?"đủ":"thiếu");
        line_trunc(y+4+i,x+2,iw,b,ok?C_GREEN:C_MUTED);}
    line_trunc(y+12,x+2,iw,"[1-7] Mua   [+] Đổi số lượng 1/5/10   [Esc] Đóng",C_MUTED);}
/* Kho: số lượng thật theo đội; chọn một vật phẩm rồi dùng ngay trong ngữ cảnh lâu đài (E xây, T tấn công). */
static void popup_bag(const UIState*s,int rows,int cols){const UIGame*g=s->game;int w=cols>76?72:cols-6,h=15,y=(rows-h)/2,x=(cols-w)/2,iw=w-4,t=g->my_team;
    popup_rect=(CellRect){y,x,h,w};fill_rect(y,x,h,w);draw_box(y,x,h,w,C_GOLD," KHO CỦA ĐỘI ");
    char b[200];snprintf(b,sizeof(b),"Tài nguyên: Vàng %u | Sắt %u | Đá %u | Gỗ %u",g->res[t][3],g->res[t][2],g->res[t][1],g->res[t][0]);line_trunc(y+1,x+2,iw,b,C_WHITE);
    line_trunc(y+2,x+2,iw,"Kho dùng chung cả đội. Chọn vật phẩm để xây hoặc tấn công.",C_MUTED);
    for(int i=0;i<g->ncat&&i<UI_ITEMS;i++){const UIItem*it=&g->cat[i];
        snprintf(b,sizeof(b),"%c[%d] %-12s %s %5u   x%u",g->sel==i?'>':' ',i+1,it->name,it->kind?"ATK":"DEF",it->power,g->inv[i]);
        line_trunc(y+4+i,x+2,iw,b,g->sel==i?C_GOLD:(g->inv[i]?C_WHITE:C_MUTED));}
    if(g->sel>=0&&g->sel<g->ncat)snprintf(b,sizeof(b),"Đã chọn: %s. %s",g->cat[g->sel].name,g->cat[g->sel].kind?"[T] tấn công lâu đài đối phương đang có phòng thủ.":"[E] xây tại lâu đài của đội (chưa có phòng thủ).");
    else snprintf(b,sizeof(b),"Nhấn 1-7 để chọn vật phẩm.");
    line_trunc(y+12,x+2,iw,b,C_CYAN);line_trunc(y+13,x+2,iw,"[1-7] Chọn   [Enter] Dùng ngay   [B/Esc] Đóng",C_MUTED);}
/* Kết quả cuối trận: hạng do server tính (vàng > sắt > đá > gỗ), không có điểm tổng. */
static void popup_result(const UIState*s,int rows,int cols){const UIGame*g=s->game;int w=cols>76?72:cols-6,h=13,y=(rows-h)/2,x=(cols-w)/2,iw=w-4;
    popup_rect=(CellRect){y,x,h,w};fill_rect(y,x,h,w);draw_box(y,x,h,w,C_GOLD," KẾT QUẢ TRẬN ĐẤU ");
    line_trunc(y+1,x+2,iw,"Hạng theo: vàng, rồi sắt, đá, gỗ. Hòa hoàn toàn: đội số nhỏ hơn.",C_MUTED);
    line_trunc(y+3,x+2,iw,"#  Đội           Lâu đài  Vàng   Sắt    Đá    Gỗ",C_CYAN);
    for(int i=0;i<g->result_n&&i<3;i++){int tm=g->result[i].team%3;char b[160];
        snprintf(b,sizeof(b),"%d  Team %-8s %5d %7u %6u %6u %6u",i+1,teams[tm].name+5,g->result[i].castles,g->result[i].res[3],g->result[i].res[2],g->result[i].res[1],g->result[i].res[0]);
        line_trunc(y+4+i,x+2,iw,b,tm==0?C_RED:tm==1?C_BLUE:C_PURPLE);}
    {char b[96];snprintf(b,sizeof(b),g->result[0].team==g->my_team?"Đội bạn đứng nhất!":"Đội bạn hạng %d.",1);int me=0;for(int i=0;i<g->result_n;i++)if(g->result[i].team==g->my_team)me=i+1;
     if(me>1)snprintf(b,sizeof(b),"Đội bạn hạng %d.",me);
     line_trunc(y+8,x+2,iw,b,C_GOLD);}
    line_trunc(y+11,x+2,iw,"[Esc] Rời trận",C_MUTED);}
/* Chat đội: lịch sử có giới hạn từ server + dòng nhập; mọi phím chữ đi vào ô nhập (không điều khiển nhân vật). */
static void popup_chat(const UIState*s,int rows,int cols){const UIGame*g=s->game;int w=cols>76?72:cols-6,h=14,y=(rows-h)/2,x=(cols-w)/2,iw=w-4;
    popup_rect=(CellRect){y,x,h,w};fill_rect(y,x,h,w);draw_box(y,x,h,w,C_GOLD," CHAT ĐỘI ");
    line_trunc(y+1,x+2,iw,"Chỉ thành viên cùng đội trong trận này nhìn thấy.",C_MUTED);
    int first=g->nchat>8?g->nchat-8:0;
    if(!g->nchat)line_trunc(y+3,x+2,iw,"(chưa có tin nhắn)",C_MUTED);
    for(int i=first;i<g->nchat&&i-first<8;i++){char b[260];snprintf(b,sizeof(b),"%s: %s",g->chat[i].name,g->chat[i].text);line_trunc(y+3+i-first,x+2,iw,b,g->chat[i].team==g->my_team+1?C_WHITE:C_MUTED);}
    {char b[200];snprintf(b,sizeof(b),"> %s",s->chat);line_trunc(y+11,x+2,iw,b,C_GOLD);}
    line_trunc(y+12,x+2,iw,"[Enter] Gửi   [Esc] Đóng   (gõ tiếng Việt có dấu được)",C_MUTED);}
static void popup(const UIState*s,int rows,int cols){if(s->game&&s->chat_open&&!(s->game->result_n&&s->game->state==2)){popup_chat(s,rows,cols);return;}if(s->game&&s->game->result_n&&s->game->state==2){popup_result(s,rows,cols);return;}if(s->game&&s->quiz_open){popup_quiz(s,rows,cols);return;}if(s->game&&s->shop_open){popup_shop(s,rows,cols);return;}if(s->game&&s->bag_open){popup_bag(s,rows,cols);return;}
const char*title=s->chat_open?" TEAM CHAT ":s->bag_open?" TEAM INVENTORY ":s->shop_open?" CASTLE SHOP ":" MINING QUIZ ";int w=cols>56?52:cols-6,h=s->chat_open?7:10,y=(rows-h)/2,x=(cols-w)/2;popup_rect=(CellRect){y,x,h,w};fill_rect(y,x,h,w);draw_box(y,x,h,w,C_GOLD,title);if(s->chat_open){if(s->game){draw_text(y+2,x+2,"Chat đội: chưa triển khai (chưa có backend).",C_WHITE);draw_text(y+4,x+2,"Nhấn Esc để đóng.",C_MUTED);}else{draw_text(y+2,x+2,"Mock chat. Type and press Enter to send.",C_WHITE);mvprintw(y+4,x+2,"> %s",s->chat);}}else if(s->bag_open&&s->game){const UIGame*g=s->game;char b[120];int t=g->my_team;snprintf(b,sizeof(b),"Tài nguyên đội: Vàng %u | Sắt %u | Đá %u | Gỗ %u",g->res[t][3],g->res[t][2],g->res[t][1],g->res[t][0]);line_trunc(y+2,x+2,w-4,b,C_WHITE);draw_text(y+4,x+2,"Vật phẩm: chưa triển khai (Phase 5).",C_WHITE);draw_text(y+6,x+2,"Nhấn B hoặc Esc để đóng",C_MUTED);}else if(s->bag_open){draw_text(y+2,x+2,"TEAM RED   Gold 45 | Iron 95 | Stone 280 | Wood 620",C_RED);draw_text(y+4,x+2,"Items: Catapult x1",C_WHITE);draw_text(y+6,x+2,"Press B or Esc to close",C_MUTED);}else if(s->shop_open&&s->game){draw_text(y+2,x+2,"Cửa hàng phòng thủ: chưa triển khai (Phase 5).",C_WHITE);draw_text(y+6,x+2,"Nhấn Esc để đóng.",C_MUTED);}else if(s->shop_open){draw_text(y+2,x+2,"Fence 200 DEF   Wood wall 1000 DEF",C_WHITE);draw_text(y+4,x+2,"Stone wall 3000 DEF   Legend wall 8000 DEF",C_WHITE);draw_text(y+6,x+2,"Mock shop. Esc closes.",C_MUTED);}else{draw_text(y+2,x+2,"Which resource is produced by this site?",C_WHITE);draw_text(y+4,x+2,"1) Wood     2) Stone     3) Iron",C_GOLD);draw_text(y+6,x+2,"Mock quiz. Esc closes.",C_MUTED);}}
static void present_sixel(const UIState *s,const GraphicsAssets *assets,int rows,int cols);
void render_ui(const UIState*s,const GraphicsAssets *assets){int rows,cols;getmaxyx(stdscr,rows,cols);erase();board_rect=popup_rect=(CellRect){0,0,0,0};init_colors();if(rows<24||cols<80){centered(rows/2,0,cols,"Terminal too small. Resize to at least 80x24.",C_GOLD);refresh();return;}
 draw_box(0,0,3,cols,C_CYAN,NULL);if(s->real){draw_text(1,2,cols<104?"CONQUEST":"CONQUEST: ĐẤU TRƯỜNG LÂU ĐÀI",C_GOLD);int mx=cols<104?14:cols/3,px2=cols<104?26:cols/2,tx=cols<104?cols/2+4:cols*3/4;mvprintw(1,mx,"%s",s->hdr_match);mvprintw(1,px2,"Player: %.20s",s->hdr_player);mvprintw(1,tx,"%.30s",s->hdr_team);if(s->game)mvprintw(1,cols-11,"%s",s->game->clock);}else if(cols<104){draw_text(1,2,"CONQUEST",C_GOLD);mvprintw(1,14,"#003");mvprintw(1,25,"03:17:26");mvprintw(1,42,"Team Red");}else{draw_text(1,2,"CONQUEST: ĐẤU TRƯỜNG LÂU ĐÀI",C_GOLD);mvprintw(1,cols/3,"Match #003");mvprintw(1,cols/2,"Time 03:17:26");mvprintw(1,cols*3/4,"Team: Team Red");}
 int bottom=rows-5,available=bottom-4,side=cols/3;if(side<(cols<100?30:36))side=cols<100?30:36;if(cols-side<44)side=cols-44;board(4,1,available,cols-side-2,s,assets);side_panel(4,cols-side,available,side-1,current_location(s),s);
 draw_box(bottom,1,3,cols-2,C_CYAN," MATCH LOG ");if(s->real){int pw=s->game?16:0;line_trunc(bottom+1,14,cols-18-pw,s->notice,C_WHITE);   /* số người đang kết nối thật (không tính người đã rời) */
  if(s->game){char pc[24];snprintf(pc,sizeof(pc),"Players: %d/%d",s->game->nplayers,UI_MAX_PLAYERS);mvaddnstr(bottom+1,cols-3-(int)strlen(pc),pc,(int)strlen(pc));}}else mvaddnstr(bottom+1,14,s->notice,cols-18);
 mvhline(rows-1,0,ACS_HLINE,cols);if(s->real)mvprintw(rows-2,2,cols<105?"[WASD] Đi [Q] Đố [F] Shop [B] Kho [E] Xây [T] Đánh [Esc]":"[WASD] Di chuyển  [Q] Câu đố mỏ/lâu đài  [F] Shop  [B] Kho  [E] Xây  [X] Phá bỏ  [T] Tấn công  [Esc] Đóng/Rời");else if(cols<105)mvprintw(rows-2,2,"[WASD] Move [Q] Use [F] Shop [B] Bag [Enter] Chat [Esc] Quit");else mvprintw(rows-2,2,"[WASD/Arrows] Move   [Q] Interact   [F] Shop   [B] Inventory   [Enter] Chat   [Esc] Close/Quit");
 if(s->bag_open||s->chat_open||s->quiz_open||s->shop_open||(s->game&&s->game->result_n))popup(s,rows,cols);
 if(g_backend.debug&&s->real&&s->dbg[0]){mvaddnstr(rows-1,2,s->dbg,cols-4);}else if(g_backend.debug){char dbg[512];snprintf(dbg,sizeof(dbg)," backend=%s cell=%dx%d %s frame=%dms %s ",g_backend.name,g_backend.cell_w,g_backend.cell_h,g_backend.detail,frame_ms,g_backend.kind==BACKEND_SIXEL?hires_report:"canvas=half-block 1 art px per cell column / half row");mvaddnstr(rows-1,2,dbg,cols-4);}
 refresh();present_sixel(s,assets,rows,cols);}

/* Sixel path: ncurses owns the text cells; the Battlefield is painted as one RGB image over its blank cells.
 * The image is re-sent only when something it shows changes (or ncurses repainted around it). */
static void present_sixel(const UIState *s,const GraphicsAssets *assets,int rows,int cols){
    static uint8_t *fb;static size_t fb_cap;
    if(g_backend.kind!=BACKEND_SIXEL||board_rect.w<=0||board_rect.h<=0)return;
    unsigned long key=1469598103u;int vals[]={rows,cols,s->px,s->py,s->bag_open,s->chat_open,s->quiz_open,s->shop_open,s->real,s->game?(int)s->game->gen:0,board_rect.y,board_rect.x,board_rect.w,board_rect.h};
    for(size_t i=0;i<sizeof(vals)/sizeof(vals[0]);i++)key=(key^(unsigned long)vals[i])*1099511628211ul;
    if(key==last_sixel_key)return;
    int W=board_rect.w*g_backend.cell_w,H=board_rect.h*g_backend.cell_h;
    H-=H%6; /* whole sixel bands only: the image never spills into the border row below */
    size_t need=(size_t)W*H*3;if(need>fb_cap){uint8_t *n=realloc(fb,need);if(!n)return;fb=n;fb_cap=need;}
    struct timespec t0,t1;clock_gettime(CLOCK_MONOTONIC,&t0);
    hires_render(fb,W,H,s,assets);
    int ex0=0,ey0=0,ex1=0,ey1=0;
    if(popup_rect.w>0){ex0=(popup_rect.x-board_rect.x)*g_backend.cell_w;ex1=(popup_rect.x+popup_rect.w-board_rect.x)*g_backend.cell_w;
        ey0=(popup_rect.y-board_rect.y)*g_backend.cell_h;ey1=(popup_rect.y+popup_rect.h-board_rect.y)*g_backend.cell_h;}
    if(sixel_present(fb,W,H,board_rect.y,board_rect.x,ex0,ey0,ex1,ey1))last_sixel_key=key;
    clock_gettime(CLOCK_MONOTONIC,&t1);
    frame_ms=(int)((t1.tv_sec-t0.tv_sec)*1000+(t1.tv_nsec-t0.tv_nsec)/1000000);
}
