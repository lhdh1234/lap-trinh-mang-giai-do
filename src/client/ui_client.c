/* CONQUEST real client: Terminal UI wired to the server through the client model (Phase 3).
 *
 * Layers: this file = screens + keyboard only. Everything the player sees about accounts, rooms, teams and the
 * match comes from `Client` (client_model.c), which mirrors server messages; nothing here decides a rule.
 * The loop never blocks on the network: it polls stdin and the socket together (50 ms slices), every request has a
 * deadline, and a closed connection simply returns to the Main Menu with a message.
 *
 * `make ui-demo` is the separate mock-only build (src/ui/main.c); this program is `make client` (build/cq_client). */
#include "conquest/client_model.h"
#include "conquest/game_map.h"
#include "conquest/graphics.h"
#include "conquest/net_config.h"
#include "conquest/netutil.h"
#include "conquest/sixel.h"
#include "conquest/ui.h"
#include <errno.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQ_TIMEOUT_MS 10000     /* connect + reply budget for one user action */
#define KEEPALIVE_MS   15000     /* server idle timeout is 60 s */

typedef enum { S_MENU, S_LOBBY, S_CREATE, S_ROOM, S_TEAMS, S_HELP, S_BATTLE } Screen;
typedef enum { A_NONE, A_JOIN, A_CMD } Action;
enum { N_INFO, N_OK, N_ERR };

typedef struct {
    Client cl;
    bool have_cl;
    const char *host;
    uint16_t port;
    Screen scr;
    int menu_sel, lobby_sel, team_sel, field;
    char user[LB_USER_MAX + 1], room_name[LB_ROOM_NAME_MAX + 1];       /* user = nickname; được giữ lại khi quay về Main Menu */
    Action pending;                  /* an action is waiting for the connection and/or the server's reply */
    uint32_t req;                    /* request id awaited (0 = not sent yet) */
    int64_t deadline;
    char busy[48];
    char notice[200];
    int notice_kind;
    unsigned seen_events;
    UIState bs;                      /* Battlefield state: everything shown comes from the server (see game_update) */
    UIGame ug;                       /* server data in drawable form, rebuilt every frame from the client model */
    uint32_t move_req, game_req;     /* requests awaiting a reply (one move or one quiz request at a time) */
    int64_t move_deadline, game_deadline;
    int move_tx, move_ty;            /* ô đích của MOVE_REQUEST đang chờ */
    int64_t move_sent_ms, move_ok_ms;/* lúc gửi / lúc được chấp nhận gần nhất (tôn trọng cooldown của server) */
    int queued_dx, queued_dy;        /* hướng mới nhất nhấn trong lúc chờ phản hồi (giữ phím không mất bước, không dồn bước cũ) */
    char dbg_move[24], dbg_act[40];  /* kết quả MOVE/INTERACT gần nhất cho --debug */
    int last_site;                   /* site the player stood on at the previous frame (-1 = none) */
    unsigned seen_log, seen_chat, seen_castle;
    uint32_t chat_req;               /* yêu cầu chat đang chờ phản hồi */
    bool finish_noted;
    bool running;
} App;

static volatile sig_atomic_t g_stop;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

static void note(App *a, int kind, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void note(App *a, int kind, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->notice, sizeof(a->notice), fmt, ap);
    va_end(ap);
    a->notice_kind = kind;
}

static bool busy(const App *a) { return a->pending != A_NONE; }

/* ---------- connection management ---------- */
static void drop_connection(App *a, bool say_bye) {
    if (a->have_cl) { cl_close(&a->cl, say_bye); a->have_cl = false; }
    a->pending = A_NONE;
    a->req = 0;
}

static void go(App *a, Screen s) {
    if (a->scr == S_BATTLE && s != S_BATTLE) { ui_reset_graphics(); clear(); }
    a->scr = s;
    a->field = 0;
}

static bool ensure_connected(App *a) {
    if (a->have_cl && !a->cl.closed) return true;
    drop_connection(a, false);
    memset(&a->cl, 0, sizeof(a->cl));
    if (cl_connect(&a->cl, a->host, a->port, "cq-terminal", REQ_TIMEOUT_MS) != 0) {
        note(a, N_ERR, "Cannot reach %s:%u (%s)", a->host, a->port, strerror(errno));
        return false;
    }
    a->have_cl = true;
    return true;
}

static void start_action(App *a, Action act, const char *label) {
    if (!ensure_connected(a)) return;
    a->pending = act;
    a->req = 0;
    a->deadline = cq_now_ms() + REQ_TIMEOUT_MS;
    snprintf(a->busy, sizeof(a->busy), "%s", a->cl.connected ? label : "Connecting to the server...");
    a->notice[0] = 0;
}

/* Sends a room/lobby command through the already open connection and waits for its reply. */
static void send_cmd(App *a, uint32_t req, const char *label) {
    if (!req) { note(a, N_ERR, "Could not send the request."); return; }
    a->pending = A_CMD;
    a->req = req;
    a->deadline = cq_now_ms() + REQ_TIMEOUT_MS;
    snprintf(a->busy, sizeof(a->busy), "%s", label);
    a->notice[0] = 0;
}

/* ---------- reacting to the server ---------- */
static void enter_battle(App *a) {
    const Client *c = &a->cl;
    memset(&a->bs, 0, sizeof(a->bs));
    memset(&a->ug, 0, sizeof(a->ug));
    state_init(&a->bs);
    a->bs.real = true;
    a->bs.game = &a->ug;
    a->move_req = a->game_req = 0;
    a->queued_dx = a->queued_dy = 0;
    snprintf(a->dbg_move, sizeof(a->dbg_move), "-"); snprintf(a->dbg_act, sizeof(a->dbg_act), "-");
    a->ug.sel = -1; a->ug.qty = 1;
    a->last_site = -1;
    a->seen_log = c->event_log_n;
    a->seen_chat = c->chat_n; a->seen_castle = c->castle_n; a->chat_req = 0;
    a->finish_noted = false;
    snprintf(a->bs.hdr_match, sizeof(a->bs.hdr_match), "Match #%u", c->match.match_id);
    snprintf(a->bs.hdr_team, sizeof(a->bs.hdr_team), "Team: %s", lb_team_name(c->match.team));
    snprintf(a->bs.hdr_player, sizeof(a->bs.hdr_player), "%s", c->match.username);
    snprintf(a->bs.notice, sizeof(a->bs.notice), "Trận bắt đầu! Mỏ M1-M6: Q để khai thác. Lâu đài C1-C3: Q để chiếm, F Shop, B Kho. %d người chơi.", c->snap.n);
    ui_reset_graphics();
    clear();
    a->scr = S_BATTLE;
}

static void on_reply(App *a) {
    Client *c = &a->cl;
    Action act = a->pending;
    bool ok = c->reply_type != CQ_ERROR;
    a->pending = A_NONE;
    a->req = 0;
    if (act == A_JOIN) {
        if (!ok) { note(a, N_ERR, "%s", c->error_text); return; }       /* ở lại Main Menu để sửa tên */
        a->lobby_sel = 0;
        go(a, S_LOBBY);
        note(a, N_OK, "Welcome, %s. Pick a room or press C to create one.", c->username);
        cl_list_rooms(c);
    } else if (act == A_CMD && !ok) {
        note(a, N_ERR, "%s", c->error_text);
    }
}

