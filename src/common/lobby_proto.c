#include "conquest/lobby_proto.h"
#include "conquest/protocol.h"
#include <string.h>

#include "conquest/wire.h"

/* ---------- validation ---------- */
bool lb_valid_username(const char *s, size_t len) {
    if (len < LB_USER_MIN || len > LB_USER_MAX) return false;
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}
bool lb_valid_password(const char *s, size_t len) {
    if (len < LB_PASS_MIN || len > LB_PASS_MAX) return false;
    for (size_t i = 0; i < len; i++) if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f) return false;
    return true;
}
bool lb_valid_room_name(const char *s, size_t len) {
    if (len < LB_ROOM_NAME_MIN || len > LB_ROOM_NAME_MAX) return false;
    bool visible = false;
    for (size_t i = 0; i < len; i++) {
        if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f) return false;
        if (s[i] != ' ') visible = true;
    }
    return visible;
}

/* ---------- credentials / auth ---------- */
size_t lb_pack_credentials(uint8_t *out, size_t cap, const char *user, const char *pass) {
    W w = { out, cap, 0, true };
    w_str(&w, user, LB_USER_MAX);
    w_str(&w, pass, LB_PASS_MAX);
    return w_done(&w);
}
bool lb_unpack_credentials(const uint8_t *p, size_t n, char user[LB_USER_MAX + 1], char pass[LB_PASS_MAX + 1], size_t *ulen, size_t *plen) {
    R r = { p, n, 0, true };
    size_t u = r_str(&r, user, LB_USER_MAX + 1);
    size_t pl = r_str(&r, pass, LB_PASS_MAX + 1);
    if (!r_end(&r)) return false;
    *ulen = u; *plen = pl;
    return true;
}
size_t lb_pack_auth_ok(uint8_t *out, size_t cap, uint32_t user_id, const char *name) {
    W w = { out, cap, 0, true };
    w_u32(&w, user_id);
    w_str(&w, name, LB_USER_MAX);
    return w_done(&w);
}
bool lb_unpack_auth_ok(const uint8_t *p, size_t n, uint32_t *user_id, char name[LB_USER_MAX + 1]) {
    R r = { p, n, 0, true };
    *user_id = r_u32(&r);
    r_str(&r, name, LB_USER_MAX + 1);
    return r_end(&r);
}

/* ---------- room list ---------- */
size_t lb_pack_room_list(uint8_t *out, size_t cap, const LbRoomInfo *rooms, int count) {
    W w = { out, cap, 0, true };
    w_u16(&w, (uint16_t)count);
    for (int i = 0; i < count; i++) {
        w_u32(&w, rooms[i].id); w_u8(&w, rooms[i].state); w_u8(&w, rooms[i].players); w_u8(&w, rooms[i].cap);
        w_str(&w, rooms[i].name, LB_ROOM_NAME_MAX);
        w_str(&w, rooms[i].host, LB_USER_MAX);
    }
    return w_done(&w);
}
int lb_unpack_room_list(const uint8_t *p, size_t n, LbRoomInfo *rooms, int max) {
    R r = { p, n, 0, true };
    int count = r_u16(&r);
    if (!r.ok || count > max) return -1;
    for (int i = 0; i < count; i++) {
        rooms[i].id = r_u32(&r); rooms[i].state = r_u8(&r); rooms[i].players = r_u8(&r); rooms[i].cap = r_u8(&r);
        r_str(&r, rooms[i].name, sizeof(rooms[i].name));
        r_str(&r, rooms[i].host, sizeof(rooms[i].host));
    }
    return r_end(&r) ? count : -1;
}

