#include "conquest/ui.h"
#include "conquest/game_map.h"
#include <string.h>
void state_init(UIState *s){memset(s,0,sizeof(*s));s->px=32;s->py=16;s->selected_answer=-1;strcpy(s->notice,"Chào mừng đến chiến trường! Di chuyển bằng WASD hoặc phím mũi tên.");}
int current_location(const UIState *s){return gm_site_near(s->px,s->py,NULL);}   /* cùng quy tắc vùng tương tác với server */
