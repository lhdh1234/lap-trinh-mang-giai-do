#include "conquest/game_map.h"
#include <stdlib.h>

const GmSite gm_sites[GM_SITES] = {
    { GM_MINE, 0, 12, 6, "M1" }, { GM_MINE, 1, 52, 6, "M2" }, { GM_MINE, 2, 7, 12, "M3" },
    { GM_MINE, 3, 57, 12, "M4" }, { GM_MINE, 4, 7, 25, "M5" }, { GM_MINE, 5, 57, 25, "M6" },
    { GM_CASTLE, 0, 32, 9, "C1" }, { GM_CASTLE, 1, 18, 19, "C2" }, { GM_CASTLE, 2, 46, 19, "C3" },
};

bool gm_in_bounds(int x, int y) { return x >= GM_X_MIN && x <= GM_X_MAX && y >= GM_Y_MIN && y <= GM_Y_MAX; }

int gm_site_at(int x, int y) {
    for (int i = 0; i < GM_SITES; i++) if (gm_sites[i].x == x && gm_sites[i].y == y) return i;
    return -1;
}

bool gm_step_ok(int fx, int fy, int tx, int ty) {
    return gm_in_bounds(fx, fy) && gm_in_bounds(tx, ty) && abs(tx - fx) + abs(ty - fy) == 1;
}