static void net_update(App *a) {
    if (!a->have_cl) return;
    Client *c = &a->cl;
    cl_keepalive(c, KEEPALIVE_MS);
    cl_service(c);                                                        /* tự xin snapshot mới khi phát hiện lệch phiên bản */
    if (c->closed || c->nc.state == NC_CLOSED) {
        const char *why = c->event_text[0] ? c->event_text : c->nc.error[0] ? c->nc.error : "connection closed";
        char msg[200];
        snprintf(msg, sizeof(msg), "Disconnected: %.150s", why);
        drop_connection(a, false);
        go(a, S_MENU);
        note(a, N_ERR, "%s", msg);
        return;
    }
    if (a->pending != A_NONE && a->req == 0 && c->connected) {            /* connection is up: send the queued action */
        if (a->pending == A_JOIN) { a->req = cl_join_guest(c, a->user); snprintf(a->busy, sizeof(a->busy), "Joining the lobby..."); }
        if (!a->req) { a->pending = A_NONE; note(a, N_ERR, "Could not send the request."); }
    }
    if (a->pending != A_NONE && a->req && c->reply_req == a->req) on_reply(a);
    if (a->pending != A_NONE && cq_now_ms() > a->deadline) {
        drop_connection(a, false);
        go(a, S_MENU);
        note(a, N_ERR, "The server did not answer in time.");
        return;
    }
    if (c->event_n != a->seen_events) { a->seen_events = c->event_n; note(a, N_INFO, "%s", c->event_text); }
    if (!c->logged_in) {
        if (a->scr >= S_LOBBY && a->scr != S_HELP && a->scr != S_BATTLE) go(a, S_MENU);
        return;
    }
    if (c->match_started && c->have_bootstrap && c->have_snapshot && a->scr != S_BATTLE) { a->pending = A_NONE; enter_battle(a); return; }
    if (c->in_room && (a->scr == S_LOBBY || a->scr == S_CREATE)) { go(a, S_ROOM); a->team_sel = 0; }
    else if (!c->in_room && (a->scr == S_ROOM || a->scr == S_TEAMS) && !c->match_started) go(a, S_LOBBY);
}

/* ---------- drawing helpers ---------- */
static int team_color(int t) { return t == 1 ? C_RED : t == 2 ? C_BLUE : t == 3 ? C_PURPLE : C_MUTED; }

static void center(int y, int cols, const char *t, int color) {
    int n = (int)strlen(t);
    draw_text(y, (cols - n) / 2 > 0 ? (cols - n) / 2 : 0, t, color);
}

static void frame(const App *a, int rows, int cols, const char *title, int *bx, int *bw, int *by, int *bh) {
    erase();
    draw_box(0, 0, 3, cols, C_CYAN, NULL);
    draw_text(1, 2, "CONQUEST", C_GOLD);
    char info[160];
    snprintf(info, sizeof(info), "%s", a->have_cl && a->cl.logged_in ? a->cl.username : "no nickname yet");
    mvprintw(1, cols / 3, "REAL CLIENT  server %s:%u", a->host, a->port);
    mvprintw(1, cols - 4 - (int)strlen(info) - 9, "Player: %s", info);
    int w = cols > 84 ? 76 : cols - 8, h = rows - 8;
    *bx = (cols - w) / 2; *bw = w; *by = 4; *bh = h;
    draw_box(*by, *bx, h, w, C_GOLD, title);
    /* status line */
    mvhline(rows - 3, 0, ACS_HLINE, cols);
    if (busy(a)) { attron(A_BOLD); draw_text(rows - 2, 2, a->busy, C_GOLD); attroff(A_BOLD); }
    else if (a->notice[0]) draw_text(rows - 2, 2, a->notice, a->notice_kind == N_ERR ? C_RED : a->notice_kind == N_OK ? C_GREEN : C_WHITE);
}

static void footer(int rows, const char *keys) { draw_text(rows - 1, 2, keys, C_MUTED); }

static int utf8_chars(const char *s) { int n = 0; for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++; return n; }

static void draw_field(int y, int x, int w, const char *label, const char *text, bool active) {
    char shown[96];
    snprintf(shown, sizeof(shown), "%s", text);
    draw_text(y, x, label, active ? C_GOLD : C_WHITE);
    mvprintw(y, x + 14, "[%-*.*s]", w, w, shown);
    if (active && (int)strlen(shown) < w) { attron(A_REVERSE); mvaddch(y, x + 15 + (int)strlen(shown), ' '); attroff(A_REVERSE); }
}

/* Ô nhập tên (UTF-8): độ rộng tính theo ký tự, không theo byte. */
static void draw_name_field(int y, int cols, int w, const char *text, bool active) {
    char line[LB_USER_MAX + 80];
    int chars = utf8_chars(text), pad = chars < w ? w - chars : 0;
    snprintf(line, sizeof(line), "Player Name  [%s%*s]", text, pad, "");
    int x = (cols - (14 + w + 2)) / 2;
    if (x < 0) x = 0;
    draw_text(y, x, line, active ? C_GOLD : C_WHITE);
    if (active && chars < w) { attron(A_REVERSE); mvaddch(y, x + 14 + chars, ' '); attroff(A_REVERSE); }
}

/* ---------- screens ---------- */
static const char *CASTLE_ART[] = {
    "        |>>>                      |>>>        ",
    "        |                         |           ",
    "    _  _|_  _    _  _  _  _    _  _|_  _     ",
    "   | |_| |_| |  | |_| |_| || |  | |_| |_| |   ",
    "   |  _     _|__|  _     _  |__|_     _  |   ",
    "   | | |   | |  | | |   | | |  | |   | | |   ",
    "   |_|_|___|_|__|_|_|___|_|_|__|_|___|_|_|   ",
};

static void draw_menu(App *a, int rows, int cols) {
    int bx, bw, by, bh;
    frame(a, rows, cols, " MAIN MENU ", &bx, &bw, &by, &bh);
    for (size_t i = 0; i < sizeof(CASTLE_ART) / sizeof(CASTLE_ART[0]); i++) center(by + 1 + (int)i, cols, CASTLE_ART[i], C_MUTED);
    center(by + 9, cols, "~  CONQUEST: CASTLE ARENA  ~", C_GOLD);
    draw_name_field(by + 11, cols, LB_NAME_MAX_CHARS + 2, a->user, a->menu_sel == 0);
    static const char *items[] = { "", "PLAY GAME", "Game Instructions", "Quit" };
    for (int i = 1; i < 4; i++) {
        char line[48];
        snprintf(line, sizeof(line), "%s %s %s", i == a->menu_sel ? ">>" : "  ", items[i], i == a->menu_sel ? "<<" : "  ");
        center(by + 11 + i, cols, line, i == a->menu_sel ? C_GOLD : C_WHITE);
    }
    center(by + bh - 2, cols, "Enter your nickname to join the conquest.", C_MUTED);
    footer(rows, "[Type] Nickname   [Up/Down/Tab] Move   [Enter] Play / Choose   [Esc] Quit");
}