/* ---------- room state ---------- */
size_t lb_pack_room_state(uint8_t *out, size_t cap, const LbRoomState *s) {
    W w = { out, cap, 0, true };
    w_u32(&w, s->id); w_u8(&w, s->state); w_u8(&w, s->cap); w_u32(&w, s->host_user); w_u32(&w, s->match_id);
    w_str(&w, s->name, LB_ROOM_NAME_MAX);
    w_u8(&w, s->n);
    for (int i = 0; i < s->n; i++) {
        w_u32(&w, s->m[i].user_id); w_u8(&w, s->m[i].team); w_u8(&w, s->m[i].ready);
        w_str(&w, s->m[i].name, LB_USER_MAX);
    }
    return w_done(&w);
}
bool lb_unpack_room_state(const uint8_t *p, size_t n, LbRoomState *s) {
    R r = { p, n, 0, true };
    memset(s, 0, sizeof(*s));
    s->id = r_u32(&r); s->state = r_u8(&r); s->cap = r_u8(&r); s->host_user = r_u32(&r); s->match_id = r_u32(&r);
    r_str(&r, s->name, sizeof(s->name));
    s->n = r_u8(&r);
    if (!r.ok || s->n > LB_ROOM_CAP) return false;
    for (int i = 0; i < s->n; i++) {
        s->m[i].user_id = r_u32(&r); s->m[i].team = r_u8(&r); s->m[i].ready = r_u8(&r);
        r_str(&r, s->m[i].name, sizeof(s->m[i].name));
        if (s->m[i].team > LB_TEAMS) return false;
    }
    return r_end(&r);
}

/* ---------- match ---------- */
size_t lb_pack_match_started(uint8_t *out, size_t cap, const LbMatchStarted *m) {
    W w = { out, cap, 0, true };
    w_u32(&w, m->match_id); w_u32(&w, m->room_id); w_u32(&w, m->worker_pid); w_u32(&w, m->user_id); w_u8(&w, m->team);
    w_str(&w, m->username, LB_USER_MAX);
    return w_done(&w);
}
bool lb_unpack_match_started(const uint8_t *p, size_t n, LbMatchStarted *m) {
    R r = { p, n, 0, true };
    memset(m, 0, sizeof(*m));
    m->match_id = r_u32(&r); m->room_id = r_u32(&r); m->worker_pid = r_u32(&r); m->user_id = r_u32(&r); m->team = r_u8(&r);
    r_str(&r, m->username, sizeof(m->username));
    return r_end(&r) && m->team <= LB_TEAMS;
}
size_t lb_pack_bootstrap(uint8_t *out, size_t cap, const LbBootstrap *b) {
    W w = { out, cap, 0, true };
    w_u32(&w, b->match_id);
    w_u8(&w, b->n);
    for (int i = 0; i < b->n; i++) {
        w_u32(&w, b->p[i].user_id); w_u8(&w, b->p[i].team); w_u8(&w, b->p[i].x); w_u8(&w, b->p[i].y);
        w_str(&w, b->p[i].name, LB_USER_MAX);
    }
    return w_done(&w);
}
bool lb_unpack_bootstrap(const uint8_t *p, size_t n, LbBootstrap *b) {
    R r = { p, n, 0, true };
    memset(b, 0, sizeof(*b));
    b->match_id = r_u32(&r);
    b->n = r_u8(&r);
    if (!r.ok || b->n > LB_ROOM_CAP) return false;
    for (int i = 0; i < b->n; i++) {
        b->p[i].user_id = r_u32(&r); b->p[i].team = r_u8(&r); b->p[i].x = r_u8(&r); b->p[i].y = r_u8(&r);
        r_str(&r, b->p[i].name, sizeof(b->p[i].name));
    }
    return r_end(&r);
}

/* ---------- misc ---------- */
size_t lb_pack_event(uint8_t *out, size_t cap, uint8_t code, const char *text) {
    W w = { out, cap, 0, true };
    w_u8(&w, code);
    w_str(&w, text, 200);
    return w_done(&w);
}
bool lb_unpack_event(const uint8_t *p, size_t n, uint8_t *code, char *text, size_t text_cap) {
    R r = { p, n, 0, true };
    *code = r_u8(&r);
    r_str(&r, text, text_cap);
    return r_end(&r);
}
size_t lb_pack_create_room(uint8_t *out, size_t cap, const char *name) {
    W w = { out, cap, 0, true };
    w_str(&w, name, LB_ROOM_NAME_MAX);
    return w_done(&w);
}
bool lb_unpack_create_room(const uint8_t *p, size_t n, char name[LB_ROOM_NAME_MAX + 1]) {
    R r = { p, n, 0, true };
    r_str(&r, name, LB_ROOM_NAME_MAX + 1);
    return r_end(&r);
}
size_t lb_pack_u32(uint8_t *out, size_t cap, uint32_t v) {
    W w = { out, cap, 0, true };
    w_u32(&w, v);
    return w_done(&w);
}
