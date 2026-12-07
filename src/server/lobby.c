/* Lobby role: authentication, sessions, rooms, teams, ready and the start of a match.
 * Runs inside the common worker loop (worker.c): all state below is owned by that single thread, so every
 * command is applied atomically and in order. Room/team rules live in rooms.c, account storage in accounts.c.
 *
 * Match start (see docs/LOBBY_DESIGN.md for the full state machine):
 *   phase 1  START_MATCH accepted, members frozen, MATCH_REQ sent to the supervisor (it forks the match worker)
 *   phase 2  MATCH_READY received: wait until every member's send queue is empty (nothing may be lost on the way)
 *   phase 3  descriptors + unread bytes handed over, waiting for the match worker's ACK
 *   phase 4  ACK: our copies are closed, the room is IN_GAME
 * Failures before phase 3 roll the room back to WAITING; after the point of no return the connections are
 * the match worker's, and a dying worker simply closes them. */
#include "conquest/accounts.h"
#include "conquest/rooms.h"
#include "worker_core.h"
#include <errno.h>
#include <sodium.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

typedef struct Session {
    uint32_t sid;                 /* connection session id assigned by the supervisor (unique per server run) */
    uint32_t user_id;             /* 0 = not logged in. Set only from the account database, never from client data */
    char name[LB_USER_MAX + 1];
    Conn *conn;                   /* NULL once handed to a match worker */
    bool in_match;
} Session;

typedef struct { char ip[32]; int fails, regs; int64_t window_start, blocked_until, last_seen; } IpRate;
enum { RATE_SLOTS = 128 };

typedef struct {
    Accounts *acc;
    Rooms rooms;
    Session **sess;
    int nsess, capsess;
    bool dirty;                   /* room list changed: push it to the lobby sessions at the end of the loop pass */
    IpRate rate[RATE_SLOTS];
} Lobby;

enum { PH_NONE = 0, PH_REQ = 1, PH_DRAIN = 2, PH_SENT = 3, PH_DONE = 4 };

#define L(w) ((Lobby *)(w)->app)

/* ---------- small helpers ---------- */
static Session *session_by_sid(Lobby *l, uint32_t sid) {
    for (int i = 0; i < l->nsess; i++) if (l->sess[i]->sid == sid) return l->sess[i];
    return NULL;
}
static Session *session_by_user(Lobby *l, uint32_t user_id) {
    for (int i = 0; i < l->nsess; i++) if (l->sess[i]->user_id == user_id) return l->sess[i];
    return NULL;
}
static void session_remove(Lobby *l, Session *s) {
    for (int i = 0; i < l->nsess; i++) if (l->sess[i] == s) { l->sess[i] = l->sess[--l->nsess]; break; }
    free(s);
}

static void send_to(Worker *w, Conn *c, uint8_t type, uint32_t req, const uint8_t *p, size_t n) {
    if (!c || c->dead) return;
    if (!conn_send(c, type, req, p, n)) { logger_log(w->lg, LOG_WARN, "session %u: send queue overflow", c->session); conn_kill(c, "send queue overflow"); }
}
static void send_ok(Worker *w, Conn *c, uint32_t req, uint8_t for_type) { send_to(w, c, CQ_OK, req, &for_type, 1); }
static void send_event(Worker *w, Conn *c, uint8_t code, const char *text) {
    uint8_t buf[256];
    size_t n = lb_pack_event(buf, sizeof(buf), code, text);
    if (n) send_to(w, c, CQ_SERVER_EVENT, 0, buf, n);
}

static void send_room_state(Worker *w, const Room *room) {
    uint8_t buf[1024];
    LbRoomState st;
    room_to_state(room, &st);
    size_t n = lb_pack_room_state(buf, sizeof(buf), &st);
    if (!n) return;
    for (int i = 0; i < room->n; i++) {
        Session *s = session_by_sid(L(w), room->m[i].session);
        if (s && s->conn) send_to(w, s->conn, CQ_ROOM_STATE, 0, buf, n);
    }
}

static size_t pack_list(Lobby *l, uint8_t *buf, size_t cap) {
    LbRoomInfo info[LB_MAX_ROOMS];
    int n = rooms_list(&l->rooms, info, LB_MAX_ROOMS);
    return lb_pack_room_list(buf, cap, info, n);
}

