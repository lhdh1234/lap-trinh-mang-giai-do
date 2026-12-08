#ifndef CONQUEST_GAME_MAP_H
#define CONQUEST_GAME_MAP_H
/* Bản đồ logic của trận (Phase 4): vị trí 6 mỏ M1-M6 và 3 lâu đài C1-C3 theo ô lưới, và luật bước đi.
 * Không chứa toạ độ render: UI tự đổi ô lưới sang pixel/ô terminal. */
#include <stdbool.h>
#include "conquest/game_config.h"

typedef enum { GM_MINE = 0, GM_CASTLE = 1 } GmKind;
typedef struct { GmKind kind; int index; int x, y; const char *name; } GmSite;   /* index: 0..5 mỏ, 0..2 lâu đài */

extern const GmSite gm_sites[GM_SITES];            /* 0..5 = M1..M6, 6..8 = C1..C3 (cùng thứ tự `locations[]` của UI) */
bool gm_in_bounds(int x, int y);
/* Địa điểm đứng đúng trên ô (x,y), hoặc -1. */
int gm_site_at(int x, int y);
/* Địa điểm GẦN NHẤT trong vùng tương tác của ô (x,y) (khoảng cách Chebyshev <= GE_INTERACT_RADIUS), hoặc -1.
 * Hòa khoảng cách -> chỉ số nhỏ hơn. *dist (nếu khác NULL) = khoảng cách tới địa điểm đó (hoặc tới địa điểm gần nhất nếu ngoài vùng).
 * Server dùng hàm này để xác thực; client dùng đúng hàm này để gợi ý: không có hai bản luật. */
int gm_site_near(int x, int y, int *dist);
/* Địa điểm gần nhất bất kể có trong vùng tương tác hay không (dùng cho debug/gợi ý). */
int gm_site_nearest(int x, int y, int *dist);
/* Một bước hợp lệ: đích trong bản đồ và cách ô hiện tại đúng 1 ô theo 4 hướng. */
bool gm_step_ok(int fx, int fy, int tx, int ty);
#endif
