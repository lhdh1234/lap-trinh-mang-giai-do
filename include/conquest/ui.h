#ifndef CONQUEST_UI_H
#define CONQUEST_UI_H
#include <ncursesw/curses.h>
#include <stdbool.h>
#include "conquest/graphics.h"

#define LOCATIONS 9
typedef enum { LOC_MINE, LOC_CASTLE } LocationType;
typedef struct { LocationType type; int id, x, y; const char *name; const char *owner; int defense; const char *item; } Location;
typedef struct { const char *name, *color; int gold, iron, stone, wood; } Team;
typedef enum { POP_NONE, POP_BAG, POP_QUIZ, POP_SHOP } Popup;
/* Dữ liệu trận do SERVER gửi, đã được ui_client.c chuyển thành dạng vẽ được. NULL trong `make ui-demo` (mock). Renderer chỉ
 * đọc, không có luật chơi ở đây. Chỉ số đội 0..2 (đội 1..3 trên màn hình); res 0 gỗ, 1 đá, 2 sắt, 3 vàng. */
#define UI_MAX_PLAYERS 9
typedef struct {
    unsigned gen;                         /* đổi mỗi khi tranh Battlefield phải vẽ lại (vị trí, đội, kết nối) */
    int my_team, state;                   /* state: 1 đang chạy, 2 đã kết thúc */
    int nplayers;
    struct { int team, x, y; bool me; char name[24]; } p[UI_MAX_PLAYERS];    /* chỉ người đang kết nối */
    unsigned res[3][4];
    unsigned rights[3];                   /* bit = mine*3 + res */
    int rank[3];                          /* thứ tự đội, hạng 1 trước */
    int mode;                             /* cửa sổ quiz: 0 không, 1 chọn tài nguyên, 2 đang trả lời */
    int quiz_mine, quiz_res;
    char qtext[256], qopt[4][128];
    char clock[16];                       /* thời gian còn lại HH:MM:SS */
} UIGame;
typedef struct {
    int px, py, log_offset; bool chat_open, bag_open; char chat[160]; size_t chat_len;
    int selected_answer; bool quiz_open, shop_open; char notice[128];
    /* Real client only: identity shown in the Battlefield header, as the SERVER reported it. All empty in ui-demo,
     * which keeps its mock header. */
    bool real; char hdr_match[24], hdr_team[32], hdr_player[32];
    const UIGame *game;                 /* NULL = mock (ui-demo) */
} UIState;

/* Colour pair indices shared by every screen (initialised by ui_init_colors). */
enum { C_CYAN=1,C_GOLD,C_WHITE,C_MUTED,C_RED,C_BLUE,C_PURPLE,C_GREEN,C_CASTLE_RED,C_CASTLE_BLUE,C_CASTLE_PURPLE,C_CASTLE_NEUTRAL };
void ui_init_colors(void);
void ui_reset_graphics(void); /* forget the last Sixel image so the next Battlefield frame is sent again */
extern const Location locations[LOCATIONS];
extern const Team teams[3];
void state_init(UIState *s);
int current_location(const UIState *s);
void render_ui(const UIState *s, const GraphicsAssets *assets);
void handle_input(UIState *s, wint_t key);
void draw_box(int y, int x, int h, int w, int color, const char *title);
void draw_text(int y, int x, const char *text, int color);
int site_team(const UIState *s, int i); /* màu phe của địa điểm: lâu đài trung lập khi chơi thật (Phase 5 mới có chủ) */
int owner_team(const char *owner); /* 0 red, 1 blue, 2 purple, 3 neutral */
void draw_site_label(int y, int center_x, int clip_left, int clip_width, const char *label, int color, bool focused);

#endif
