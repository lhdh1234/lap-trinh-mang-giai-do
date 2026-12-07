#include "conquest/game_proto.h"
#include "conquest/wire.h"

size_t gp_pack_snapshot(uint8_t *o, size_t cap, const GpSnapshot *s) {
    W w = { o, cap, 0, true };
    w_u32(&w, s->version); w_u8(&w, s->state); w_u32(&w, s->remaining_ms); w_u32(&w, s->next_tick_ms); w_u32(&w, s->ticks);
    for (int t = 0; t < LB_TEAMS; t++) for (int r = 0; r < 4; r++) w_u32(&w, s->res[t][r]);
    for (int t = 0; t < LB_TEAMS; t++) w_u32(&w, s->rights[t]);
    w_u8(&w, s->n);
    for (int i = 0; i < s->n; i++) {
        w_u32(&w, s->p[i].user_id); w_u8(&w, s->p[i].team); w_u8(&w, s->p[i].x); w_u8(&w, s->p[i].y); w_u8(&w, s->p[i].connected);
        w_str(&w, s->p[i].name, LB_USER_MAX);
    }
    for (int c = 0; c < GM_CASTLES; c++) { w_u8(&w, s->castle[c].owner); w_u8(&w, s->castle[c].item); w_u32(&w, s->castle[c].def); w_u32(&w, s->castle[c].cversion); }
    return w_done(&w);
}
bool gp_unpack_snapshot(const uint8_t *p, size_t n, GpSnapshot *s) {
    R r = { p, n, 0, true };
    memset(s, 0, sizeof(*s));
    s->version = r_u32(&r); s->state = r_u8(&r); s->remaining_ms = r_u32(&r); s->next_tick_ms = r_u32(&r); s->ticks = r_u32(&r);
    for (int t = 0; t < LB_TEAMS; t++) for (int k = 0; k < 4; k++) s->res[t][k] = r_u32(&r);
    for (int t = 0; t < LB_TEAMS; t++) s->rights[t] = r_u32(&r);
    s->n = r_u8(&r);
    if (!r.ok || s->n > LB_ROOM_CAP) return false;
    for (int i = 0; i < s->n; i++) {
        s->p[i].user_id = r_u32(&r); s->p[i].team = r_u8(&r); s->p[i].x = r_u8(&r); s->p[i].y = r_u8(&r); s->p[i].connected = r_u8(&r);
        r_str(&r, s->p[i].name, sizeof(s->p[i].name));
        if (s->p[i].team < 1 || s->p[i].team > LB_TEAMS || !gm_in_bounds(s->p[i].x, s->p[i].y)) return false;
    }
    for (int c = 0; c < GM_CASTLES; c++) {
        s->castle[c].owner = r_u8(&r); s->castle[c].item = r_u8(&r); s->castle[c].def = r_u32(&r); s->castle[c].cversion = r_u32(&r);
        if (s->castle[c].owner > LB_TEAMS || (s->castle[c].item != GP_NO_ITEM && s->castle[c].item >= IT_COUNT)) return false;
    }
    return r_end(&r) && (s->state == 1 || s->state == 2);
}

