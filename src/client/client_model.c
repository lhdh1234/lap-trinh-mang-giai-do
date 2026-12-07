#include "conquest/client_model.h"
#include "conquest/netutil.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <poll.h>
#include <string.h>

int cl_connect(Client *c, const char *ip, uint16_t port, const char *hello_name, int timeout_ms) {
    memset(c, 0, sizeof(*c));
    return nc_connect(&c->nc, ip, port, hello_name, timeout_ms);
}
void cl_close(Client *c, bool say_bye) { nc_close(&c->nc, say_bye); c->closed = true; c->connected = false; }
int cl_fd(const Client *c) { return nc_fd(&c->nc); }
short cl_events(const Client *c) { return nc_events(&c->nc); }

static void logf_(Client *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void logf_(Client *c, const char *fmt, ...) {
    if (c->nlog == 8) { memmove(c->log[0], c->log[1], sizeof(c->log[0]) * 7); c->nlog = 7; }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->log[c->nlog++], sizeof(c->log[0]), fmt, ap);
    va_end(ap);
    c->log_n++;
}
static const char *res_vi(int r) { return r == 0 ? "gỗ" : r == 1 ? "đá" : r == 2 ? "sắt" : "vàng"; }

static GpPlayer *find_player(Client *c, uint32_t uid) {
    for (int i = 0; i < c->snap.n; i++) if (c->snap.p[i].user_id == uid) return &c->snap.p[i];
    return NULL;
}
const GpPlayer *cl_game_player(const Client *c, uint32_t uid) { return find_player((Client *)c, uid); }
int64_t cl_remaining_ms(const Client *c, int64_t now) {
    if (!c->have_snapshot || c->snap.state != 1) return 0;
    int64_t r = (int64_t)c->snap.remaining_ms - (now - c->time_at_ms);
    return r < 0 ? 0 : r;
}

static void apply_game(Client *c, const NcEvent *e) {
    int64_t now = cq_now_ms();
    switch (e->type) {
    case CQ_GAME_SNAPSHOT:
        if (gp_unpack_snapshot(e->payload, e->plen, &c->snap)) { c->have_snapshot = true; c->snapshot_n++; c->time_at_ms = now; }
        break;
    case CQ_PLAYER_MOVED: {
        GpPlayerMoved m;
        if (!c->have_snapshot || !gp_unpack_player_moved(e->payload, e->plen, &m)) break;
        GpPlayer *p = find_player(c, m.user_id);
        if (p) { p->x = m.x; p->y = m.y; p->connected = m.connected; }
        c->snap.version = m.version;
        c->moved_n++;
        if (p && !m.connected) logf_(c, "%s đã rời trận", p->name);
        break;
    }
    case CQ_QUIZ_DATA:
        if (gp_unpack_quiz(e->payload, e->plen, &c->quiz)) c->have_quiz = true;
        break;
    case CQ_QUIZ_RESULT:
        if (gp_unpack_quiz_result(e->payload, e->plen, &c->quiz_result)) {
            c->quiz_results++;
            c->have_quiz = false;                                   /* phiên một lần dùng: kết quả đóng câu hỏi */
        }
        break;
    case CQ_MINING_RIGHT_UPDATED: {
        GpRight r;
        if (!c->have_snapshot || !gp_unpack_right(e->payload, e->plen, &r) || r.team >= LB_TEAMS || r.mine >= GM_MINES || r.res >= GE_MINE_RES) break;
        uint32_t bit = 1u << (r.mine * GE_MINE_RES + r.res);
        if (r.active) c->snap.rights[r.team] |= bit; else c->snap.rights[r.team] &= ~bit;
        c->snap.version = r.version;
        c->rights_n++;
        logf_(c, "Đội %d được khai thác %s ở M%d", r.team + 1, res_vi(r.res), r.mine + 1);
        break;
    }
    case CQ_RESOURCE_UPDATED: {
        GpResources r;
        if (!c->have_snapshot || !gp_unpack_resources(e->payload, e->plen, &r)) break;
        for (int t = 0; t < LB_TEAMS; t++) {
            char d[64] = "";
            for (int k = 0; k < 3; k++) {
                uint32_t was = c->snap.res[t][k], now_v = r.res[t][k];
                if (now_v > was) { size_t l = strlen(d); snprintf(d + l, sizeof(d) - l, " +%u %s", now_v - was, res_vi(k)); }
            }
            if (d[0]) logf_(c, "Đội %d:%s", t + 1, d);
            for (int k = 0; k < 4; k++) c->snap.res[t][k] = r.res[t][k];
        }
        c->snap.version = r.version; c->snap.ticks = r.tick_no;
        c->resources_n++;
        break;
    }
    case CQ_MATCH_TIME_SYNC: {
        GpTimeSync t;
        if (!c->have_snapshot || !gp_unpack_time_sync(e->payload, e->plen, &t)) break;
        c->snap.remaining_ms = t.remaining_ms; c->snap.next_tick_ms = t.next_tick_ms; c->snap.state = t.state;
        c->time_at_ms = now;
        c->sync_n++;
        break;
    }
    case CQ_MATCH_FINISHED:
        if (gp_unpack_finished(e->payload, e->plen, &c->finished)) {
            c->have_finished = true; c->finished_n++;
            c->snap.state = 2; c->snap.remaining_ms = 0; c->have_quiz = false;
            logf_(c, "Trận đấu kết thúc");
        }
        break;
    case CQ_MOVE_RESULT: break;
    default: break;
    }
}

