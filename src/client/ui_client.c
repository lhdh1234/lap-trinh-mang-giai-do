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

typedef enum { S_MENU, S_LOGIN, S_REGISTER, S_LOBBY, S_CREATE, S_ROOM, S_TEAMS, S_HELP, S_BATTLE } Screen;
typedef enum { A_NONE, A_LOGIN, A_REGISTER, A_CMD } Action;
enum { N_INFO, N_OK, N_ERR };

typedef struct {
    Client cl;
    bool have_cl;
    const char *host;
    uint16_t port;
    Screen scr;
    int menu_sel, lobby_sel, team_sel, field;
    char user[LB_USER_MAX + 1], pass[LB_PASS_MAX + 1], room_name[LB_ROOM_NAME_MAX + 1];
    Action pending;                  /* an action is waiting for the connection and/or the server's reply */
    bool register_then_login;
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
    int last_site;                   /* site the player stood on at the previous frame (-1 = none) */
    unsigned seen_log;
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
    a->last_site = -1;
    a->seen_log = c->log_n;
    a->finish_noted = false;
    snprintf(a->bs.hdr_match, sizeof(a->bs.hdr_match), "Match #%u", c->match.match_id);
    snprintf(a->bs.hdr_team, sizeof(a->bs.hdr_team), "Team: %s", lb_team_name(c->match.team));
    snprintf(a->bs.hdr_player, sizeof(a->bs.hdr_player), "%s", c->match.username);
    snprintf(a->bs.notice, sizeof(a->bs.notice), "Trận bắt đầu! Đi tới mỏ M1-M6 rồi nhấn Q để khai thác. Trong trận: %d người chơi.", c->snap.n);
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
    if (act == A_REGISTER) {
        if (!ok) { note(a, N_ERR, "%s", c->error_text); return; }
        if (a->register_then_login) { start_action(a, A_LOGIN, "Account created. Logging in..."); return; }
    } else if (act == A_LOGIN) {
        if (!ok) { note(a, N_ERR, "%s", c->error_text); return; }
        memset(a->pass, 0, sizeof(a->pass));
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
    if (c->closed || c->nc.state == NC_CLOSED) {
        const char *why = c->event_text[0] ? c->event_text : c->nc.error[0] ? c->nc.error : "connection closed";
        char msg[200];
        snprintf(msg, sizeof(msg), "Disconnected: %.150s", why);
        drop_connection(a, false);
        memset(a->pass, 0, sizeof(a->pass));
        go(a, S_MENU);
        note(a, N_ERR, "%s", msg);
        return;
    }
    if (a->pending != A_NONE && a->req == 0 && c->connected) {            /* connection is up: send the queued action */
        if (a->pending == A_LOGIN) { a->req = cl_login(c, a->user, a->pass); snprintf(a->busy, sizeof(a->busy), "Logging in..."); }
        else if (a->pending == A_REGISTER) { a->req = cl_register(c, a->user, a->pass); snprintf(a->busy, sizeof(a->busy), "Creating account..."); }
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
    snprintf(info, sizeof(info), "%s", a->have_cl && a->cl.logged_in ? a->cl.username : "not logged in");
    mvprintw(1, cols / 3, "REAL CLIENT  server %s:%u", a->host, a->port);
    mvprintw(1, cols - 4 - (int)strlen(info) - 6, "User: %s", info);
    int w = cols > 84 ? 76 : cols - 8, h = rows - 8;
    *bx = (cols - w) / 2; *bw = w; *by = 4; *bh = h;
    draw_box(*by, *bx, h, w, C_GOLD, title);
    /* status line */
    mvhline(rows - 3, 0, ACS_HLINE, cols);
    if (busy(a)) { attron(A_BOLD); draw_text(rows - 2, 2, a->busy, C_GOLD); attroff(A_BOLD); }
    else if (a->notice[0]) draw_text(rows - 2, 2, a->notice, a->notice_kind == N_ERR ? C_RED : a->notice_kind == N_OK ? C_GREEN : C_WHITE);
}

static void footer(int rows, const char *keys) { draw_text(rows - 1, 2, keys, C_MUTED); }

static void masked(char *out, size_t cap, const char *s) {
    size_t n = strlen(s);
    if (n >= cap) n = cap - 1;
    memset(out, '*', n);
    out[n] = 0;
}

static void draw_field(int y, int x, int w, const char *label, const char *text, bool is_pass, bool active) {
    char shown[96];
    if (is_pass) masked(shown, sizeof(shown), text); else snprintf(shown, sizeof(shown), "%s", text);
    draw_text(y, x, label, active ? C_GOLD : C_WHITE);
    mvprintw(y, x + 14, "[%-*.*s]", w, w, shown);
    if (active && (int)strlen(shown) < w) { attron(A_REVERSE); mvaddch(y, x + 15 + (int)strlen(shown), ' '); attroff(A_REVERSE); }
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
    static const char *items[] = { "Login", "Register", "Game Instructions", "Quit" };
    for (int i = 0; i < 4; i++) {
        char line[48];
        snprintf(line, sizeof(line), "%s %s %s", i == a->menu_sel ? ">>" : "  ", items[i], i == a->menu_sel ? "<<" : "  ");
        center(by + 11 + i, cols, line, i == a->menu_sel ? C_GOLD : C_WHITE);
    }
    center(by + bh - 2, cols, "No TLS yet: use test accounts on localhost/LAN only.", C_MUTED);
    footer(rows, "[Up/Down] Select   [Enter] Choose   [Esc] Quit");
}

static void draw_auth(App *a, int rows, int cols, bool reg) {
    int bx, bw, by, bh;
    frame(a, rows, cols, reg ? " REGISTER " : " LOGIN ", &bx, &bw, &by, &bh);
    int x = bx + 6;
    center(by + 2, cols, reg ? "Found a new account" : "Enter the keep", C_GOLD);
    draw_field(by + 5, x, 24, "Username", a->user, false, a->field == 0);
    draw_field(by + 7, x, 24, "Password", a->pass, true, a->field == 1);
    char rules[120];
    snprintf(rules, sizeof(rules), "Username %d-%d letters/digits/_ ; password %d-%d characters (hidden).", LB_USER_MIN, LB_USER_MAX, LB_PASS_MIN, LB_PASS_MAX);
    draw_text(by + 10, x, rules, C_MUTED);
    if (reg) draw_text(by + 11, x, "After registering you are logged in automatically.", C_MUTED);
    footer(rows, "[Tab/Up/Down] Next field   [Enter] Submit   [Esc] Back");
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
    footer(rows, "[Up/Down] Select   [Enter] Join   [C] Create room   [R] Refresh   [Esc/L] Log out");
}

static void draw_create(App *a, int rows, int cols) {
    int bx, bw, by, bh;
    frame(a, rows, cols, " CREATE ROOM ", &bx, &bw, &by, &bh);
    center(by + 2, cols, "Name your war room", C_GOLD);
    draw_field(by + 5, bx + 6, 32, "Room name", a->room_name, false, true);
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
    footer(rows, host ? "[T] Team   [R] Ready/Not ready   [Enter] START MATCH   [L/Esc] Leave room" : "[T] Team   [R] Ready/Not ready   [L/Esc] Leave room");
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
        "1. Register an account, then log in.",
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
        "Security note: there is no TLS yet. Do not use real passwords.",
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
    case S_LOGIN: draw_auth(a, rows, cols, false); break;
    case S_REGISTER: draw_auth(a, rows, cols, true); break;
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

static void key_menu(App *a, wint_t k) {
    if (k == KEY_UP || k == L'w') a->menu_sel = (a->menu_sel + 3) % 4;
    else if (k == KEY_DOWN || k == L's') a->menu_sel = (a->menu_sel + 1) % 4;
    else if (is_back(k)) a->running = false;
    else if (is_enter(k)) {
        a->notice[0] = 0;
        switch (a->menu_sel) {
        case 0: go(a, S_LOGIN); break;
        case 1: go(a, S_REGISTER); break;
        case 2: go(a, S_HELP); break;
        default: a->running = false;
        }
    }
}

static void key_auth(App *a, wint_t k, bool reg) {
    if (is_back(k)) { memset(a->pass, 0, sizeof(a->pass)); go(a, S_MENU); return; }
    if (k == L'\t' || k == KEY_DOWN || k == KEY_UP) { a->field ^= 1; return; }
    if (is_enter(k)) {
        if (a->field == 0) { a->field = 1; return; }
        if (!lb_valid_username(a->user, strlen(a->user))) { note(a, N_ERR, "Username must be %d-%d letters, digits or _.", LB_USER_MIN, LB_USER_MAX); a->field = 0; return; }
        if (!lb_valid_password(a->pass, strlen(a->pass))) { note(a, N_ERR, "Password must be %d-%d characters.", LB_PASS_MIN, LB_PASS_MAX); return; }
        a->register_then_login = reg;
        if (reg) start_action(a, A_REGISTER, "Creating account..."); else start_action(a, A_LOGIN, "Logging in...");
        return;
    }
    if (a->field == 0) edit_text(a->user, sizeof(a->user), k, true); else edit_text(a->pass, sizeof(a->pass), k, false);
}

static void key_lobby(App *a, wint_t k) {
    Client *c = &a->cl;
    if (k == KEY_UP || k == L'w') { if (a->lobby_sel > 0) a->lobby_sel--; }
    else if (k == KEY_DOWN || k == L's') { if (a->lobby_sel + 1 < c->nrooms) a->lobby_sel++; }
    else if (k == L'c' || k == L'C') { a->room_name[0] = 0; go(a, S_CREATE); a->notice[0] = 0; }
    else if (k == L'r' || k == L'R') send_cmd(a, cl_list_rooms(c), "Refreshing...");
    else if (k == L'l' || k == L'L' || is_back(k)) send_cmd(a, cl_logout(c), "Logging out...");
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
    case CQ_E_NO_MINE: return "Ở đây không có mỏ. Hãy đứng đúng ô của mỏ M1-M6.";
    case CQ_E_NO_QUIZ: return "Câu đố không còn hiệu lực. Nhấn Q để mở câu mới.";
    case CQ_E_HAVE_RIGHT: return "Đội bạn đã có quyền khai thác tài nguyên này ở mỏ này.";
    case CQ_E_RIGHT_LIMIT: return "Đội bạn đã đạt giới hạn số quyền khai thác.";
    case CQ_E_BAD_STATE: return "Lệnh này không dùng được lúc này.";
    case CQ_E_INVALID_INPUT: return "Lựa chọn không hợp lệ.";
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
    if (a->move_req && (c->reply_req == a->move_req || now > a->move_deadline)) {
        if (c->reply_req == a->move_req && c->reply_type == CQ_ERROR && c->error_code != CQ_E_BAD_MOVE)
            bnote(a, "%s", err_vi(c->error_code, c->error_text));            /* a refused step is silent (walls, speed limit) */
        a->move_req = 0;
    }
    if (a->game_req) {
        if (c->reply_req == a->game_req) {
            if (c->reply_type == CQ_QUIZ_DATA && c->have_quiz) {
                g->mode = 2;
                g->quiz_mine = c->quiz.mine;
                g->quiz_res = c->quiz.res;
                snprintf(g->qtext, sizeof(g->qtext), "%s", c->quiz.text);
                for (int i = 0; i < 4; i++) snprintf(g->qopt[i], sizeof(g->qopt[i]), "%s", c->quiz.opt[i]);
            } else if (c->reply_type == CQ_QUIZ_RESULT) {
                const GpQuizResult *r = &c->quiz_result;
                if (r->status == 1) bnote(a, "Đúng! Đội %d được khai thác %s ở M%d: +%d mỗi %d giây.", g->my_team + 1, res_name(r->res), r->mine + 1,
                                          r->res == 0 ? GE_YIELD_WOOD : r->res == 1 ? GE_YIELD_STONE : GE_YIELD_IRON, (int)(GE_TICK_MS / 1000));
                else if (r->status == 2) bnote(a, "Đúng, nhưng đội bạn đã có quyền khai thác %s ở M%d rồi.", res_name(r->res), r->mine + 1);
                else bnote(a, "Chưa đúng. Nhấn Q để thử câu khác (không bị phạt).");
                close_popups(a);
            } else {
                bnote(a, "%s", err_vi(c->error_code, c->error_text));
                close_popups(a);
            }
            a->game_req = 0;
        } else if (now > a->game_deadline) {
            bnote(a, "Server không trả lời kịp. Hãy thử lại.");
            close_popups(a);
            a->game_req = 0;
        }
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
    g->gen = h ^ (unsigned)g->mode * 7919u ^ (unsigned)g->state * 104729u;
    int64_t left = cl_remaining_ms(c, now) / 1000;
    snprintf(g->clock, sizeof(g->clock), "%02d:%02d:%02d", (int)(left / 3600), (int)(left / 60 % 60), (int)(left % 60));
    /* 3. Match Log line: newest server event, arrival at a site, end of match */
    if (c->log_n != a->seen_log) { a->seen_log = c->log_n; if (c->nlog > 0) bnote(a, "%s", c->log[c->nlog - 1]); }
    int site = current_location(s);
    if (site != a->last_site) {
        a->last_site = site;
        if (site >= 0 && site < GM_MINES) bnote(a, "Đã đến %s. Nhấn Q để chọn tài nguyên và mở câu đố.", locations[site].name);
        else if (site >= GM_MINES) bnote(a, "Đã đến %s. Lâu đài chưa triển khai (Phase 5).", locations[site].name);
    }
    if (c->have_finished && !a->finish_noted) {
        a->finish_noted = true;
        close_popups(a);
        bnote(a, "Trận đấu kết thúc! Hạng 1: %s. Nhấn Esc để rời trận.", teams[c->finished.r[0].team % 3].name);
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
        else if ((k == L'b' || k == L'B') && s->bag_open) close_popups(a);
        return;
    }
    if (k == L'b' || k == L'B') { s->bag_open = true; return; }            /* inventory: not implemented, the popup says so */
    if (k == L'\n' || k == L'\r' || k == KEY_ENTER) { s->chat_open = true; return; }
    if (k == L'f' || k == L'F') {
        int site = current_location(s);
        if (site >= GM_MINES) s->shop_open = true; else bnote(a, "Cửa hàng chỉ có ở lâu đài (chưa triển khai, Phase 5).");
        return;
    }
    int dx = 0, dy = 0;
    if (k == KEY_LEFT || k == L'a' || k == L'A') dx = -1;
    else if (k == KEY_RIGHT || k == L'd' || k == L'D') dx = 1;
    else if (k == KEY_UP || k == L'w' || k == L'W') dy = -1;
    else if (k == KEY_DOWN || k == L's' || k == L'S') dy = 1;
    if (dx || dy) {
        const GpPlayer *me = cl_game_player(c, c->user_id);
        if (!me || a->move_req || a->game_req || c->snap.state != 1) return;
        int nx = me->x + dx, ny = me->y + dy;
        if (!gm_in_bounds(nx, ny)) return;                               /* convenience only: the server decides */
        a->move_req = cl_move(c, nx, ny);
        a->move_deadline = cq_now_ms() + 3000;
        return;
    }
    if (k == L'q' || k == L'Q') {
        if (c->snap.state != 1) { bnote(a, "Trận đấu đã kết thúc."); return; }
        if (a->move_req) return;
        int site = current_location(s);
        if (site < 0) bnote(a, "Hãy đứng đúng ô của một mỏ (M1-M6) rồi nhấn Q.");
        else if (site >= GM_MINES) bnote(a, "Lâu đài: chưa triển khai (Phase 5).");
        else { s->quiz_open = true; g->mode = 1; }
    }
}

static void on_key(App *a, wint_t k) {
    if (k == KEY_RESIZE) { clear(); ui_reset_graphics(); return; }
    if (busy(a) && a->scr != S_BATTLE) return;         /* one request at a time; the deadline frees the UI */
    switch (a->scr) {
    case S_MENU: key_menu(a, k); break;
    case S_LOGIN: key_auth(a, k, false); break;
    case S_REGISTER: key_auth(a, k, true); break;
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
    backend_detect();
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