/* Lobby sessions = logged in, in no room, still connected here. They get live room-list updates. */
static bool watches_list(Lobby *l, Session *s) {
    return s->user_id && s->conn && !s->in_match && !s->conn->frozen && !s->conn->dead && !rooms_of_user(&l->rooms, s->user_id, NULL);
}

static void push_room_list(Worker *w) {
    uint8_t buf[8192];
    size_t n = pack_list(L(w), buf, sizeof(buf));
    if (!n) return;
    for (int i = 0; i < L(w)->nsess; i++) {
        Session *s = L(w)->sess[i];
        if (watches_list(L(w), s)) send_to(w, s->conn, CQ_ROOM_LIST, 0, buf, n);
    }
}

/* ---------- rate limiting (per source IP) ---------- */
static void peer_ip(const Conn *c, char *out, size_t cap) {
    snprintf(out, cap, "%s", c->peer);
    char *colon = strrchr(out, ':');
    if (colon) *colon = 0;
}
static IpRate *rate_get(Lobby *l, const Conn *c, int64_t now, int window_ms) {
    char ip[32];
    peer_ip(c, ip, sizeof(ip));
    IpRate *oldest = &l->rate[0];
    for (int i = 0; i < RATE_SLOTS; i++) {
        IpRate *r = &l->rate[i];
        if (r->ip[0] && !strcmp(r->ip, ip)) {
            if (now - r->window_start > window_ms) { r->fails = r->regs = 0; r->window_start = now; }
            r->last_seen = now;
            return r;
        }
        if (r->last_seen < oldest->last_seen) oldest = r;
    }
    memset(oldest, 0, sizeof(*oldest));                  /* unseen address: reuse the least recently used slot */
    snprintf(oldest->ip, sizeof(oldest->ip), "%s", ip);
    oldest->window_start = oldest->last_seen = now;
    return oldest;
}

/* ---------- authentication ---------- */
static void do_register(Worker *w, Conn *c, Session *s, uint32_t req, const uint8_t *pl, size_t n) {
    Lobby *l = L(w);
    if (s->user_id) { conn_reply_error(w, c, req, CQ_E_ALREADY_AUTHENTICATED, "log out before registering another account"); return; }
    int64_t now = cq_now_ms();
    IpRate *rt = rate_get(l, c, now, w->cfg->auth_window_ms);
    if (now < rt->blocked_until || ++rt->regs > w->cfg->register_limit) { conn_reply_error(w, c, req, CQ_E_RATE_LIMITED, "too many attempts, try again later"); return; }
    char user[LB_USER_MAX + 1], pass[LB_PASS_MAX + 1];
    size_t ul, plen;
    if (!lb_unpack_credentials(pl, n, user, pass, &ul, &plen)) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "malformed request"); return; }
    AccResult r = accounts_register(l->acc, user, ul, pass, plen);
    sodium_memzero(pass, sizeof(pass));
    switch (r) {
    case ACC_OK: logger_log(w->lg, LOG_INFO, "session %u: registered account '%s'", s->sid, user); send_ok(w, c, req, CQ_REGISTER); break;
    case ACC_TAKEN: conn_reply_error(w, c, req, CQ_E_USERNAME_TAKEN, "that username is already taken"); break;
    case ACC_BAD_INPUT: conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "username: 3-20 letters, digits or _; password: 6-64 characters"); break;
    default: logger_log(w->lg, LOG_ERROR, "register failed (database or hashing error)"); conn_reply_error(w, c, req, CQ_E_INTERNAL, "server error, try again"); break;
    }
}