static void draw_lobby(App *a, int rows, int cols) {
    int bx, bw, by, bh;
    frame(a, rows, cols, " LOBBY - ROOMS ", &bx, &bw, &by, &bh);
    const Client *c = &a->cl;
    draw_text(by + 1, bx + 2, "ID    ROOM                              HOST                PLAYERS   STATE", C_GOLD);
    if (c->nrooms == 0) center(by + 4, cols, "No rooms yet. Press C to create one.", C_MUTED);
    if (a->lobby_sel >= c->nrooms) a->lobby_sel = c->nrooms ? c->nrooms - 1 : 0;
    int visible = bh - 4, first = a->lobby_sel >= visible ? a->lobby_sel - visible + 1 : 0;
    for (int i = first; i < c->nrooms && i - first < visible; i++) {
        const LbRoomInfo *r = &c->rooms[i];
        char line[160];
        snprintf(line, sizeof(line), "%-5u %-33.33s %-19.19s %d/%-7d %s", r->id, r->name, r->host, r->players, r->cap,
                 r->state == LB_ROOM_WAITING ? "Waiting" : r->state == LB_ROOM_STARTING ? "Starting" : "In Game");
        int color = r->state == LB_ROOM_WAITING ? C_WHITE : C_MUTED;
        if (i == a->lobby_sel) attron(A_REVERSE);
        draw_text(by + 2 + i - first, bx + 2, line, color);
        if (i == a->lobby_sel) attroff(A_REVERSE);
    }
    footer(rows, "[Up/Down] Select   [Enter] Join   [C] Create room   [R] Refresh   [Esc/L] Leave lobby");
}

static void draw_create(App *a, int rows, int cols) {
    int bx, bw, by, bh;
    frame(a, rows, cols, " CREATE ROOM ", &bx, &bw, &by, &bh);
    center(by + 2, cols, "Name your war room", C_GOLD);
    draw_field(by + 5, bx + 6, 32, "Room name", a->room_name, true);
    char rules[80];
    snprintf(rules, sizeof(rules), "1-%d characters. Up to %d players, %d per team.", LB_ROOM_NAME_MAX, LB_ROOM_CAP, LB_TEAM_SIZE);
    draw_text(by + 8, bx + 6, rules, C_MUTED);
    footer(rows, "[Enter] Create   [Esc] Back");
}

static const LbMember *me_in_room(const Client *c) {
    for (int i = 0; i < c->room.n; i++) if (c->room.m[i].user_id == c->user_id) return &c->room.m[i];
    return NULL;
}

static void draw_room(App *a, int rows, int cols) {
    int bx, bw, by, bh;
    const Client *c = &a->cl;
    char title[96];
    snprintf(title, sizeof(title), " WAITING ROOM #%u - %.32s ", c->room.id, c->room.name);
    frame(a, rows, cols, title, &bx, &bw, &by, &bh);
    bool host = c->room.host_user == c->user_id;
    draw_text(by + 1, bx + 2, "PLAYER                 TEAM            READY", C_GOLD);
    for (int i = 0; i < c->room.n; i++) {
        const LbMember *m = &c->room.m[i];
        char line[100];
        snprintf(line, sizeof(line), "%c %-20.20s %-15s %s", m->user_id == c->room.host_user ? '*' : ' ', m->name, lb_team_name(m->team),
                 m->ready ? "[X] Ready" : "[ ] Not ready");
        draw_text(by + 2 + i, bx + 2, line, m->user_id == c->user_id ? C_GOLD : team_color(m->team));
    }
    int y = by + 3 + LB_ROOM_CAP;
    char info[120];
    snprintf(info, sizeof(info), "%d/%d players. * = host%s", c->room.n, c->room.cap, host ? " (you)" : "");
    draw_text(y, bx + 2, info, C_WHITE);
    if (host) draw_text(y + 1, bx + 2, "Start needs: 2+ teams, everyone has a team and is Ready (host too).", C_MUTED);
    else draw_text(y + 1, bx + 2, "Only the host can start the match.", C_MUTED);
    if (!strcmp(a->cl.username, "lhdh")) draw_text(y + 2, bx + 2, "[F] Test start: vao tran ngay, khong can du nguoi (server can --dev-user lhdh)", C_MUTED);
    footer(rows, host ? "[T] Team   [R] Ready   [Enter] START MATCH   [L/Esc] Leave" : "[T] Team   [R] Ready/Not ready   [L/Esc] Leave room");
}

static void draw_teams(App *a, int rows, int cols) {
    int bx, bw, by, bh;
    const Client *c = &a->cl;
    frame(a, rows, cols, " TEAM SELECTION ", &bx, &bw, &by, &bh);
    const LbMember *me = me_in_room(c);
    for (int t = 1; t <= LB_TEAMS; t++) {
        int n = 0;
        char members[120] = "";
        for (int i = 0; i < c->room.n; i++) if (c->room.m[i].team == t) {
            n++;
            size_t l = strlen(members);
            snprintf(members + l, sizeof(members) - l, "%s%s", l ? ", " : "", c->room.m[i].name);
        }
        char line[200];
        snprintf(line, sizeof(line), "%s [%d] %-12s %d/%d  %s", t - 1 == a->team_sel ? ">" : " ", t, lb_team_name(t), n, LB_TEAM_SIZE, members);
        if (t - 1 == a->team_sel) attron(A_REVERSE);
        draw_text(by + 2 + (t - 1) * 2, bx + 2, line, team_color(t));
        if (t - 1 == a->team_sel) attroff(A_REVERSE);
    }
    char mine[80];
    snprintf(mine, sizeof(mine), "Your team: %s%s", me ? lb_team_name(me->team) : "?", me && me->ready ? " (Ready)" : "");
    draw_text(by + 10, bx + 2, mine, C_GOLD);
    draw_text(by + 11, bx + 2, "Changing team clears your Ready. A full team (3) cannot be joined.", C_MUTED);
    footer(rows, "[1-3] Join team   [Up/Down+Enter] Join   [0/X] Leave team   [Esc] Back");
}

static void draw_help(App *a, int rows, int cols) {
    int bx, bw, by, bh;
    frame(a, rows, cols, " GAME INSTRUCTIONS ", &bx, &bw, &by, &bh);
    static const char *lines[] = {
        "1. Type a nickname (3-20 letters) on the Main Menu and press Enter.",
        "2. In the Lobby create a room (C) or join one from the list (Enter).",
        "3. In the Waiting Room press T to choose a team (3 players per team).",
        "4. Press R when you are ready. Only the host can start the match,",
        "   and only when 2+ teams are filled and everybody is Ready.",
        "5. When the host starts, the whole room moves into one match and the",
        "   Battlefield opens with your name, team and match number.",
        "",
        "Battlefield (Phase 4): WASD/arrows move, stand on a mine M1-M6,",
        "   Q then 1/2/3 = wood/stone/iron question, answer A-D. Esc leaves.",
        "   Shop, bag, chat and castles arrive in later phases.",
        "",
        "Guest session: your nickname is not an account and is not verified; the",
        "   network is not encrypted. Use it on a trusted LAN. Enter opens team chat.",
    };
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]) && (int)i < bh - 3; i++) draw_text(by + 2 + (int)i, bx + 3, lines[i], C_WHITE);
    footer(rows, "[Esc] Back");
}

