#include "conquest/ui.h"
#include <string.h>
void state_init(UIState *s){memset(s,0,sizeof(*s));s->px=32;s->py=16;s->selected_answer=-1;strcpy(s->notice,"Chào mừng đến chiến trường! Di chuyển bằng WASD hoặc phím mũi tên.");}
int current_location(const UIState *s){for(int i=0;i<LOCATIONS;i++)if(locations[i].x==s->px&&locations[i].y==s->py)return i;return -1;}