static void do_login(Worker *w, Conn *c, Session *s, uint32_t req, const uint8_t *pl, size_t n) {
    Lobby *l = L(w);
    if (s->user_id) { conn_reply_error(w, c, req, CQ_E_ALREADY_AUTHENTICATED, "this connection is already logged in"); return; }
    int64_t now = cq_now_ms();
    IpRate *rt = rate_get(l, c, now, w->cfg->auth_window_ms);
    if (now < rt->blocked_until) { conn_reply_error(w, c, req, CQ_E_RATE_LIMITED, "too many failed logins, try again later"); return; }
    char user[LB_USER_MAX + 1], pass[LB_PASS_MAX + 1];
    size_t ul, plen;
    if (!lb_unpack_credentials(pl, n, user, pass, &ul, &plen)) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "malformed request"); return; }
    uint32_t uid = 0;
    char name[LB_USER_MAX + 1];
    AccResult r = accounts_login(l->acc, user, ul, pass, plen, &uid, name);
    sodium_memzero(pass, sizeof(pass));
    if (r == ACC_BAD_INPUT) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "invalid username or password format"); return; }
    if (r == ACC_ERROR) { logger_log(w->lg, LOG_ERROR, "login failed (database error)"); conn_reply_error(w, c, req, CQ_E_INTERNAL, "server error, try again"); return; }
    if (r == ACC_AUTH_FAIL) {
        if (++rt->fails >= w->cfg->auth_fail_limit) {
            rt->blocked_until = now + w->cfg->auth_block_ms;
            rt->fails = 0;
            logger_log(w->lg, LOG_WARN, "too many failed logins from %s: blocked for %d ms", c->peer, w->cfg->auth_block_ms);
        }
        logger_log(w->lg, LOG_INFO, "session %u: failed login for '%s'", s->sid, user);
        conn_reply_error(w, c, req, CQ_E_AUTH_FAILED, "invalid username or password");        /* same text for unknown user and wrong password */
        return;
    }
    if (session_by_user(l, uid)) {                       /* policy: the first login wins; a second one is refused (see LOBBY_DESIGN.md) */
        conn_reply_error(w, c, req, CQ_E_ALREADY_LOGGED_IN, "this account is already logged in");
        return;
    }
    rt->fails = 0;
    s->user_id = uid;
    snprintf(s->name, sizeof(s->name), "%s", name);
    logger_log(w->lg, LOG_INFO, "session %u: user '%s' (id %u) logged in", s->sid, s->name, uid);
    uint8_t buf[64];
    size_t len = lb_pack_auth_ok(buf, sizeof(buf), uid, s->name);
    send_to(w, c, CQ_AUTH_OK, req, buf, len);
    uint8_t lst[8192];
    size_t ln = pack_list(l, lst, sizeof(lst));
    if (ln) send_to(w, c, CQ_ROOM_LIST, 0, lst, ln);      /* first room list without a request */
}

/* ---------- rooms ---------- */
/* The user leaves their room (explicitly, by logout or by disconnecting). Others are told right away. */
static void leave_room(Worker *w, Session *s) {
    Lobby *l = L(w);
    Room *room = NULL;
    bool deleted;
    uint32_t new_host;
    if (rooms_leave(&l->rooms, s->user_id, &room, &deleted, &new_host) != RE_OK) return;
    l->dirty = true;
    logger_log(w->lg, LOG_INFO, "user '%s' left a room%s", s->name, deleted ? " (room removed)" : "");
    if (!room) return;
    if (new_host) {
        for (int i = 0; i < room->n; i++) if (room->m[i].mem.user_id == new_host) {
            char t[96];
            snprintf(t, sizeof(t), "%s is now the host", room->m[i].mem.name);
            for (int k = 0; k < room->n; k++) { Session *o = session_by_sid(l, room->m[k].session); if (o && o->conn) send_event(w, o->conn, LB_EVT_HOST_CHANGED, t); }
        }
    }
    send_room_state(w, room);
}

static CqErrorCode map_room_err(RoomErr e) {
    switch (e) {
    case RE_NOT_FOUND: return CQ_E_ROOM_NOT_FOUND;
    case RE_FULL: return CQ_E_ROOM_FULL;
    case RE_IN_GAME: return CQ_E_ROOM_IN_GAME;
    case RE_ALREADY_IN_ROOM: return CQ_E_ALREADY_IN_ROOM;
    case RE_NOT_IN_ROOM: return CQ_E_NOT_IN_ROOM;
    case RE_NOT_HOST: return CQ_E_NOT_HOST;
    case RE_TEAM_FULL: return CQ_E_TEAM_FULL;
    case RE_BAD_TEAM: return CQ_E_INVALID_TEAM;
    case RE_NO_TEAM: return CQ_E_NEED_TEAM;
    case RE_LIMIT: return CQ_E_ROOM_LIMIT;
    case RE_BAD_STATE: return CQ_E_BAD_STATE;
    case RE_BAD_NAME: return CQ_E_INVALID_INPUT;
    default: return CQ_E_START_CONDITION;
    }
}

