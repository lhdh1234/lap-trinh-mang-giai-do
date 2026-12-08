#ifndef CONQUEST_SIXEL_H
#define CONQUEST_SIXEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { BACKEND_HALFBLOCK, BACKEND_SIXEL } BackendKind;
typedef struct {
    BackendKind kind;
    int cell_w, cell_h;   /* terminal cell size in pixels (Sixel only) */
    bool debug;
    char name[24];        /* "sixel" or "halfblock" */
    char detail[160];     /* runtime resolution report, shown with --debug */
} GraphicsBackend;

extern GraphicsBackend g_backend;

/* Must run before initscr(): queries DA1 (Sixel capability) and CSI 16 t (cell pixels).
 * CONQUEST_RENDERER=sixel|halfblock overrides the automatic choice. */
int backend_detect(void);   /* 0 = ok; -1 = --renderer=sixel ep buoc nhung khong dung duoc (xem g_backend.detail) */

/* Encode an RGB framebuffer as one Sixel DCS string and write it at cell (row,col) (0-based).
 * Pixels inside the exclusion rectangle (pixel coords, ex1/ey1 exclusive) are left transparent. */
bool sixel_present(const uint8_t *rgb, int w, int h, int row, int col, int ex0, int ey0, int ex1, int ey1);

#endif
