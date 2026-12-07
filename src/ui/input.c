#include "conquest/ui.h"
#include <ctype.h>
#include <string.h>
void handle_input(UIState *s,wint_t key){
 if(s->chat_open){if(key==27){s->chat_open=false;s->chat_len=0;s->chat[0]=0;strcpy(s->notice,"Chat closed.");}else if(key==L'\n'||key==KEY_ENTER){if(s->chat_len){strncpy(s->notice,s->chat,sizeof(s->notice)-1);s->notice[sizeof(s->notice)-1]=0;}s->chat_open=false;s->chat_len=0;s->chat[0]=0;}else if(key==KEY_BACKSPACE||key==127||key==8){if(s->chat_len)s->chat[--s->chat_len]=0;}else if(key>=32&&key<127&&s->chat_len<sizeof(s->chat)-1){s->chat[s->chat_len++]=(char)key;s->chat[s->chat_len]=0;}return;}
 if(key==27){s->bag_open=false;s->quiz_open=false;s->shop_open=false;return;}if(key==L'b'||key==L'B'){s->bag_open=!s->bag_open;return;}if(key==L'\n'||key==KEY_ENTER){s->chat_open=true;return;}
 if(key==L'f'||key==L'F'){int i=current_location(s);if(i>=0&&locations[i].type==LOC_CASTLE)s->shop_open=!s->shop_open;return;}
 int dx=0,dy=0;if(key==KEY_LEFT||key==L'a'||key==L'A')dx=-1;else if(key==KEY_RIGHT||key==L'd'||key==L'D')dx=1;else if(key==KEY_UP||key==L'w'||key==L'W')dy=-1;else if(key==KEY_DOWN||key==L's')dy=1;
 if(dx||dy){int nx=s->px+dx,ny=s->py+dy;if(nx>=2&&nx<=62&&ny>=3&&ny<=29){s->px=nx;s->py=ny;int i=current_location(s);if(i>=0)snprintf(s->notice,sizeof(s->notice),"Arrived at %s. Press Q to open its question.",locations[i].name);}}
 else if(key==L'q'||key==L'Q'){int i=current_location(s);if(i>=0&&locations[i].type==LOC_MINE){s->quiz_open=!s->quiz_open;strcpy(s->notice,"Mock quiz: choose an answer with 1, 2, or 3.");}}
 else if(key==L's'){/* movement key; handled above */}
 else if(key>=L'1'&&key<=L'3'&&s->quiz_open){s->selected_answer=(int)(key-L'1');strcpy(s->notice,"Answer selected (mock data only).");}
}
