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
typedef struct {
    int px, py, log_offset; bool chat_open, bag_open; char chat[160]; size_t chat_len;
    int selected_answer; bool quiz_open, shop_open; char notice[128];
} UIState;

extern const Location locations[LOCATIONS];
extern const Team teams[3];
void state_init(UIState *s);
int current_location(const UIState *s);
void render_ui(const UIState *s, const GraphicsAssets *assets);
void handle_input(UIState *s, wint_t key);
void draw_box(int y, int x, int h, int w, int color, const char *title);
void draw_text(int y, int x, const char *text, int color);
int owner_team(const char *owner); /* 0 red, 1 blue, 2 purple, 3 neutral */
void draw_site_label(int y, int center_x, int clip_left, int clip_width, const char *label, int color, bool focused);

#endif