static void reset_room(Client *c) { c->in_room = false; memset(&c->room, 0, sizeof(c->room)); }

static void apply(Client *c, const NcEvent *e) {
    c->events_seen++;
    bool is_reply = e->request_id != 0;
    switch (e->type) {
    case CQ_WELCOME: c->connected = true; return;
    case CQ_PONG:
        if (e->plen == 8) {
            uint64_t t = 0;
            for (int i = 0; i < 8; i++) t = (t << 8) | e->payload[i];
            if (c->pong_n < sizeof(c->pong_log) / sizeof(c->pong_log[0])) c->pong_log[c->pong_n] = t;
            c->pong_n++;
            c->pong_req_last = e->request_id;
        }
        return;
    case CQ_ECHO: return;
    case CQ_AUTH_OK:
        if (lb_unpack_auth_ok(e->payload, e->plen, &c->user_id, c->username)) c->logged_in = true;
        break;
    case CQ_OK:
        if (e->payload[0] == CQ_REGISTER) c->registered_ok = true;
        else if (e->payload[0] == CQ_LOGOUT) { c->logged_in = false; c->user_id = 0; c->username[0] = 0; reset_room(c); c->nrooms = 0; }
        else if (e->payload[0] == CQ_LEAVE_ROOM) reset_room(c);
        break;
    case CQ_ROOM_LIST: {
        int n = lb_unpack_room_list(e->payload, e->plen, c->rooms, LB_MAX_ROOMS);
        if (n >= 0) { c->nrooms = n; c->room_list_updates++; }
        break;
    }
    case CQ_ROOM_STATE: {
        LbRoomState st;
        if (lb_unpack_room_state(e->payload, e->plen, &st)) { c->room = st; c->in_room = true; c->room_updates++; }
        break;
    }
    case CQ_ERROR:
        if (e->plen >= 2) {
            c->error_code = (e->payload[0] << 8) | e->payload[1];
            size_t t = e->plen - 2;
            if (t > CQ_ERROR_TEXT_MAX) t = CQ_ERROR_TEXT_MAX;
            memcpy(c->error_text, e->payload + 2, t);
            c->error_text[t] = 0;
        }
        break;
    case CQ_SERVER_EVENT: {
        uint8_t code;
        if (lb_unpack_event(e->payload, e->plen, &code, c->event_text, sizeof(c->event_text))) { c->event_code = code; c->event_n++; }
        return;
    }
    case CQ_MATCH_STARTED:
        if (lb_unpack_match_started(e->payload, e->plen, &c->match)) { c->match_started = true; reset_room(c); }
        return;
    case CQ_MATCH_BOOTSTRAP:
        if (lb_unpack_bootstrap(e->payload, e->plen, &c->boot)) c->have_bootstrap = true;
        return;
    case CQ_GAME_SNAPSHOT: case CQ_PLAYER_MOVED: case CQ_QUIZ_DATA: case CQ_QUIZ_RESULT: case CQ_MINING_RIGHT_UPDATED:
    case CQ_RESOURCE_UPDATED: case CQ_MATCH_TIME_SYNC: case CQ_MATCH_FINISHED: case CQ_MOVE_RESULT:
        apply_game(c, e);
        break;
    case CQ_DISCONNECT: {
        size_t t = e->plen < sizeof(c->event_text) - 1 ? e->plen : sizeof(c->event_text) - 1;
        memcpy(c->event_text, e->payload, t);
        c->event_text[t] = 0;
        return;
    }
    default: return;
    }
    if (is_reply) { c->reply_req = e->request_id; c->reply_type = e->type; }
}

static void drain(Client *c) {
    NcEvent *e;
    while ((e = nc_next_event(&c->nc)) != NULL) { apply(c, e); nc_event_free(e); }
}