static void render(App *a) {
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    ui_init_colors();
    if (rows < 24 || cols < 80) { erase(); center(rows / 2, cols, "Terminal too small. Resize to at least 80x24.", C_GOLD); refresh(); return; }
    switch (a->scr) {
    case S_MENU: draw_menu(a, rows, cols); break;
    case S_LOBBY: draw_lobby(a, rows, cols); break;
    case S_CREATE: draw_create(a, rows, cols); break;
    case S_ROOM: draw_room(a, rows, cols); break;
    case S_TEAMS: draw_teams(a, rows, cols); break;
    case S_HELP: draw_help(a, rows, cols); break;
    default: break;
    }
    refresh();
}

/* ---------- keyboard ---------- */
static bool is_back(wint_t k) { return k == 27; }
static bool is_enter(wint_t k) { return k == L'\n' || k == L'\r' || k == KEY_ENTER; }

/* Edits `buf` in place. `filter` limits the accepted characters (NULL = any printable ASCII). */
static void edit_text(char *buf, size_t cap, wint_t k, bool username_chars) {
    size_t n = strlen(buf);
    if (k == KEY_BACKSPACE || k == 127 || k == 8) { if (n) buf[n - 1] = 0; return; }
    if (k < 32 || k > 126 || n + 1 >= cap) return;
    if (username_chars && !((k >= '0' && k <= '9') || (k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') || k == '_')) return;
    buf[n] = (char)k;
    buf[n + 1] = 0;
}

/* Thêm một ký tự (UTF-8) vào tên: tối đa LB_NAME_MAX_CHARS ký tự, chỉ BMP. Server vẫn kiểm tra lại toàn bộ. */
static void edit_name(char *buf, size_t cap, wint_t k) {
    size_t n = strlen(buf);
    if (k == KEY_BACKSPACE || k == 127 || k == 8) {
        while (n > 0) { unsigned char ch = (unsigned char)buf[--n]; buf[n] = 0; if ((ch & 0xC0) != 0x80) break; }
        return;
    }
    if (k < 32 || k == 127 || (k >= 0x80 && k <= 0x9F) || k > 0xFFFF || (k >= KEY_MIN && k <= KEY_MAX)) return;
    if (utf8_chars(buf) >= LB_NAME_MAX_CHARS) return;
    char u[4];
    int m = k < 0x80 ? (u[0] = (char)k, 1) : k < 0x800 ? (u[0] = (char)(0xC0 | k >> 6), u[1] = (char)(0x80 | (k & 0x3F)), 2)
          : (u[0] = (char)(0xE0 | k >> 12), u[1] = (char)(0x80 | (k >> 6 & 0x3F)), u[2] = (char)(0x80 | (k & 0x3F)), 3);
    if (n + (size_t)m >= cap) return;
    memcpy(buf + n, u, (size_t)m);
    buf[n + (size_t)m] = 0;
}

static void play(App *a) {
    char name[LB_USER_MAX + 1];
    if (!lb_normalize_name(a->user, strlen(a->user), name)) {
        note(a, N_ERR, "Nickname must be %d-%d letters, digits, space, _ or -.", LB_NAME_MIN_CHARS, LB_NAME_MAX_CHARS);
        a->menu_sel = 0;
        return;
    }
    snprintf(a->user, sizeof(a->user), "%s", name);
    start_action(a, A_JOIN, "Joining the lobby...");
}

static void key_menu(App *a, wint_t k) {
    if (k == KEY_UP) a->menu_sel = (a->menu_sel + 3) % 4;
    else if (k == KEY_DOWN || k == L'\t') a->menu_sel = (a->menu_sel + 1) % 4;
    else if (is_back(k)) a->running = false;
    else if (a->menu_sel == 0) { if (is_enter(k)) play(a); else edit_name(a->user, sizeof(a->user), k); }   /* trong ô tên mọi phím là chữ (w/s không điều hướng) */
    else if (k == L'w') a->menu_sel = (a->menu_sel + 3) % 4;
    else if (k == L's') a->menu_sel = (a->menu_sel + 1) % 4;
    else if (is_enter(k)) {
        a->notice[0] = 0;
        switch (a->menu_sel) {
        case 1: play(a); break;
        case 2: go(a, S_HELP); break;
        default: a->running = false;
        }
    }
}

static void key_lobby(App *a, wint_t k) {
    Client *c = &a->cl;
    if (k == KEY_UP || k == L'w') { if (a->lobby_sel > 0) a->lobby_sel--; }
    else if (k == KEY_DOWN || k == L's') { if (a->lobby_sel + 1 < c->nrooms) a->lobby_sel++; }
    else if (k == L'c' || k == L'C') { a->room_name[0] = 0; go(a, S_CREATE); a->notice[0] = 0; }
    else if (k == L'r' || k == L'R') send_cmd(a, cl_list_rooms(c), "Refreshing...");
    else if (k == L'l' || k == L'L' || is_back(k)) send_cmd(a, cl_guest_leave(c), "Leaving the lobby...");
    else if (is_enter(k) && c->nrooms > 0) send_cmd(a, cl_join_room(c, c->rooms[a->lobby_sel].id), "Joining room...");
}

static void key_create(App *a, wint_t k) {
    if (is_back(k)) { go(a, S_LOBBY); return; }
    if (is_enter(k)) {
        if (!lb_valid_room_name(a->room_name, strlen(a->room_name))) { note(a, N_ERR, "Room name must be 1-%d visible characters.", LB_ROOM_NAME_MAX); return; }
        send_cmd(a, cl_create_room(&a->cl, a->room_name), "Creating room...");
        return;
    }
    edit_text(a->room_name, sizeof(a->room_name), k, false);
}

static void key_room(App *a, wint_t k) {
    Client *c = &a->cl;
    if (k == L't' || k == L'T') { go(a, S_TEAMS); const LbMember *me = me_in_room(c); a->team_sel = me && me->team ? me->team - 1 : 0; }
    else if (k == L'r' || k == L'R') { const LbMember *me = me_in_room(c); send_cmd(a, cl_ready(c, !(me && me->ready)), "Updating ready state..."); }
    else if (k == L'l' || k == L'L' || is_back(k)) send_cmd(a, cl_leave_room(c), "Leaving room...");
    else if ((k == L'f' || k == L'F') && !strcmp(c->username, "lhdh")) send_cmd(a, cl_start_match_test(c), "Starting test match...");
    else if (is_enter(k) || k == L'g' || k == L'G') {
        if (c->room.host_user != c->user_id) note(a, N_ERR, "Only the host can start the match.");
        else send_cmd(a, cl_start_match(c), "Starting match...");
    }
}

static void key_teams(App *a, wint_t k) {
    Client *c = &a->cl;
    if (is_back(k)) { go(a, S_ROOM); return; }
    if (k >= L'1' && k <= L'0' + LB_TEAMS) send_cmd(a, cl_join_team(c, (int)(k - L'0')), "Joining team...");
    else if (k == L'0' || k == L'x' || k == L'X') send_cmd(a, cl_leave_team(c), "Leaving team...");
    else if (k == KEY_UP || k == L'w') a->team_sel = (a->team_sel + LB_TEAMS - 1) % LB_TEAMS;
    else if (k == KEY_DOWN || k == L's') a->team_sel = (a->team_sel + 1) % LB_TEAMS;
    else if (is_enter(k)) send_cmd(a, cl_join_team(c, a->team_sel + 1), "Joining team...");
}

/* ---------- Battlefield (Phase 4): keys send requests; the picture only changes when the SERVER says so ---------- */
static const char *err_vi(int code, const char *fallback) {
    switch (code) {
    case CQ_E_GAME_OVER: return "Trận đấu đã kết thúc.";
    case CQ_E_BAD_MOVE: return "Không thể đi tới ô đó.";
    case CQ_E_NO_MINE: return "Hãy đến gần một mỏ hoặc lâu đài để tương tác.";
    case CQ_E_NO_QUIZ: return "Câu đố không còn hiệu lực. Nhấn Q để mở câu mới.";
    case CQ_E_HAVE_RIGHT: return "Đội bạn đã có quyền khai thác tài nguyên này ở mỏ này.";
    case CQ_E_RIGHT_LIMIT: return "Đội bạn đã đạt giới hạn số quyền khai thác.";
    case CQ_E_BAD_STATE: return "Lệnh này không dùng được lúc này.";
    case CQ_E_INVALID_INPUT: return "Lựa chọn không hợp lệ.";
    case CQ_E_NO_CASTLE: return "Hãy đứng đúng ô của một lâu đài (C1-C3).";
    case CQ_E_OWN_CASTLE: return "Đây là lâu đài của đội bạn.";
    case CQ_E_DEFENDED: return "Lâu đài còn phòng thủ: hãy phá bằng vũ khí trước (T).";
    case CQ_E_NO_DEFENSE: return "Lâu đài không có phòng thủ để phá hoặc phá bỏ.";
    case CQ_E_NO_ITEM: return "Kho của đội không có vật phẩm này.";
    case CQ_E_FUNDS: return "Đội không đủ tài nguyên.";
    case CQ_E_HAS_DEFENSE: return "Lâu đài đã có phòng thủ: phá bỏ (X) trước khi xây cái mới.";
    case CQ_E_NOT_OWNER: return "Chỉ đội đang sở hữu lâu đài mới được xây/phá bỏ phòng thủ.";
    case CQ_E_INV_FULL: return "Kho của đội đã đầy loại vật phẩm này.";
    case CQ_E_RATE_LIMITED: return "Gửi quá nhanh, hãy chờ vài giây.";
    case CQ_E_DUPLICATE: return "Yêu cầu trùng lặp bị bỏ qua.";
    default: return fallback;
    }
}
static const char *res_name(int r) { return r == 0 ? "gỗ" : r == 1 ? "đá" : "sắt"; }

static void bnote(App *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void bnote(App *a, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->bs.notice, sizeof(a->bs.notice), fmt, ap);
    va_end(ap);
}
static void close_popups(App *a) {
    UIState *s = &a->bs;
    s->chat_open = s->bag_open = s->quiz_open = s->shop_open = false;
    a->ug.mode = 0;
    a->game_req = 0;
}

static void game_update(App *a) {
    Client *c = &a->cl;
    UIState *s = &a->bs;
    UIGame *g = &a->ug;
    if (!c->have_snapshot) return;
    int64_t now = cq_now_ms();
    /* 1. replies to the one outstanding move / quiz request */
    if (a->move_req) {
        bool replied = c->reply_req == a->move_req;
        const GpPlayer *me0 = cl_game_player(c, c->user_id);
        bool landed = me0 && me0->x == a->move_tx && me0->y == a->move_ty;
        if (replied && c->reply_type == CQ_ERROR) {
            if (c->error_code != CQ_E_BAD_MOVE) bnote(a, "%s", err_vi(c->error_code, c->error_text));   /* bước bị từ chối (cooldown/ô không kề) im lặng */
            snprintf(a->dbg_move, sizeof(a->dbg_move), "rejected(%d,%d)", a->move_tx, a->move_ty);
            if (!a->queued_dx && !a->queued_dy) {                                /* thử lại đúng hướng đó: cooldown không được làm mất bước hợp lệ */
                a->queued_dx = a->move_tx - (me0 ? me0->x : a->move_tx); a->queued_dy = a->move_ty - (me0 ? me0->y : a->move_ty);
                if (abs(a->queued_dx) + abs(a->queued_dy) != 1) a->queued_dx = a->queued_dy = 0;
            }
            a->move_req = 0;
        } else if (replied && (landed || now - a->move_sent_ms > 300)) {         /* đã nhận MOVE_RESULT + PLAYER_MOVED */
            a->move_ok_ms = now;
            snprintf(a->dbg_move, sizeof(a->dbg_move), "ok(%d,%d)", a->move_tx, a->move_ty);
            a->move_req = 0;
        } else if (now > a->move_deadline) {
            snprintf(a->dbg_move, sizeof(a->dbg_move), "timeout");
            a->move_req = 0;
        }
    }
    if (!a->move_req && (a->queued_dx || a->queued_dy)) {                       /* gửi bước đã xếp hàng, từ vị trí do SERVER xác nhận */
        bool popup = s->chat_open || s->bag_open || s->quiz_open || s->shop_open;
        const GpPlayer *me1 = cl_game_player(c, c->user_id);
        if (!popup && !a->game_req && me1 && c->snap.state == 1 && now - a->move_ok_ms >= GE_MOVE_COOLDOWN_MS + 5) {
            int nx = me1->x + a->queued_dx, ny = me1->y + a->queued_dy;
            a->queued_dx = a->queued_dy = 0;
            if (gm_in_bounds(nx, ny)) {
                a->move_tx = nx; a->move_ty = ny; a->move_sent_ms = now;
                a->move_req = cl_move(c, nx, ny);
                a->move_deadline = now + 3000;
            }
        } else if (popup) a->queued_dx = a->queued_dy = 0;                      /* đang chat/quiz: không bao giờ di chuyển */
    }
    if (a->game_req) {
        if (c->reply_req == a->game_req) {
            if (c->reply_type == CQ_QUIZ_DATA && c->have_quiz) {
                snprintf(a->dbg_act, sizeof(a->dbg_act), "quiz-data");
                s->quiz_open = true;
                g->mode = 2;
                g->quiz_mine = c->quiz.mine;
                g->quiz_res = c->quiz.res;
                snprintf(g->qtext, sizeof(g->qtext), "%s", c->quiz.text);
                for (int i = 0; i < 4; i++) snprintf(g->qopt[i], sizeof(g->qopt[i]), "%s", c->quiz.opt[i]);
            } else if (c->reply_type == CQ_QUIZ_RESULT) {
                const GpQuizResult *r = &c->quiz_result;
                if (r->status == 3) bnote(a, "Đã chiếm %s! Lâu đài thuộc đội bạn: +%d vàng mỗi %d giây.", r->mine >= GM_MINES && r->mine < LOCATIONS ? locations[r->mine].name : "lâu đài", (int)GE_YIELD_GOLD, (int)(GE_TICK_MS / 1000));
                else if (r->mine >= GM_MINES) bnote(a, "Chưa đúng, hoặc lâu đài vừa đổi trạng thái. Câu hỏi đã được thay: nhấn Q để thử lại.");
                else if (r->status == 1) bnote(a, "Đúng! Đội %d được khai thác %s ở M%d: +%d mỗi %d giây.", g->my_team + 1, res_name(r->res), r->mine + 1,
                                          r->res == 0 ? GE_YIELD_WOOD : r->res == 1 ? GE_YIELD_STONE : GE_YIELD_IRON, (int)(GE_TICK_MS / 1000));
                else if (r->status == 2) bnote(a, "Đúng, nhưng đội bạn đã có quyền khai thác %s ở M%d rồi.", res_name(r->res), r->mine + 1);
                else bnote(a, "Chưa đúng. Nhấn Q để thử câu khác (không bị phạt).");
                close_popups(a);
            } else if (c->reply_type == CQ_SHOP_BUY_RESULT || c->reply_type == CQ_DEFENSE_BUILD_RESULT || c->reply_type == CQ_ATTACK_RESULT) {
                /* thông báo do dòng Match Log mới nhất (dựng từ phản hồi của server) hiển thị ở bước 3 */
            } else {
                bnote(a, "%s", err_vi(c->error_code, c->error_text));
                snprintf(a->dbg_act, sizeof(a->dbg_act), "error %d", c->error_code);
                if (s->quiz_open) close_popups(a);                       /* Shop/Kho giữ nguyên để người chơi thử lại */
            }
            a->game_req = 0;
        } else if (now > a->game_deadline) {
            bnote(a, "Server không trả lời kịp. Hãy thử lại.");
            close_popups(a);
            a->game_req = 0;
        }
    }
    if (a->chat_req && c->reply_req == a->chat_req) {
        if (c->reply_type == CQ_ERROR) bnote(a, "Chat: %s", c->error_code == CQ_E_INVALID_INPUT ? "tin nhắn không hợp lệ (rỗng, quá dài hoặc có ký tự điều khiển)." : err_vi(c->error_code, c->error_text));
        a->chat_req = 0;
    }
    /* 2. server data -> drawable form */
    const GpSnapshot *sn = &c->snap;
    g->my_team = c->match.team >= 1 && c->match.team <= LB_TEAMS ? c->match.team - 1 : 0;
    g->state = sn->state;
    g->nplayers = 0;
    unsigned h = 2166136261u;
    for (int i = 0; i < sn->n && g->nplayers < UI_MAX_PLAYERS; i++) {
        const GpPlayer *p = &sn->p[i];
        if (!p->connected) continue;
        int k = g->nplayers++;
        g->p[k].team = p->team >= 1 ? p->team - 1 : 0;
        g->p[k].x = p->x; g->p[k].y = p->y;
        g->p[k].me = p->user_id == c->user_id;
        snprintf(g->p[k].name, sizeof(g->p[k].name), "%s", p->name);
        h = (h ^ (unsigned)(p->x | p->y << 8 | g->p[k].team << 16 | (g->p[k].me ? 1u << 20 : 0))) * 16777619u;
        if (g->p[k].me) { s->px = p->x; s->py = p->y; }
    }
    for (int t = 0; t < LB_TEAMS; t++) {
        for (int r = 0; r < 4; r++) g->res[t][r] = sn->res[t][r];
        g->rights[t] = sn->rights[t];
    }
    gp_rank(sn->res, g->rank);
    for (int k = 0; k < GM_CASTLES; k++) {                                /* trạng thái lâu đài do server báo */
        g->castle[k].owner = sn->castle[k].owner ? sn->castle[k].owner - 1 : -1;
        g->castle[k].item = sn->castle[k].item == GP_NO_ITEM ? -1 : sn->castle[k].item;
        g->castle[k].def = sn->castle[k].def;
        h = (h ^ (unsigned)(g->castle[k].owner + 2 + (g->castle[k].item + 2) * 8 + (int)g->castle[k].def * 64 + k * 977)) * 16777619u;   /* Sixel vẽ lại khi chủ/phòng thủ đổi */
    }
    g->ncat = 0;
    if (c->have_catalog)
        for (int i = 0; i < c->catalog.n && i < UI_ITEMS; i++) {
            const GpItem *it = &c->catalog.it[i];
            snprintf(g->cat[i].name, sizeof(g->cat[i].name), "%s", it->name);
            g->cat[i].kind = it->kind; g->cat[i].power = it->power;
            for (int k = 0; k < 3; k++) g->cat[i].cost[k] = it->cost[k];
            g->ncat++;
        }
    for (int i = 0; i < UI_ITEMS; i++) g->inv[i] = c->have_inventory && i < c->inventory.n ? c->inventory.count[i] : 0;
    if (g->qty < 1) g->qty = 1;
    if (g->sel >= g->ncat) g->sel = -1;
    g->nchat = 0;
    for (int i = c->nchat > 8 ? c->nchat - 8 : 0; i < c->nchat; i++) {
        int k = g->nchat++;
        g->chat[k].team = c->chat[i].team;
        snprintf(g->chat[k].name, sizeof(g->chat[k].name), "%s", c->chat[i].name);
        snprintf(g->chat[k].text, sizeof(g->chat[k].text), "%s", c->chat[i].text);
    }
    if (c->chat_n != a->seen_chat) {                                      /* tin mới khi cửa sổ chat đang đóng: báo ở Match Log */
        a->seen_chat = c->chat_n;
        if (!s->chat_open && c->nchat > 0) bnote(a, "[Chat] %s: %s", c->chat[c->nchat - 1].name, c->chat[c->nchat - 1].text);
    }
    if (c->castle_n != a->seen_castle) {                                  /* lâu đài đổi trạng thái: câu đố đang mở cho lâu đài đó hết hiệu lực */
        a->seen_castle = c->castle_n;
        if (g->mode == 2 && g->quiz_mine >= GM_MINES && c->castle_update.castle == g->quiz_mine - GM_MINES && !a->game_req) {
            close_popups(a);
            bnote(a, "Lâu đài vừa đổi trạng thái: câu đố đã bị hủy. Nhấn Q để kiểm tra lại.");
        }
    }
    g->result_n = 0;
    if (c->have_finished)
        for (int i = 0; i < c->finished.n && i < 3; i++) {
            g->result[i].team = c->finished.r[i].team; g->result[i].castles = c->finished.r[i].castles;
            for (int k = 0; k < 4; k++) g->result[i].res[k] = c->finished.r[i].res[k];
            g->result_n++;
        }
    g->gen = h ^ (unsigned)g->mode * 7919u ^ (unsigned)g->state * 104729u ^ (unsigned)g->result_n * 31337u;
    int64_t left = cl_remaining_ms(c, now) / 1000;
    snprintf(g->clock, sizeof(g->clock), "%02d:%02d:%02d", (int)(left / 3600), (int)(left / 60 % 60), (int)(left % 60));
    /* 3. Match Log line: newest server event, arrival at a site, end of match */
    if (c->event_log_n != a->seen_log) {                                 /* dòng sự kiện mới nhất; sản lượng mỗi tick không đè thông báo */
        a->seen_log = c->event_log_n;
        for (int i = c->nlog - 1; i >= 0; i--) if (!c->log_tick[i]) { bnote(a, "%s", c->log[i]); break; }
    }
    int site = current_location(s);
    if (g_backend.debug) {                                                       /* chẩn đoán: chỉ dựng khi --debug */
        int dd = 0, ns = gm_site_nearest(s->px, s->py, &dd);
        snprintf(s->dbg, sizeof(s->dbg), "backend=%s | player=(%d,%d) | v=%u | nearest=%s | distance=%d | interact=%s | move=%s | act=%s",
                 g_backend.name, s->px, s->py, c->pub, ns >= 0 ? gm_sites[ns].name : "-", dd, site >= 0 ? "yes" : "no", a->dbg_move, a->dbg_act);
    } else s->dbg[0] = 0;
    if (site != a->last_site) {
        a->last_site = site;
        if (site >= 0 && site < GM_MINES) bnote(a, "Đã đến gần %s. Nhấn Q để chọn tài nguyên và mở câu đố.", locations[site].name);
        else if (site >= GM_MINES) {
            const UICastle *cc = &g->castle[site - GM_MINES];
            if (cc->owner == g->my_team) bnote(a, "Đã đến gần %s (lâu đài của đội bạn). [F] Shop  [B] Kho  [E] Xây  [X] Phá bỏ phòng thủ.", locations[site].name);
            else if (cc->def > 0) bnote(a, "Đã đến gần %s: còn phòng thủ DEF %u. Chọn vũ khí trong Kho (B) rồi nhấn T để tấn công.", locations[site].name, cc->def);
            else bnote(a, "Đã đến gần %s: không có phòng thủ. Nhấn Q để trả lời câu đố khó và chiếm lâu đài.", locations[site].name);
        }
    }
    if (c->have_finished && !a->finish_noted) {
        a->finish_noted = true;
        close_popups(a);
        bnote(a, "Trận đấu kết thúc! Hạng 1: %s (vàng %u). Nhấn Esc để rời trận.", teams[c->finished.r[0].team % 3].name, c->finished.r[0].res[3]);
    }
}

static void key_quiz(App *a, wint_t k) {
    Client *c = &a->cl;
    UIGame *g = &a->ug;
    if (a->game_req) return;                                             /* waiting for the server */
    if (g->mode == 1) {
        if (k >= L'1' && k <= L'3') {
            a->game_req = cl_interact(c, (int)(k - L'1'));
            a->game_deadline = cq_now_ms() + 5000;
            if (!a->game_req) bnote(a, "Không gửi được yêu cầu.");
        }
    } else if (g->mode == 2) {
        int choice = (k >= L'a' && k <= L'd') ? (int)(k - L'a') : (k >= L'A' && k <= L'D') ? (int)(k - L'A') : (k >= L'1' && k <= L'4') ? (int)(k - L'1') : -1;
        if (choice < 0) return;
        a->game_req = cl_answer(c, choice);
        a->game_deadline = cq_now_ms() + 5000;
        if (!a->game_req) { bnote(a, "Không gửi được câu trả lời."); close_popups(a); }
    }
}

static void send_game(App *a, uint32_t req) {
    a->game_req = req;
    a->game_deadline = cq_now_ms() + 5000;
    if (!req) bnote(a, "Không gửi được yêu cầu.");
}
/* kind 0: xây phòng thủ đã chọn; kind 1: tấn công bằng vũ khí đã chọn. Server xác thực mọi thứ (vị trí, chủ, kho, DEF). */
static void use_selected(App *a, int kind) {
    UIGame *g = &a->ug;
    if (a->game_req) return;
    if (g->sel < 0 || g->sel >= g->ncat || g->cat[g->sel].kind != kind) {
        bnote(a, kind == 0 ? "Mở Kho (B) và chọn một công trình phòng thủ (1-4) rồi nhấn E." : "Mở Kho (B) và chọn một vũ khí (5-7) rồi nhấn T.");
        return;
    }
    send_game(a, kind == 0 ? cl_build(&a->cl, g->sel) : cl_attack(&a->cl, g->sel));
}
static void key_shop(App *a, wint_t k) {
    UIGame *g = &a->ug;
    if (a->game_req) return;
    if (k == L'+' || k == L'=') { g->qty = g->qty == 1 ? 5 : g->qty == 5 ? 10 : 1; return; }
    if (k >= L'1' && k <= L'7' && (int)(k - L'1') < g->ncat) send_game(a, cl_buy(&a->cl, (int)(k - L'1'), g->qty));
}
static void key_bag(App *a, wint_t k) {
    UIGame *g = &a->ug;
    if (k == L'b' || k == L'B') { close_popups(a); return; }
    if (k >= L'1' && k <= L'7' && (int)(k - L'1') < g->ncat) { g->sel = (int)(k - L'1'); return; }
    if (k == L'\n' || k == L'\r' || k == KEY_ENTER) {                    /* dùng ngay vật phẩm đã chọn theo ngữ cảnh lâu đài */
        if (g->sel >= 0 && g->sel < g->ncat) { int kind = g->cat[g->sel].kind; close_popups(a); use_selected(a, kind == 0 ? 0 : 1); }
    }
}

/* Nhập chat: mọi ký tự đi vào ô nhập (UTF-8); Enter gửi; Esc đóng (xử lý ở key_battle). */
static void key_chat(App *a, wint_t k) {
    UIState *s = &a->bs;
    if (is_enter(k)) {
        if (s->chat_len && !a->chat_req) {
            a->chat_req = cl_chat(&a->cl, s->chat);
            if (!a->chat_req) bnote(a, "Không gửi được tin nhắn.");
            s->chat_len = 0; s->chat[0] = 0;
        }
        return;
    }
    if (k == KEY_BACKSPACE || k == 127 || k == 8) {
        while (s->chat_len > 0) { unsigned char ch = (unsigned char)s->chat[--s->chat_len]; s->chat[s->chat_len] = 0; if ((ch & 0xC0) != 0x80) break; }
        return;
    }
    if (k < 32 || k == 127 || (k >= 0x80 && k <= 0x9F) || k > 0x10FFFF || (k >= KEY_MIN && k <= KEY_MAX)) return;
    char u[5];
    int n = k < 0x80 ? (u[0] = (char)k, 1) : k < 0x800 ? (u[0] = (char)(0xC0 | k >> 6), u[1] = (char)(0x80 | (k & 0x3F)), 2)
          : k < 0x10000 ? (u[0] = (char)(0xE0 | k >> 12), u[1] = (char)(0x80 | (k >> 6 & 0x3F)), u[2] = (char)(0x80 | (k & 0x3F)), 3)
          : (u[0] = (char)(0xF0 | k >> 18), u[1] = (char)(0x80 | (k >> 12 & 0x3F)), u[2] = (char)(0x80 | (k >> 6 & 0x3F)), u[3] = (char)(0x80 | (k & 0x3F)), 4);
    if (s->chat_len + (size_t)n >= sizeof(s->chat)) return;
    memcpy(s->chat + s->chat_len, u, (size_t)n);
    s->chat_len += (size_t)n;
    s->chat[s->chat_len] = 0;
}

static void key_battle(App *a, wint_t k) {
    UIState *s = &a->bs;
    UIGame *g = &a->ug;
    Client *c = &a->cl;
    bool popup = s->chat_open || s->bag_open || s->quiz_open || s->shop_open;
    if (k == 27) {
        if (popup) { close_popups(a); return; }
        drop_connection(a, true);                                        /* leave the match */
        go(a, S_MENU);
        note(a, N_INFO, "You left the match. Your connection was closed.");
        return;
    }
    if (!c->have_snapshot) return;
    if (popup) {
        if (s->quiz_open) key_quiz(a, k);
        else if (s->chat_open) key_chat(a, k);
        else if (s->shop_open) key_shop(a, k);
        else if (s->bag_open) key_bag(a, k);
        return;
    }
    if (c->snap.state != 1) return;                                      /* sau khi kết thúc chỉ còn Esc để rời trận */
    if (k == L'b' || k == L'B') { s->bag_open = true; return; }
    if (k == L'e' || k == L'E') { use_selected(a, 0); return; }
    if (k == L't' || k == L'T') { use_selected(a, 1); return; }
    if (k == L'x' || k == L'X') {
        if (a->game_req) return;
        send_game(a, cl_remove_defense(c));
        return;
    }
    if (k == L'\n' || k == L'\r' || k == KEY_ENTER) { s->chat_open = true; return; }
    if (k == L'f' || k == L'F') {
        int site = current_location(s);
        if (site >= GM_MINES) s->shop_open = true; else bnote(a, "Cửa hàng chỉ mở khi bạn đứng ở một lâu đài (C1-C3).");
        return;
    }
    int dx = 0, dy = 0;
    if (k == KEY_LEFT || k == L'a' || k == L'A') dx = -1;
    else if (k == KEY_RIGHT || k == L'd' || k == L'D') dx = 1;
    else if (k == KEY_UP || k == L'w' || k == L'W') dy = -1;
    else if (k == KEY_DOWN || k == L's' || k == L'S') dy = 1;
    if (dx || dy) {
        const GpPlayer *me = cl_game_player(c, c->user_id);
        if (!me || a->game_req || c->snap.state != 1) return;
        a->queued_dx = dx; a->queued_dy = dy;                            /* hướng mới nhất thắng; game_update gửi khi không còn bước nào đang chờ */
        return;
    }
    if (k == L'q' || k == L'Q') {
        if (c->snap.state != 1) { bnote(a, "Trận đấu đã kết thúc."); return; }
        if (a->move_req) return;
        int site = current_location(s);
        if (site < 0) bnote(a, "Hãy đến gần một mỏ hoặc lâu đài để tương tác.");
        else if (site >= GM_MINES) { if (!a->game_req) send_game(a, cl_interact(c, 0)); }     /* quiz chiếm lâu đài: server kiểm tra vị trí/chủ/phòng thủ */
        else { s->quiz_open = true; g->mode = 1; }
    }
}

static void on_key(App *a, wint_t k) {
    if (k == KEY_RESIZE) { clear(); ui_reset_graphics(); return; }
    if (busy(a) && a->scr != S_BATTLE) return;         /* one request at a time; the deadline frees the UI */
    switch (a->scr) {
    case S_MENU: key_menu(a, k); break;
    case S_LOBBY: key_lobby(a, k); break;
    case S_CREATE: key_create(a, k); break;
    case S_ROOM: key_room(a, k); break;
    case S_TEAMS: key_teams(a, k); break;
    case S_HELP: if (is_back(k) || is_enter(k)) go(a, S_MENU); break;
    case S_BATTLE: key_battle(a, k); break;
    }
}

int main(int argc, char **argv) {
    static App app;
    app.host = "127.0.0.1";
    app.port = CQ_DEFAULT_PORT;
    app.running = true;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--debug")) setenv("CONQUEST_DEBUG", "1", 1);
        else if (!strncmp(argv[i], "--renderer=", 11)) setenv("CONQUEST_RENDERER", argv[i] + 11, 1);
        else if (!strcmp(argv[i], "--host") && i + 1 < argc) app.host = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) app.port = (uint16_t)atoi(argv[++i]);
        else { fprintf(stderr, "usage: %s [--host IPv4] [--port N] [--renderer=auto|sixel|half-block] [--debug]\n", argv[0]); return 2; }
    }
    setlocale(LC_ALL, "");
    GraphicsAssets assets;
    if (!graphics_assets_load(&assets, "assets/sprites")) {
        fputs("Could not load Pixel Art sprites. Run the client from the project root.\n", stderr);
        return EXIT_FAILURE;
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);
    if (backend_detect() != 0) {
        fprintf(stderr, "Sixel was forced (--renderer=sixel) but cannot be used: %s.\nUse --renderer=auto or --renderer=halfblock, or run in a Sixel-capable terminal (Windows Terminal 1.22+).\n", g_backend.detail);
        graphics_assets_free(&assets);
        return 2;
    }
    initscr();
    cbreak(); noecho(); keypad(stdscr, TRUE); set_escdelay(60); nodelay(stdscr, TRUE); curs_set(0);
    graphics_init_colors();
    while (app.running && !g_stop) {
        net_update(&app);
        if (app.scr == S_BATTLE) { game_update(&app); render_ui(&app.bs, &assets); } else render(&app);
        struct pollfd p[2] = { { STDIN_FILENO, POLLIN, 0 }, { -1, 0, 0 } };
        if (app.have_cl && !app.cl.closed && cl_fd(&app.cl) >= 0) { p[1].fd = cl_fd(&app.cl); p[1].events = cl_events(&app.cl); }
        int rc = poll(p, 2, 50);
        if (app.have_cl && !app.cl.closed) cl_pump(&app.cl, rc > 0 ? p[1].revents : 0);
        wint_t key;
        while (get_wch(&key) != ERR) on_key(&app, key);
    }
    drop_connection(&app, true);
    endwin();
    graphics_restore_colors();
    graphics_assets_free(&assets);
    return EXIT_SUCCESS;
}