/* Reply to the requester and, on success, push the new room state to everybody in the room. */
static void finish_room_cmd(Worker *w, Conn *c, uint32_t req, uint8_t type, RoomErr e, Room *room) {
    if (e != RE_OK) { conn_reply_error(w, c, req, map_room_err(e), room_err_text(e)); return; }
    L(w)->dirty = true;
    LbRoomState st;
    uint8_t buf[1024];
    room_to_state(room, &st);
    size_t n = lb_pack_room_state(buf, sizeof(buf), &st);
    send_to(w, c, CQ_ROOM_STATE, req, buf, n);               /* the requester gets it as the reply */
    for (int i = 0; i < room->n; i++) {
        Session *o = session_by_sid(L(w), room->m[i].session);
        if (o && o->conn && o->conn != c) send_to(w, o->conn, CQ_ROOM_STATE, 0, buf, n);
    }
    (void)type;
}

/* ---------- start of a match ---------- */
static void send_match_info(Worker *w, IpcType type, uint32_t room_id, uint32_t match_id, uint32_t code) {
    IpcMatchInfo mi = { room_id, match_id, 0, code };
    if (worker_ctl_send(w, type, 0, &mi, sizeof(mi)) != 0) logger_log(w->lg, LOG_ERROR, "control message %d to the supervisor failed", (int)type);
}

static void unfreeze(Worker *w, Room *room) {
    for (int i = 0; i < room->n; i++) {
        Session *s = session_by_sid(L(w), room->m[i].session);
        if (s && s->conn && s->conn->frozen) { s->conn->frozen = false; conn_unfreeze(w, s->conn); }
    }
}

static void rollback_start(Worker *w, Room *room, const char *why) {
    logger_log(w->lg, LOG_WARN, "room %u: match start rolled back: %s", room->id, why);
    rooms_rollback_start(room);
    unfreeze(w, room);
    for (int i = 0; i < room->n; i++) { Session *s = session_by_sid(L(w), room->m[i].session); if (s && s->conn) send_event(w, s->conn, LB_EVT_START_FAILED, why); }
    send_room_state(w, room);
    L(w)->dirty = true;
}

static void do_start(Worker *w, Conn *c, Session *s, uint32_t req, bool test_start) {
    Lobby *l = L(w);
    Room *room = NULL;
    RoomErr e;
    if (test_start) {                                                     /* chỉ khi server chạy với --dev-user và đúng tên đó */
        if (!w->cfg->dev_user[0] || strcmp(w->cfg->dev_user, s->name) != 0) { conn_reply_error(w, c, req, CQ_E_START_CONDITION, "test start is not enabled for this account"); return; }
        e = rooms_force_start(&l->rooms, s->user_id, &room);
        if (e == RE_OK) logger_log(w->lg, LOG_WARN, "room %u: TEST start by dev user '%s' (conditions bypassed)", room->id, s->name);
    } else e = rooms_check_start(&l->rooms, s->user_id, &room);
    if (e != RE_OK) { conn_reply_error(w, c, req, map_room_err(e), room_err_text(e)); return; }
    rooms_begin_start(room);
    room->start_phase = PH_REQ;
    room->deadline_ms = cq_now_ms() + w->cfg->match_init_ms + 2000;       /* the supervisor times out first and reports it */
    for (int i = 0; i < room->n; i++) { Session *m = session_by_sid(l, room->m[i].session); if (m && m->conn) m->conn->frozen = true; }
    logger_log(w->lg, LOG_INFO, "room %u: host '%s' started the match (%d players)", room->id, s->name, room->n);
    send_ok(w, c, req, CQ_START_MATCH);
    send_room_state(w, room);
    l->dirty = true;
    IpcMatchInfo mi = { room->id, 0, 0, 0 };
    if (worker_ctl_send(w, IPC_MATCH_REQ, 0, &mi, sizeof(mi)) != 0) rollback_start(w, room, "the server could not start a match worker");
}