int cl_pump(Client *c, short revents) {
    int rc = nc_pump(&c->nc, revents);
    drain(c);
    if (rc < 0) c->closed = true;
    return rc;
}

int cl_wait_until(Client *c, int (*pred)(const Client *, void *), void *arg, int timeout_ms) {
    int64_t deadline = cq_now_ms() + timeout_ms;
    for (;;) {
        drain(c);
        if (pred(c, arg)) return 1;
        if (c->closed || c->nc.state == NC_CLOSED) return -1;
        int64_t left = deadline - cq_now_ms();
        if (left < 0) return 0;
        struct pollfd p = { cl_fd(c), cl_events(c), 0 };
        int rc = poll(&p, 1, left > 100 ? 100 : (int)left);
        cl_pump(c, rc > 0 ? p.revents : 0);
    }
}

static int pred_reply(const Client *c, void *arg) { return c->reply_req == *(uint32_t *)arg; }
int cl_wait_reply(Client *c, uint32_t req, int timeout_ms) {
    if (!req) return -1;
    int r = cl_wait_until(c, pred_reply, &req, timeout_ms);
    return r == 1 ? c->reply_type : r;
}
int cl_call(Client *c, uint32_t req, int timeout_ms) { return cl_wait_reply(c, req, timeout_ms); }

void cl_keepalive(Client *c, int every_ms) {
    int64_t now = cq_now_ms();
    if (c->nc.state != NC_READY || now - c->last_ping_ms < every_ms) return;
    uint8_t token[8] = { 0 };
    nc_send(&c->nc, CQ_PING, token, sizeof(token));
    c->last_ping_ms = now;
}

static uint32_t send_type(Client *c, uint8_t type, const uint8_t *p, size_t n) { return nc_send(&c->nc, type, p, n); }

uint32_t cl_register(Client *c, const char *user, const char *pass) {
    uint8_t b[2 + LB_USER_MAX + LB_PASS_MAX + 8];
    size_t n = lb_pack_credentials(b, sizeof(b), user, pass);
    return n ? send_type(c, CQ_REGISTER, b, n) : 0;
}
uint32_t cl_login(Client *c, const char *user, const char *pass) {
    uint8_t b[2 + LB_USER_MAX + LB_PASS_MAX + 8];
    size_t n = lb_pack_credentials(b, sizeof(b), user, pass);
    return n ? send_type(c, CQ_LOGIN, b, n) : 0;
}
uint32_t cl_logout(Client *c) { return send_type(c, CQ_LOGOUT, NULL, 0); }
uint32_t cl_list_rooms(Client *c) { return send_type(c, CQ_LIST_ROOMS, NULL, 0); }
uint32_t cl_create_room(Client *c, const char *name) {
    uint8_t b[LB_ROOM_NAME_MAX + 4];
    size_t n = lb_pack_create_room(b, sizeof(b), name);
    return n ? send_type(c, CQ_CREATE_ROOM, b, n) : 0;
}
uint32_t cl_join_room(Client *c, uint32_t room_id) {
    uint8_t b[4];
    size_t n = lb_pack_u32(b, sizeof(b), room_id);
    return send_type(c, CQ_JOIN_ROOM, b, n);
}
uint32_t cl_leave_room(Client *c) { return send_type(c, CQ_LEAVE_ROOM, NULL, 0); }
uint32_t cl_join_team(Client *c, int team) { uint8_t t = (uint8_t)team; return send_type(c, CQ_JOIN_TEAM, &t, 1); }
uint32_t cl_leave_team(Client *c) { return send_type(c, CQ_LEAVE_TEAM, NULL, 0); }
uint32_t cl_ready(Client *c, bool ready) { return send_type(c, ready ? CQ_READY : CQ_NOT_READY, NULL, 0); }
uint32_t cl_start_match(Client *c) { return send_type(c, CQ_START_MATCH, NULL, 0); }

uint32_t cl_move(Client *c, int x, int y) {
    uint8_t b[8];
    size_t n = gp_pack_move_request(b, sizeof(b), x, y);
    return n ? send_type(c, CQ_MOVE_REQUEST, b, n) : 0;
}
uint32_t cl_interact(Client *c, int res) {
    uint8_t b = (uint8_t)res;
    return send_type(c, CQ_INTERACT_REQUEST, &b, 1);
}
uint32_t cl_answer(Client *c, int choice) {
    if (!c->have_quiz) return 0;
    uint8_t b[8];
    size_t n = gp_pack_answer(b, sizeof(b), c->quiz.session, choice);
    return n ? send_type(c, CQ_QUIZ_ANSWER, b, n) : 0;
}