size_t gp_pack_move_request(uint8_t *o, size_t cap, int x, int y) {
    W w = { o, cap, 0, true };
    w_u8(&w, (uint8_t)x); w_u8(&w, (uint8_t)y);
    return w_done(&w);
}
bool gp_unpack_move_request(const uint8_t *p, size_t n, int *x, int *y) {
    R r = { p, n, 0, true };
    *x = r_u8(&r); *y = r_u8(&r);
    return r_end(&r);
}
size_t gp_pack_move_result(uint8_t *o, size_t cap, const GpMoveResult *m) {
    W w = { o, cap, 0, true };
    w_u32(&w, m->version); w_u8(&w, m->x); w_u8(&w, m->y);
    return w_done(&w);
}
bool gp_unpack_move_result(const uint8_t *p, size_t n, GpMoveResult *m) {
    R r = { p, n, 0, true };
    m->version = r_u32(&r); m->x = r_u8(&r); m->y = r_u8(&r);
    return r_end(&r);
}
size_t gp_pack_player_moved(uint8_t *o, size_t cap, const GpPlayerMoved *m) {
    W w = { o, cap, 0, true };
    w_u32(&w, m->version); w_u32(&w, m->user_id); w_u8(&w, m->x); w_u8(&w, m->y); w_u8(&w, m->connected);
    return w_done(&w);
}
bool gp_unpack_player_moved(const uint8_t *p, size_t n, GpPlayerMoved *m) {
    R r = { p, n, 0, true };
    m->version = r_u32(&r); m->user_id = r_u32(&r); m->x = r_u8(&r); m->y = r_u8(&r); m->connected = r_u8(&r);
    return r_end(&r);
}
size_t gp_pack_quiz(uint8_t *o, size_t cap, const GpQuiz *q) {
    W w = { o, cap, 0, true };
    w_u32(&w, q->session); w_u8(&w, q->mine); w_u8(&w, q->res); w_u16(&w, q->question_id);
    w_str(&w, q->text, 255);
    for (int i = 0; i < 4; i++) w_str(&w, q->opt[i], 127);
    return w_done(&w);
}
bool gp_unpack_quiz(const uint8_t *p, size_t n, GpQuiz *q) {
    R r = { p, n, 0, true };
    memset(q, 0, sizeof(*q));
    q->session = r_u32(&r); q->mine = r_u8(&r); q->res = r_u8(&r); q->question_id = r_u16(&r);
    r_str(&r, q->text, sizeof(q->text));
    for (int i = 0; i < 4; i++) r_str(&r, q->opt[i], sizeof(q->opt[i]));
    return r_end(&r) && q->mine < GM_SITES && q->res < GE_MINE_RES;
}
size_t gp_pack_answer(uint8_t *o, size_t cap, uint32_t session, int choice) {
    W w = { o, cap, 0, true };
    w_u32(&w, session); w_u8(&w, (uint8_t)choice);
    return w_done(&w);
}
bool gp_unpack_answer(const uint8_t *p, size_t n, uint32_t *session, int *choice) {
    R r = { p, n, 0, true };
    *session = r_u32(&r); *choice = r_u8(&r);
    return r_end(&r);
}
size_t gp_pack_quiz_result(uint8_t *o, size_t cap, const GpQuizResult *x) {
    W w = { o, cap, 0, true };
    w_u32(&w, x->session); w_u8(&w, x->correct); w_u8(&w, x->status); w_u8(&w, x->mine); w_u8(&w, x->res);
    return w_done(&w);
}
bool gp_unpack_quiz_result(const uint8_t *p, size_t n, GpQuizResult *x) {
    R r = { p, n, 0, true };
    x->session = r_u32(&r); x->correct = r_u8(&r); x->status = r_u8(&r); x->mine = r_u8(&r); x->res = r_u8(&r);
    return r_end(&r) && x->status <= 3 && x->mine < GM_SITES && x->res < GE_MINE_RES;
}
size_t gp_pack_right(uint8_t *o, size_t cap, const GpRight *x) {
    W w = { o, cap, 0, true };
    w_u32(&w, x->version); w_u8(&w, x->team); w_u8(&w, x->mine); w_u8(&w, x->res); w_u8(&w, x->active);
    return w_done(&w);
}
bool gp_unpack_right(const uint8_t *p, size_t n, GpRight *x) {
    R r = { p, n, 0, true };
    x->version = r_u32(&r); x->team = r_u8(&r); x->mine = r_u8(&r); x->res = r_u8(&r); x->active = r_u8(&r);
    return r_end(&r) && x->team < LB_TEAMS && x->mine < GM_MINES && x->res < GE_MINE_RES;
}
size_t gp_pack_resources(uint8_t *o, size_t cap, const GpResources *x) {
    W w = { o, cap, 0, true };
    w_u32(&w, x->version); w_u32(&w, x->tick_no);
    for (int t = 0; t < LB_TEAMS; t++) for (int k = 0; k < 4; k++) w_u32(&w, x->res[t][k]);
    return w_done(&w);
}
bool gp_unpack_resources(const uint8_t *p, size_t n, GpResources *x) {
    R r = { p, n, 0, true };
    x->version = r_u32(&r); x->tick_no = r_u32(&r);
    for (int t = 0; t < LB_TEAMS; t++) for (int k = 0; k < 4; k++) x->res[t][k] = r_u32(&r);
    return r_end(&r);
}
size_t gp_pack_time_sync(uint8_t *o, size_t cap, const GpTimeSync *x) {
    W w = { o, cap, 0, true };
    w_u32(&w, x->version); w_u8(&w, x->state); w_u32(&w, x->remaining_ms); w_u32(&w, x->next_tick_ms);
    return w_done(&w);
}
bool gp_unpack_time_sync(const uint8_t *p, size_t n, GpTimeSync *x) {
    R r = { p, n, 0, true };
    x->version = r_u32(&r); x->state = r_u8(&r); x->remaining_ms = r_u32(&r); x->next_tick_ms = r_u32(&r);
    return r_end(&r) && (x->state == 1 || x->state == 2);
}
size_t gp_pack_finished(uint8_t *o, size_t cap, const GpFinished *f) {
    W w = { o, cap, 0, true };
    w_u32(&w, f->version); w_u32(&w, f->ticks); w_u8(&w, f->n);
    for (int i = 0; i < f->n; i++) { w_u8(&w, f->r[i].team); w_u8(&w, f->r[i].castles); for (int k = 0; k < 4; k++) w_u32(&w, f->r[i].res[k]); }
    return w_done(&w);
}
bool gp_unpack_finished(const uint8_t *p, size_t n, GpFinished *f) {
    R r = { p, n, 0, true };
    memset(f, 0, sizeof(*f));
    f->version = r_u32(&r); f->ticks = r_u32(&r); f->n = r_u8(&r);
    if (!r.ok || f->n > LB_TEAMS) return false;
    for (int i = 0; i < f->n; i++) { f->r[i].team = r_u8(&r); f->r[i].castles = r_u8(&r); for (int k = 0; k < 4; k++) f->r[i].res[k] = r_u32(&r); }
    return r_end(&r);
}

