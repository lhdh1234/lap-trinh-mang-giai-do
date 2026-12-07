#include "conquest/ui.h"
#include <stdio.h>
#include <string.h>
void draw_text(int y,int x,const char *t,int c){attron(COLOR_PAIR(c));mvaddstr(y,x,t);attroff(COLOR_PAIR(c));}
void draw_box(int y,int x,int h,int w,int color,const char *title){attron(COLOR_PAIR(color));
 mvaddch(y,x,ACS_ULCORNER);mvaddch(y,x+w-1,ACS_URCORNER);mvaddch(y+h-1,x,ACS_LLCORNER);mvaddch(y+h-1,x+w-1,ACS_LRCORNER);
 for(int i=1;i<w-1;i++){mvaddch(y,x+i,ACS_HLINE);mvaddch(y+h-1,x+i,ACS_HLINE);}for(int i=1;i<h-1;i++){mvaddch(y+i,x,ACS_VLINE);mvaddch(y+i,x+w-1,ACS_VLINE);}
 if(title&&*title){attron(A_BOLD);mvaddnstr(y,x+2,title,w-4);attroff(A_BOLD);}attroff(COLOR_PAIR(color));}
void draw_site_label(int y,int cx,int left,int width,const char *label,int color,bool focused){char badge[16];snprintf(badge,sizeof(badge),"[ %s ]",label);int w=(int)strlen(badge),x=cx-w/2;if(x<left)x=left;if(x+w>left+width)x=left+width-w;if(y<1||x<0||width<w)return;if(focused)attron(A_BOLD);attron(COLOR_PAIR(color));mvaddnstr(y,x,badge,w);attroff(COLOR_PAIR(color));if(focused)attroff(A_BOLD);}
