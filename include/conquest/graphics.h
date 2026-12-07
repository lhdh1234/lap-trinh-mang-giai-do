#ifndef CONQUEST_GRAPHICS_H
#define CONQUEST_GRAPHICS_H
#include <stdbool.h>
#include <stdint.h>

typedef struct { int width, height; uint8_t *rgba; } SpriteImage;
#define SPRITE_MAX_LOD 16
typedef struct { int count; SpriteImage lod[SPRITE_MAX_LOD]; } SpriteSet; /* ascending native sizes */
typedef struct {
    SpriteSet castle, knight, mine, pine[3], mountain[3], grass[3], rock;
} GraphicsAssets;
typedef struct { int width, height; uint8_t *pixels; } PixelCanvas;

bool graphics_assets_load(GraphicsAssets *assets, const char *directory);
void graphics_assets_free(GraphicsAssets *assets);
/* Largest native size that fits max_w x max_h; smallest if none fits. */
const SpriteImage *sprite_pick(const SpriteSet *set, int max_w, int max_h);
bool pixel_canvas_create(PixelCanvas *canvas, int width, int height);
void pixel_canvas_destroy(PixelCanvas *canvas);
void pixel_canvas_clear(PixelCanvas *canvas, uint8_t color);
void pixel_canvas_blit(PixelCanvas *canvas, const SpriteImage *sprite, int x, int y,
                       int width, int height, int team, bool flip_x);
void pixel_canvas_pixel(PixelCanvas *canvas, int x, int y, uint8_t color);
void pixel_canvas_rect(PixelCanvas *canvas, int x, int y, int width, int height, uint8_t color);
void pixel_canvas_line(PixelCanvas *canvas, int x1, int y1, int x2, int y2, uint8_t color, int thickness);
const uint8_t *graphics_palette_rgb(int pix_color); /* 3 bytes */
void graphics_init_colors(void);
void graphics_restore_colors(void); /* call after endwin() */
int graphics_color_pair(uint8_t foreground, uint8_t background);
void graphics_draw_canvas(const PixelCanvas *canvas, int screen_x, int screen_y);

enum {
    PIX_BG=0, PIX_OUTLINE, PIX_STONE_DARK, PIX_STONE, PIX_STONE_LIGHT, PIX_STONE_HI,
    PIX_RED_DARK, PIX_RED, PIX_RED_LIGHT, PIX_BLUE_DARK, PIX_BLUE, PIX_BLUE_LIGHT,
    PIX_PURPLE_DARK, PIX_PURPLE, PIX_PURPLE_LIGHT, PIX_NEUTRAL_DARK, PIX_NEUTRAL,
    PIX_NEUTRAL_LIGHT, PIX_GOLD_DARK, PIX_GOLD, PIX_TORCH, PIX_GRASS_DARK,
    PIX_GRASS, PIX_GRASS_LIGHT, PIX_DIRT_DARK, PIX_DIRT, PIX_DIRT_LIGHT,
    PIX_COLOR_COUNT
};

#endif