/* Phase 2 -> 3: everything queued for the members has left, so the descriptors can move without losing data. */
static void try_handoff(Worker *w, Room *room) {
    Lobby *l = L(w);
    for (int i = 0; i < room->n; i++) {
        Session *s = session_by_sid(l, room->m[i].session);
        if (s && s->conn && s->conn->out.count) return;                 /* still flushing: try again on the next pass */
    }
    static uint8_t data[IPC_DATA_MAX];
    int sent = 0;
    const uint32_t room_id = room->id, match_id = room->match_id;
    bool gone = false;
    for (int i = 0; i < room->n;) {
        RoomMember *m = &room->m[i];
        Session *s = session_by_sid(l, m->session);
        if (!s || !s->conn || s->conn->dead) { i++; continue; }
        Conn *c = s->conn;
        IpcHandoff hd;
        memset(&hd, 0, sizeof(hd));
        hd.match_id = room->match_id; hd.user_id = m->mem.user_id; hd.team = m->mem.team;
        snprintf(hd.name, sizeof(hd.name), "%s", m->mem.name);
        hd.leftover_len = (uint32_t)inbuf_len(&c->in);           /* bytes already read from the socket but not yet processed */
        memcpy(data, &hd, sizeof(hd));
        if (hd.leftover_len) memcpy(data + sizeof(hd), c->in.buf + c->in.start, hd.leftover_len);
        if (ipc_send_data(w->ctl, IPC_HANDOFF, s->sid, c->fd, data, sizeof(hd) + hd.leftover_len) == 0) {
            c->handed = true;                                    /* from now on only the match worker reads this socket */
            sent++;
            i++;
        } else {
            logger_log(w->lg, LOG_ERROR, "room %u: hand-off of '%s' failed: %s", room->id, m->mem.name, strerror(errno));
            send_event(w, c, LB_EVT_START_FAILED, "could not join the match");
            c->frozen = false;
            leave_room(w, s);                                    /* removes the member (compacts room->m): do not advance i */
            if (!rooms_find(&l->rooms, room_id)) { gone = true; break; }
        }
    }
    send_match_info(w, IPC_HANDOFF_DONE, room_id, match_id, (uint32_t)sent);
    logger_log(w->lg, LOG_INFO, "room %u: %d member(s) handed to match %u", room_id, sent, match_id);
    if (gone) return;                                            /* the room vanished while handing over; the worker owns whoever was sent */
    room->start_phase = PH_SENT;
    room->deadline_ms = cq_now_ms() + LB_HANDOFF_ACK_MS;
}

static void finish_match_start(Worker *w, Room *room) {
    Lobby *l = L(w);
    for (int i = 0; i < room->n; i++) {
        Session *s = session_by_sid(l, room->m[i].session);
        if (s && s->conn && s->conn->handed) { s->in_match = true; conn_kill(s->conn, "handed to match worker"); }
    }
    rooms_mark_in_game(room, room->match_id);
    room->start_phase = PH_DONE;
    l->dirty = true;
}

static void destroy_room(Worker *w, Room *room, const char *why) {
    Lobby *l = L(w);
    for (int i = 0; i < room->n; i++) {
        Session *s = session_by_sid(l, room->m[i].session);
        if (!s) continue;
        s->in_match = false;                                            /* so that on_close releases the session */
        if (s->conn) conn_kill(s->conn, why);
        else session_remove(l, s);                                      /* already detached (in match) */
    }
    rooms_delete(&l->rooms, room);
    l->dirty = true;
}

static void on_ctl(Worker *w, IpcMsg *m, int fd) {
    Lobby *l = L(w);
    if (fd >= 0) close(fd);
    IpcMatchInfo mi;
    memset(&mi, 0, sizeof(mi));
    bool has_info = m->len >= sizeof(mi);
    if (has_info) memcpy(&mi, m->data, sizeof(mi));
    Room *room = has_info ? rooms_find(&l->rooms, mi.room_id) : NULL;
    switch (m->type) {
    case IPC_MATCH_READY:
        if (!room || room->state != LB_ROOM_STARTING || room->start_phase != PH_REQ) {
            send_match_info(w, IPC_HANDOFF_DONE, mi.room_id, mi.match_id, 0);       /* nobody to hand over: the worker will exit */
            break;
        }
        room->match_id = mi.match_id;
        room->start_phase = PH_DRAIN;
        room->deadline_ms = cq_now_ms() + LB_HANDOFF_DRAIN_MS;
        try_handoff(w, room);
        break;
    case IPC_MATCH_FAIL:
        if (!room) break;
        if (room->start_phase <= PH_DRAIN) {
            static const char *const why[] = { "", "the server could not fork a match worker", "the server is busy: no free match worker", "the match worker did not start in time", "the match worker stopped" };
            rollback_start(w, room, mi.code < 5 ? why[mi.code] : "match start failed");
        } else {
            logger_log(w->lg, LOG_ERROR, "room %u: match worker failed after hand-off: closing the room", room->id);
            destroy_room(w, room, "match worker failed");
        }
        break;
    case IPC_HANDOFF_ACK:
        if (room && room->start_phase == PH_SENT) finish_match_start(w, room);
        break;
    case IPC_MEMBER_LEFT: {
        Session *s = session_by_sid(l, m->session);
        if (!s) break;
        Room *r2 = rooms_of_user(&l->rooms, s->user_id, NULL);
        if (r2) {
            rooms_remove_session(r2, s->sid);
            if (r2->n == 0) rooms_delete(&l->rooms, r2);
            l->dirty = true;
        }
        session_remove(l, s);
        break;
    }
    case IPC_MATCH_ENDED:
        if (room) destroy_room(w, room, "match ended");
        break;
    default: break;
    }
}