void gp_rank(const uint32_t res[][4], int order[LB_TEAMS]) {
    static const int keys[4] = { 3, 2, 1, 0 };                              /* vàng, sắt, đá, gỗ */
    for (int i = 0; i < LB_TEAMS; i++) order[i] = i;
    for (int i = 1; i < LB_TEAMS; i++)
        for (int j = i; j > 0; j--) {
            const uint32_t *a = res[order[j - 1]], *b = res[order[j]];
            bool swap = false;
            for (int k = 0; k < 4; k++)
                if (a[keys[k]] != b[keys[k]]) { swap = b[keys[k]] > a[keys[k]]; break; }
            if (!swap) break;
            int tmp = order[j]; order[j] = order[j - 1]; order[j - 1] = tmp;
        }
}

/* ---------- Phase 5 ---------- */
size_t gp_pack_catalog(uint8_t *o, size_t cap, const GpCatalog *c) {
    W w = { o, cap, 0, true };
    w_u8(&w, c->n);
    for (int i = 0; i < c->n; i++) {
        const GpItem *t = &c->it[i];
        w_u8(&w, t->id); w_u8(&w, t->kind); w_u32(&w, t->power);
        for (int k = 0; k < 3; k++) w_u32(&w, t->cost[k]);
        w_str(&w, t->name, 15);
    }
    return w_done(&w);
}
bool gp_unpack_catalog(const uint8_t *p, size_t n, GpCatalog *c) {
    R r = { p, n, 0, true };
    memset(c, 0, sizeof(*c));
    c->n = r_u8(&r);
    if (!r.ok || c->n > IT_COUNT) return false;
    for (int i = 0; i < c->n; i++) {
        GpItem *t = &c->it[i];
        t->id = r_u8(&r); t->kind = r_u8(&r); t->power = r_u32(&r);
        for (int k = 0; k < 3; k++) t->cost[k] = r_u32(&r);
        r_str(&r, t->name, sizeof(t->name));
        if (t->id != i || t->kind > 1) return false;
    }
    return r_end(&r);
}
size_t gp_pack_buy_request(uint8_t *o, size_t cap, int item, int qty) {
    W w = { o, cap, 0, true };
    w_u8(&w, (uint8_t)item); w_u16(&w, (uint16_t)qty);
    return w_done(&w);
}
bool gp_unpack_buy_request(const uint8_t *p, size_t n, int *item, int *qty) {
    R r = { p, n, 0, true };
    *item = r_u8(&r); *qty = r_u16(&r);
    return r_end(&r);
}
size_t gp_pack_buy_result(uint8_t *o, size_t cap, const GpBuyResult *x) {
    W w = { o, cap, 0, true };
    w_u8(&w, x->item); w_u16(&w, x->qty); w_u32(&w, x->new_count);
    return w_done(&w);
}
bool gp_unpack_buy_result(const uint8_t *p, size_t n, GpBuyResult *x) {
    R r = { p, n, 0, true };
    x->item = r_u8(&r); x->qty = r_u16(&r); x->new_count = r_u32(&r);
    return r_end(&r) && x->item < IT_COUNT;
}
size_t gp_pack_inventory(uint8_t *o, size_t cap, const GpInventory *x) {
    W w = { o, cap, 0, true };
    w_u8(&w, x->n);
    for (int i = 0; i < x->n; i++) w_u32(&w, x->count[i]);
    return w_done(&w);
}
bool gp_unpack_inventory(const uint8_t *p, size_t n, GpInventory *x) {
    R r = { p, n, 0, true };
    memset(x, 0, sizeof(*x));
    x->n = r_u8(&r);
    if (!r.ok || x->n > IT_COUNT) return false;
    for (int i = 0; i < x->n; i++) x->count[i] = r_u32(&r);
    return r_end(&r);
}
size_t gp_pack_build_result(uint8_t *o, size_t cap, const GpBuildResult *x) {
    W w = { o, cap, 0, true };
    w_u8(&w, x->castle); w_u8(&w, x->item); w_u32(&w, x->def);
    return w_done(&w);
}
bool gp_unpack_build_result(const uint8_t *p, size_t n, GpBuildResult *x) {
    R r = { p, n, 0, true };
    x->castle = r_u8(&r); x->item = r_u8(&r); x->def = r_u32(&r);
    return r_end(&r) && x->castle < GM_CASTLES && (x->item == GP_NO_ITEM || x->item < IT_COUNT);
}
size_t gp_pack_attack_result(uint8_t *o, size_t cap, const GpAttackResult *x) {
    W w = { o, cap, 0, true };
    w_u8(&w, x->castle); w_u8(&w, x->weapon); w_u8(&w, x->destroyed); w_u32(&w, x->atk); w_u32(&w, x->def_before);
    return w_done(&w);
}
bool gp_unpack_attack_result(const uint8_t *p, size_t n, GpAttackResult *x) {
    R r = { p, n, 0, true };
    x->castle = r_u8(&r); x->weapon = r_u8(&r); x->destroyed = r_u8(&r); x->atk = r_u32(&r); x->def_before = r_u32(&r);
    return r_end(&r) && x->castle < GM_CASTLES && x->weapon < IT_COUNT && x->destroyed <= 1;
}
size_t gp_pack_castle_update(uint8_t *o, size_t cap, const GpCastleUpdate *x) {
    W w = { o, cap, 0, true };
    w_u32(&w, x->version); w_u8(&w, x->castle); w_u8(&w, x->owner); w_u8(&w, x->item); w_u32(&w, x->def); w_u32(&w, x->cversion); w_u8(&w, x->reason);
    return w_done(&w);
}
bool gp_unpack_castle_update(const uint8_t *p, size_t n, GpCastleUpdate *x) {
    R r = { p, n, 0, true };
    x->version = r_u32(&r); x->castle = r_u8(&r); x->owner = r_u8(&r); x->item = r_u8(&r); x->def = r_u32(&r); x->cversion = r_u32(&r); x->reason = r_u8(&r);
    return r_end(&r) && x->castle < GM_CASTLES && x->owner <= LB_TEAMS && (x->item == GP_NO_ITEM || x->item < IT_COUNT) && x->reason <= GP_CASTLE_CAPTURED;
}

