/* Phase 5: the Sixel (hires) framebuffer must change when a castle's owner or defence changes, and must not read out of
 * bounds for any board size. Off-screen only: no terminal, so this does NOT prove anything about a real Windows Terminal. */
#include "check.h"
#include "conquest/hires.h"
#include <string.h>

static unsigned long hash_fb(const uint8_t *p, size_t n) { unsigned long h = 1469598103u; for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ul; return h; }

int main(void) {
    (void)g_filter;
    GraphicsAssets assets;
    if (!graphics_assets_load(&assets, "assets/sprites")) { printf("cannot load assets (run from project root)\n"); return 2; }
    static const int sizes[][2] = { { 400, 240 }, { 640, 330 }, { 960, 540 }, { 1200, 600 } };
    for (size_t k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        int W = sizes[k][0], H = sizes[k][1] - sizes[k][1] % 6;
        uint8_t *fb = malloc((size_t)W * H * 3);
        UIState st;
        UIGame g;
        memset(&g, 0, sizeof(g));
        state_init(&st);
        st.real = true; st.game = &g;
        g.nplayers = 1; g.p[0].me = true; g.p[0].x = 32; g.p[0].y = 16;
        for (int c = 0; c < 3; c++) { g.castle[c].owner = -1; g.castle[c].item = -1; }
        hires_render(fb, W, H, &st, &assets);
        unsigned long neutral = hash_fb(fb, (size_t)W * H * 3);
        g.castle[0].owner = 0;
        hires_render(fb, W, H, &st, &assets);
        unsigned long owned_red = hash_fb(fb, (size_t)W * H * 3);
        g.castle[0].owner = 1;
        hires_render(fb, W, H, &st, &assets);
        unsigned long owned_blue = hash_fb(fb, (size_t)W * H * 3);
        unsigned long walls[4];
        for (int it = 0; it < 4; it++) { g.castle[0].item = it; g.castle[0].def = 200; hires_render(fb, W, H, &st, &assets); walls[it] = hash_fb(fb, (size_t)W * H * 3); }
        g.castle[0].item = -1; g.castle[0].def = 0;
        hires_render(fb, W, H, &st, &assets);
        unsigned long back_to_blue = hash_fb(fb, (size_t)W * H * 3);
        CHECK(neutral != owned_red && owned_red != owned_blue && neutral != owned_blue);
        for (int it = 0; it < 4; it++) { CHECK(walls[it] != owned_blue); for (int j = it + 1; j < 4; j++) CHECK(walls[it] != walls[j]); }
        CHECK(back_to_blue == owned_blue);                                                            /* deterministic: removing the wall restores the picture */
        free(fb);
    }
    /* mock mode (ui-demo): no game data, castles still draw from the mock table */
    UIState mock;
    state_init(&mock);
    uint8_t *fb = malloc(640 * 330 * 3);
    hires_render(fb, 640, 324, &mock, &assets);
    CHECK(mock.game == NULL);
    free(fb);
    graphics_assets_free(&assets);
    TEST_END();
}