/* ---------- command dispatch ---------- */
static void on_frame(Worker *w, Conn *c, const CqHeader *h, const uint8_t *pl) {
    Lobby *l = L(w);
    Session *s = c->app;
    uint32_t req = h->request_id;
    size_t n = h->payload_len;
    switch (h->type) {
    case CQ_REGISTER: do_register(w, c, s, req, pl, n); return;
    case CQ_LOGIN: do_login(w, c, s, req, pl, n); return;
    case CQ_LOGOUT: case CQ_LIST_ROOMS: case CQ_CREATE_ROOM: case CQ_JOIN_ROOM: case CQ_LEAVE_ROOM:
    case CQ_JOIN_TEAM: case CQ_LEAVE_TEAM: case CQ_READY: case CQ_NOT_READY: case CQ_START_MATCH:
        break;
    default: conn_fail(w, c, CQ_E_BAD_STATE, "message type not accepted from clients"); return;
    }
    if (!s->user_id) { conn_reply_error(w, c, req, CQ_E_NOT_AUTHENTICATED, "log in first"); return; }
    Room *room = NULL;
    switch (h->type) {
    case CQ_LOGOUT:
        leave_room(w, s);
        logger_log(w->lg, LOG_INFO, "session %u: '%s' logged out", s->sid, s->name);
        s->user_id = 0;
        s->name[0] = 0;
        send_ok(w, c, req, CQ_LOGOUT);
        return;
    case CQ_LIST_ROOMS: {
        uint8_t buf[8192];
        size_t len = pack_list(l, buf, sizeof(buf));
        send_to(w, c, CQ_ROOM_LIST, req, buf, len);
        return;
    }
    case CQ_CREATE_ROOM: {
        char name[LB_ROOM_NAME_MAX + 1];
        if (!lb_unpack_create_room(pl, n, name)) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "malformed room name"); return; }
        RoomErr e = rooms_create(&l->rooms, s->user_id, s->sid, s->name, name, &room);
        if (e == RE_OK) logger_log(w->lg, LOG_INFO, "room %u '%s' created by '%s'", room->id, room->name, s->name);
        finish_room_cmd(w, c, req, h->type, e, room);
        return;
    }
    case CQ_JOIN_ROOM: {
        uint32_t id = cq_get_u32(pl);
        RoomErr e = rooms_join(&l->rooms, id, s->user_id, s->sid, s->name, &room);
        if (e == RE_OK) logger_log(w->lg, LOG_INFO, "'%s' joined room %u (%d/%d)", s->name, id, room->n, LB_ROOM_CAP);
        finish_room_cmd(w, c, req, h->type, e, room);
        return;
    }
    case CQ_LEAVE_ROOM:
        if (!rooms_of_user(&l->rooms, s->user_id, NULL)) { conn_reply_error(w, c, req, CQ_E_NOT_IN_ROOM, room_err_text(RE_NOT_IN_ROOM)); return; }
        leave_room(w, s);
        send_ok(w, c, req, CQ_LEAVE_ROOM);
        return;
    case CQ_JOIN_TEAM: { RoomErr e2 = rooms_set_team(&l->rooms, s->user_id, pl[0], &room); finish_room_cmd(w, c, req, h->type, e2, room); return; }
    case CQ_LEAVE_TEAM: { RoomErr e2 = rooms_leave_team(&l->rooms, s->user_id, &room); finish_room_cmd(w, c, req, h->type, e2, room); return; }
    case CQ_READY: { RoomErr e2 = rooms_set_ready(&l->rooms, s->user_id, true, &room); finish_room_cmd(w, c, req, h->type, e2, room); return; }
    case CQ_NOT_READY: { RoomErr e2 = rooms_set_ready(&l->rooms, s->user_id, false, &room); finish_room_cmd(w, c, req, h->type, e2, room); return; }
    case CQ_START_MATCH: do_start(w, c, s, req, h->payload_len == 1 && pl[0] == 1); return;
    default: return;
    }
}

