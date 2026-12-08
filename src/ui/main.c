#include "conquest/ui.h"
#include "conquest/graphics.h"
#include "conquest/sixel.h"
#include <locale.h>
#include <string.h>
#include <stdio.h>
#include <signal.h>
#include <stdlib.h>
static volatile sig_atomic_t stop_requested;
static void on_signal(int sig){(void)sig;stop_requested=1;}
int main(int argc,char **argv){
    for(int i=1;i<argc;i++)if(!strcmp(argv[i],"--debug"))setenv("CONQUEST_DEBUG","1",1);
    for(int i=1;i<argc;i++)if(!strncmp(argv[i],"--renderer=",11))setenv("CONQUEST_RENDERER",argv[i]+11,1);
    setlocale(LC_ALL, "");
    GraphicsAssets assets;
    if (!graphics_assets_load(&assets, "assets/sprites")) {
        fputs("Could not load Pixel Art sprites. Run ui_demo from the project root.\n", stderr);
        return EXIT_FAILURE;
    }
    signal(SIGINT,on_signal);signal(SIGTERM,on_signal);
    if(backend_detect()!=0){fprintf(stderr,"Sixel was forced (--renderer=sixel) but cannot be used: %s.\n",g_backend.detail);graphics_assets_free(&assets);return 2;}
    /* before ncurses: needs raw stdin for the terminal replies */
    initscr();
    cbreak(); noecho(); keypad(stdscr, TRUE); set_escdelay(60); nodelay(stdscr, TRUE); curs_set(0);
    graphics_init_colors();
    UIState state; state_init(&state); bool running=true;
    while(running&&!stop_requested){
        render_ui(&state, &assets);
        wint_t key; int rc=get_wch(&key);
        if(rc==ERR){napms(40);continue;}
        /* Handle every queued key before the next frame so held keys do not each trigger an image upload. */
        do{
            if(key==27&&!state.chat_open&&!state.bag_open&&!state.quiz_open&&!state.shop_open){running=false;break;}
            handle_input(&state,key);
        }while(get_wch(&key)!=ERR);
    }
    endwin(); graphics_restore_colors(); graphics_assets_free(&assets); return EXIT_SUCCESS;
}
