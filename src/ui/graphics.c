#include "conquest/graphics.h"
#include <ncursesw/curses.h>
#include <png.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

static const unsigned char rgb[PIX_COLOR_COUNT][3]={
 {6,18,22},{24,32,37},{57,67,73},{103,113,119},{153,162,162},{195,198,187},
 {113,53,55},{211,91,83},{241,139,112},{52,91,137},{87,153,213},{145,195,235},
 {91,61,111},{160,107,185},{208,159,224},{91,78,59},{157,133,91},{206,185,137},
 {119,80,38},{192,145,65},{248,201,103},{0,85,0},{0,135,0},{95,175,95},
 {78,56,39},{133,95,55},{177,133,75}
};
const uint8_t *graphics_palette_rgb(int c){return rgb[c<0||c>=PIX_COLOR_COUNT?0:c];}
static int pair_cache[PIX_COLOR_COUNT][PIX_COLOR_COUNT];
static int next_pair=32;
static bool unicode_blocks=true;

static uint8_t classify(unsigned char r,unsigned char g,unsigned char b){
    static const unsigned char source[][3]={{6,18,22},{24,32,37},{57,67,73},{103,113,119},{153,162,162},{195,198,187},{113,53,55},{211,91,83},{241,139,112},{119,80,38},{192,145,65},{248,201,103},{22,59,36},{39,91,48},{70,133,62},{78,56,39},{133,95,55},{177,133,75}};
    static const uint8_t destination[]={PIX_BG,PIX_OUTLINE,PIX_STONE_DARK,PIX_STONE,PIX_STONE_LIGHT,PIX_STONE_HI,PIX_RED_DARK,PIX_RED,PIX_RED_LIGHT,PIX_GOLD_DARK,PIX_GOLD,PIX_TORCH,PIX_GRASS_DARK,PIX_GRASS,PIX_GRASS_LIGHT,PIX_DIRT_DARK,PIX_DIRT,PIX_DIRT_LIGHT};
    int best=0,best_distance=INT_MAX;
    for(int i=0;i<(int)(sizeof(destination)/sizeof(destination[0]));i++){int dr=(int)r-source[i][0],dg=(int)g-source[i][1],db=(int)b-source[i][2],dist=dr*dr+dg*dg+db*db;if(dist<best_distance){best=i;best_distance=dist;}}
    return destination[best];
}
static bool sprite_load(SpriteImage *out,const char *path){png_image image;memset(&image,0,sizeof(image));image.version=PNG_IMAGE_VERSION;if(!png_image_begin_read_from_file(&image,path))return false;image.format=PNG_FORMAT_RGBA;png_bytep bytes=malloc(PNG_IMAGE_SIZE(image));if(!bytes){png_image_free(&image);return false;}if(!png_image_finish_read(&image,NULL,bytes,0,NULL)){free(bytes);png_image_free(&image);return false;}out->width=(int)image.width;out->height=(int)image.height;out->rgba=bytes;png_image_free(&image);return out->width>0&&out->height>0;}
static bool load_one(SpriteImage *s,const char *dir,const char *name){char path[512];int n=snprintf(path,sizeof(path),"%s/%s",dir,name);return n>0&&(size_t)n<sizeof(path)&&sprite_load(s,path);}
static void set_load(SpriteSet *set,const char *dir,const char *kind,int variant){
    /* Sprites are authored at several native sizes: <kind>-<variant>-<width>.png, ascending width. */
    for(int w=3;w<=64&&set->count<SPRITE_MAX_LOD;w++){char name[64];snprintf(name,sizeof(name),"%s-%d-%d.png",kind,variant,w);
        if(load_one(&set->lod[set->count],dir,name))set->count++;}
}
const SpriteImage *sprite_pick(const SpriteSet *set,int max_w,int max_h){
    const SpriteImage *best=NULL;
    for(int i=0;i<set->count;i++){const SpriteImage *s=&set->lod[i];if(s->width<=max_w&&s->height<=max_h)best=s;}
    return best?best:(set->count?&set->lod[0]:NULL);
}
static SpriteSet *asset_sets(GraphicsAssets *a,int i,const char **kind,int *variant){
    static const char *kinds[]={"castle","knight","mine","rock","pine","pine","pine","mountain","mountain","mountain","grass","grass","grass"};
    static const int variants[]={0,0,0,0,0,1,2,0,1,2,0,1,2};
    SpriteSet *sets[]={&a->castle,&a->knight,&a->mine,&a->rock,&a->pine[0],&a->pine[1],&a->pine[2],&a->mountain[0],&a->mountain[1],&a->mountain[2],&a->grass[0],&a->grass[1],&a->grass[2]};
    *kind=kinds[i];*variant=variants[i];return sets[i];
}
#define ASSET_SETS 13
bool graphics_assets_load(GraphicsAssets *a,const char *dir){
    memset(a,0,sizeof(*a));
    for(int i=0;i<ASSET_SETS;i++){const char *kind;int variant;SpriteSet *set=asset_sets(a,i,&kind,&variant);set_load(set,dir,kind,variant);if(!set->count){graphics_assets_free(a);return false;}}
    return true;
}
void graphics_assets_free(GraphicsAssets *a){
    for(int i=0;i<ASSET_SETS;i++){const char *kind;int variant;SpriteSet *set=asset_sets(a,i,&kind,&variant);
        for(int j=0;j<set->count;j++){free(set->lod[j].rgba);set->lod[j].rgba=NULL;}set->count=0;}
}
bool pixel_canvas_create(PixelCanvas *c,int w,int h){if(w<=0||h<=0||(size_t)w>SIZE_MAX/(size_t)h)return false;c->pixels=calloc((size_t)w*h,1);if(!c->pixels)return false;c->width=w;c->height=h;return true;}
void pixel_canvas_destroy(PixelCanvas *c){free(c->pixels);memset(c,0,sizeof(*c));}
void pixel_canvas_clear(PixelCanvas *c,uint8_t color){memset(c->pixels,color,(size_t)c->width*c->height);}
void pixel_canvas_pixel(PixelCanvas *c,int x,int y,uint8_t color){if(x>=0&&x<c->width&&y>=0&&y<c->height)c->pixels[(size_t)y*c->width+x]=color;}
void pixel_canvas_rect(PixelCanvas *c,int x,int y,int w,int h,uint8_t color){for(int py=y;py<y+h;py++)for(int px=x;px<x+w;px++)pixel_canvas_pixel(c,px,py,color);}
void pixel_canvas_line(PixelCanvas *c,int x1,int y1,int x2,int y2,uint8_t color,int t){int dx=abs(x2-x1),sx=x1<x2?1:-1,dy=-abs(y2-y1),sy=y1<y2?1:-1,err=dx+dy;for(;;){pixel_canvas_rect(c,x1-t/2,y1-t/2,t,t,color);if(x1==x2&&y1==y2)break;int e2=2*err;if(e2>=dy){err+=dy;x1+=sx;}if(e2<=dx){err+=dx;y1+=sy;}}}
void pixel_canvas_blit(PixelCanvas *c,const SpriteImage *s,int x,int y,int w,int h,int team,bool flip){if(!s->rgba||w<=0||h<=0)return;for(int py=0;py<h;py++){int sy=py*s->height/h;for(int px=0;px<w;px++){int sx=px*s->width/w;if(flip)sx=s->width-1-sx;const unsigned char *rgba=s->rgba+((size_t)sy*s->width+sx)*4;if(rgba[3]<96)continue;uint8_t ci=classify(rgba[0],rgba[1],rgba[2]);if(ci>=PIX_RED_DARK&&ci<=PIX_RED_LIGHT){if(team==1)ci=(uint8_t)(PIX_BLUE_DARK+(ci-PIX_RED_DARK));else if(team==2)ci=(uint8_t)(PIX_PURPLE_DARK+(ci-PIX_RED_DARK));else if(team==3)ci=(uint8_t)(PIX_NEUTRAL_DARK+(ci-PIX_RED_DARK));}pixel_canvas_pixel(c,x+px,y+py,ci);}}}
#define PALETTE_BASE 16 /* xterm cube slots the HUD does not use; redefined to exact RGB when the terminal allows */
static bool palette_redefined=false;
void graphics_init_colors(void){
    memset(pair_cache,0xff,sizeof(pair_cache));next_pair=32;unicode_blocks=wcwidth(L'▀')==1;start_color();use_default_colors();
    palette_redefined=false;
    if(COLORS>=256&&can_change_color()&&!getenv("CONQUEST_NO_PALETTE")){
        bool ok=true;for(int i=0;i<PIX_COLOR_COUNT&&ok;i++)ok=init_extended_color(PALETTE_BASE+i,rgb[i][0]*1000/255,rgb[i][1]*1000/255,rgb[i][2]*1000/255)!=ERR;
        palette_redefined=ok;
    }
}
void graphics_restore_colors(void){if(palette_redefined){fputs("]104",stdout);fflush(stdout);palette_redefined=false;}}
static int nearest_xterm(uint8_t color){if(palette_redefined)return PALETTE_BASE+color;int best=0,dist=INT_MAX,max_colors=COLORS>0&&COLORS<256?COLORS:256;for(int id=0;id<max_colors;id++){int r,g,b;if(id<16){static const int basic[16][3]={{0,0,0},{205,0,0},{0,205,0},{205,205,0},{0,0,238},{205,0,205},{0,205,205},{229,229,229},{127,127,127},{255,0,0},{0,255,0},{255,255,0},{92,92,255},{255,0,255},{0,255,255},{255,255,255}};r=basic[id][0];g=basic[id][1];b=basic[id][2];}else if(id<232){int v=id-16;r=(v/36)?55+(v/36)*40:0;g=((v/6)%6)?55+((v/6)%6)*40:0;b=(v%6)?55+(v%6)*40:0;}else{r=g=b=8+(id-232)*10;}int dr=(int)rgb[color][0]-r,dg=(int)rgb[color][1]-g,db=(int)rgb[color][2]-b,d=dr*dr+dg*dg+db*db;if(d<dist){dist=d;best=id;}}return best;}
int graphics_color_pair(uint8_t fg,uint8_t bg){if(fg>=PIX_COLOR_COUNT||bg>=PIX_COLOR_COUNT)return 0;int cached=pair_cache[fg][bg];if(cached>=0)return cached;if(next_pair>=COLOR_PAIRS)return 0;int f=nearest_xterm(fg),b=nearest_xterm(bg),id=next_pair++;if(init_extended_pair(id,f,b)==ERR)return 0;pair_cache[fg][bg]=id;return id;}
void graphics_draw_canvas(const PixelCanvas *c,int sx,int sy){for(int y=0;y<c->height/2;y++)for(int x=0;x<c->width;x++){uint8_t fg=c->pixels[(size_t)(y*2)*c->width+x],bg=c->pixels[(size_t)(y*2+1)*c->width+x];int pair=graphics_color_pair(fg,bg);if(unicode_blocks){cchar_t glyph;if(setcchar(&glyph,L"▀",A_NORMAL,(short)pair,NULL)==OK)mvadd_wch(sy+y,sx+x,&glyph);}else{char glyph=(fg==PIX_BG&&bg==PIX_BG)?' ':fg==PIX_BG?'.':'#';attron(COLOR_PAIR(pair));mvaddch(sy+y,sx+x,glyph);attroff(COLOR_PAIR(pair));}}}