/* ---------- role hooks ---------- */
static int lobby_init(Worker *w) {
    Lobby *l = calloc(1, sizeof(*l));
    if (!l) return 1;
    char err[160];
    unsigned long long ops = w->cfg->pw_fast ? LB_PW_FAST_OPS : 0;
    size_t mem = w->cfg->pw_fast ? LB_PW_FAST_MEM : 0;
    l->acc = accounts_open(w->cfg->db_path, ops, mem, err, sizeof(err));
    if (!l->acc) { logger_log(w->lg, LOG_ERROR, "cannot open account database '%s': %s", w->cfg->db_path, err); free(l); return 1; }
    rooms_init(&l->rooms);
    w->app = l;
    logger_log(w->lg, LOG_INFO, "account database '%s' ready (%ld account(s), Argon2id %s)", w->cfg->db_path, accounts_count(l->acc), w->cfg->pw_fast ? "FAST/TEST cost" : "interactive cost");
    return 0;
}

static void lobby_fini(Worker *w) {
    Lobby *l = L(w);
    if (!l) return;
    for (int i = 0; i < l->nsess; i++) free(l->sess[i]);
    free(l->sess);
    accounts_close(l->acc);
    free(l);
    w->app = NULL;
}

static void on_open(Worker *w, Conn *c) {
    Lobby *l = L(w);
    Session *s = calloc(1, sizeof(*s));
    if (s && l->nsess == l->capsess) {
        int cap = l->capsess ? l->capsess * 2 : 32;
        Session **p = realloc(l->sess, (size_t)cap * sizeof(*p));
        if (!p) { free(s); s = NULL; } else { l->sess = p; l->capsess = cap; }
    }
    if (!s) { conn_kill(c, "out of memory"); return; }
    s->sid = c->session;
    s->conn = c;
    c->app = s;
    l->sess[l->nsess++] = s;
}

static void on_close(Worker *w, Conn *c) {
    Lobby *l = L(w);
    Session *s = c->app;
    if (!s) return;
    c->app = NULL;
    s->conn = NULL;
    if (c->handed && s->in_match) return;                        /* the session lives on as "in match" until MEMBER_LEFT/ENDED */
    if (s->user_id) {
        Room *room = rooms_of_user(&l->rooms, s->user_id, NULL);
        (void)room;
        leave_room(w, s);                                        /* no ghost players: the slot is freed at once */
    }
    session_remove(l, s);
}

/* Deadlines of the match start and the periodic room-list push. */
static void on_tick(Worker *w) {
    Lobby *l = L(w);
    int64_t now = cq_now_ms();
    for (int i = 0; i < LB_MAX_ROOMS; i++) {
        Room *room = &l->rooms.rooms[i];
        if (!room->used || room->state != LB_ROOM_STARTING) continue;
        if (room->start_phase == PH_REQ && now > room->deadline_ms) rollback_start(w, room, "the match worker did not answer in time");
        else if (room->start_phase == PH_DRAIN) {
            if (now > room->deadline_ms) {                                       /* a member that cannot receive its queue is dropped */
                for (int k = 0; k < room->n; k++) {
                    Session *s = session_by_sid(l, room->m[k].session);
                    if (s && s->conn && s->conn->out.count) conn_kill(s->conn, "send queue did not drain for the match start");
                }
                room->deadline_ms = now + LB_HANDOFF_DRAIN_MS;
            }
            try_handoff(w, room);
        } else if (room->start_phase == PH_SENT && now > room->deadline_ms) {
            logger_log(w->lg, LOG_WARN, "room %u: no ACK from the match worker; continuing as in game", room->id);
            finish_match_start(w, room);
        }
    }
    if (l->dirty) { l->dirty = false; push_room_list(w); }
}

const WorkerOps lobby_ops = { lobby_init, lobby_fini, on_open, on_frame, on_close, on_ctl, on_tick, NULL };
