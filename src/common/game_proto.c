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
    return r_end(&r) && q->mine < GM_MINES && q->res < GE_MINE_RES;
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
    return r_end(&r) && x->status <= 2 && x->mine < GM_MINES && x->res < GE_MINE_RES;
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
    for (int i = 0; i < f->n; i++) { w_u8(&w, f->r[i].team); for (int k = 0; k < 4; k++) w_u32(&w, f->r[i].res[k]); }
    return w_done(&w);
}
bool gp_unpack_finished(const uint8_t *p, size_t n, GpFinished *f) {
    R r = { p, n, 0, true };
    memset(f, 0, sizeof(*f));
    f->version = r_u32(&r); f->ticks = r_u32(&r); f->n = r_u8(&r);
    if (!r.ok || f->n > LB_TEAMS) return false;
    for (int i = 0; i < f->n; i++) { f->r[i].team = r_u8(&r); for (int k = 0; k < 4; k++) f->r[i].res[k] = r_u32(&r); }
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