/* ---------------- Phase 6: chat đội ---------------- */
/* Văn bản chat hợp lệ: UTF-8 đúng chuẩn, không rỗng/chỉ khoảng trắng, không ký tự điều khiển (kể cả ESC, xuống dòng, tab, C1)
 * và không ký tự đảo chiều văn bản (bidi): nội dung chat không bao giờ được điều khiển terminal của người nhận. */
bool gp_chat_text_ok(const char *s, size_t n) {
    if (n == 0 || n > GE_CHAT_MAX_BYTES) return false;
    const unsigned char *p = (const unsigned char *)s;
    bool visible = false;
    for (size_t i = 0; i < n;) {
        unsigned char c = p[i];
        uint32_t cp;
        size_t len;
        if (c < 0x80) { cp = c; len = 1; }
        else if (c >= 0xC2 && c <= 0xDF) { cp = c & 0x1F; len = 2; }
        else if (c >= 0xE0 && c <= 0xEF) { cp = c & 0x0F; len = 3; }
        else if (c >= 0xF0 && c <= 0xF4) { cp = c & 0x07; len = 4; }
        else return false;
        if (i + len > n) return false;
        for (size_t k = 1; k < len; k++) { if ((p[i + k] & 0xC0) != 0x80) return false; cp = (cp << 6) | (p[i + k] & 0x3F); }
        if ((len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) return false;   /* overlong, surrogate */
        if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) return false;                      /* điều khiển C0/DEL/C1 */
        if ((cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0x200E || cp == 0x200F) return false;   /* bidi */
        if (cp != ' ' && cp != 0xA0) visible = true;
        i += len;
    }
    return visible;
}
size_t gp_pack_chat_send(uint8_t *o, size_t cap, const char *text) {
    W w = { o, cap, 0, true };
    w_str(&w, text, GE_CHAT_MAX_BYTES);
    return w_done(&w);
}
bool gp_unpack_chat_send(const uint8_t *p, size_t n, char *text, size_t cap) {
    R r = { p, n, 0, true };
    size_t l = r_str(&r, text, cap);
    return r_end(&r) && gp_chat_text_ok(text, l);
}
size_t gp_pack_chat_message(uint8_t *o, size_t cap, const GpChat *m) {
    W w = { o, cap, 0, true };
    w_u8(&w, m->team); w_u32(&w, m->user_id); w_u32(&w, m->at_s); w_str(&w, m->name, LB_USER_MAX); w_str(&w, m->text, GE_CHAT_MAX_BYTES);
    return w_done(&w);
}
bool gp_unpack_chat_message(const uint8_t *p, size_t n, GpChat *m) {
    R r = { p, n, 0, true };
    m->team = r_u8(&r); m->user_id = r_u32(&r); m->at_s = r_u32(&r);
    r_str(&r, m->name, sizeof(m->name));
    size_t l = r_str(&r, m->text, sizeof(m->text));
    return r_end(&r) && m->team >= 1 && m->team <= LB_TEAMS && gp_chat_text_ok(m->text, l);
}
