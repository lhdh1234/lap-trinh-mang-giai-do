#ifndef CONQUEST_HIRES_H
#define CONQUEST_HIRES_H
#include "conquest/ui.h"

/* Render the Battlefield into an RGB framebuffer (w*h*3 bytes) at true pixel resolution.
 * Sprites keep their native pixel art and are enlarged only by an integer factor. */
void hires_render(uint8_t *rgb, int w, int h, const UIState *state, const GraphicsAssets *assets);
extern char hires_report[160]; /* last frame: framebuffer size, pixel scale, castle/knight sprite sizes */
#endif
