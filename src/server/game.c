#include "conquest/game.h"
#include "conquest/game_proto.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static uint32_t rnd(Game *g) {                     /* xorshift32: xác định theo seed, đủ cho chọn câu hỏi */
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return g->rng = x;
}

static uint32_t add_sat(uint32_t a, uint32_t b) { return b > GE_RES_MAX - a ? GE_RES_MAX : a + b; }

uint32_t game_yield(int res) { return res == RES_WOOD ? GE_YIELD_WOOD : res == RES_STONE ? GE_YIELD_STONE : res == RES_IRON ? GE_YIELD_IRON : 0; }

void game_params_default(GameParams *p) { p->tick_ms = GE_TICK_MS; p->match_ms = GE_MATCH_MS; p->move_cooldown_ms = GE_MOVE_COOLDOWN_MS; }

static bool question_in_use(const Game *g, uint16_t id) {
    for (int m = 0; m < GM_MINES; m++) for (int r = 0; r < GE_MINE_RES; r++) if (g->mine_q[m][r] == id) return true;
    for (int c = 0; c < GM_CASTLES; c++) if (g->castle[c].question == id) return true;
    return false;
}

/* Câu chưa được gán ở chỗ nào khác, cùng độ khó; ưu tiên câu ít được dùng nhất, hòa thì chọn ngẫu nhiên. */
static const Question *pick_question(Game *g, QbDiff diff) {
    int best = -1, ties = 0;
    for (int i = 0; i < g->bank->n; i++) {
        const Question *q = &g->bank->q[i];
        if (q->diff != diff || question_in_use(g, q->id)) continue;
        if (best < 0 || g->qused[i] < g->qused[best]) { best = i; ties = 1; }
        else if (g->qused[i] == g->qused[best] && rnd(g) % (uint32_t)(++ties) == 0) best = i;
    }
    if (best < 0) return NULL;
    g->qused[best]++;
    return &g->bank->q[best];
}

int game_init(Game *g, const QBank *bank, const GameParams *p, uint32_t match_id, uint32_t seed, int64_t now_ms,
              const GameMember *members, int n) {
    memset(g, 0, sizeof(*g));
    g->bank = bank;
    g->p = *p;
    g->match_id = match_id;
    g->rng = seed;
    g->state = GS_RUNNING;
    g->version = 1;
    g->next_session = 1;
    g->start_ms = now_ms;
    g->end_ms = now_ms + p->match_ms;
    g->next_tick_ms = now_ms + p->tick_ms;
    for (int t = 0; t < LB_TEAMS; t++) {
        g->res[t][RES_WOOD] = GE_START_WOOD; g->res[t][RES_STONE] = GE_START_STONE;
        g->res[t][RES_IRON] = GE_START_IRON; g->res[t][RES_GOLD] = GE_START_GOLD;
    }
    for (int m = 0; m < GM_MINES; m++)
        for (int r = 0; r < GE_MINE_RES; r++) {
            const Question *q = pick_question(g, r == RES_WOOD ? QB_EASY : QB_MEDIUM);
            if (!q) return -1;
            g->mine_q[m][r] = q->id;
        }
    for (int c = 0; c < GM_CASTLES; c++) {
        const Question *q = pick_question(g, QB_HARD);
        if (!q) return -1;
        g->castle[c].owner = -1;
        g->castle[c].question = q->id;
    }
    for (int i = 0; i < n && i < LB_ROOM_CAP; i++) {
        GamePlayer *pl = &g->pl[g->npl++];
        pl->user_id = members[i].user_id; pl->team = members[i].team;
        snprintf(pl->name, sizeof(pl->name), "%s", members[i].name);
        pl->x = LB_MOCK_SPAWN_X; pl->y = LB_MOCK_SPAWN_Y;
        pl->connected = true;
        pl->last_move_ms = INT64_MIN / 2;
    }
    return 0;
}

GamePlayer *game_player(Game *g, uint32_t user) {
    for (int i = 0; i < g->npl; i++) if (g->pl[i].user_id == user) return &g->pl[i];
    return NULL;
}

static void pay_tick(Game *g, int64_t tick_ms) {
    for (int t = 0; t < LB_TEAMS; t++)
        for (int m = 0; m < GM_MINES; m++)
            for (int r = 0; r < GE_MINE_RES; r++) {
                const GameRight *rt = &g->right[t][m][r];
                if (rt->held && rt->since_ms <= tick_ms) g->res[t][r] = add_sat(g->res[t][r], game_yield(r));
            }
}

void game_advance(Game *g, int64_t now_ms, GameAdv *out) {
    GameAdv local;
    if (!out) out = &local;
    out->ticks = 0;
    out->finished_now = false;
    if (g->state != GS_RUNNING) return;
    while (g->next_tick_ms <= g->end_ms && g->next_tick_ms <= now_ms) {     /* tick muộn: trả bù đúng từng tick, không nhân đôi */
        pay_tick(g, g->next_tick_ms);
        g->ticks_done++;
        g->next_tick_ms += g->p.tick_ms;
        out->ticks++;
        g->version++;
    }
    if (now_ms >= g->end_ms) {                                              /* hết giờ: dừng sinh tài nguyên, khóa lệnh */
        g->state = GS_FINISHED;
        out->finished_now = true;
        g->version++;
        for (int i = 0; i < g->npl; i++) g->pl[i].quiz_session = 0;
    }
}

int64_t game_next_deadline(const Game *g) {
    if (g->state != GS_RUNNING) return 0;
    return g->next_tick_ms <= g->end_ms ? g->next_tick_ms : g->end_ms;
}

int64_t game_remaining_ms(const Game *g, int64_t now_ms) {
    if (g->state != GS_RUNNING) return 0;
    int64_t left = g->end_ms - now_ms;
    return left > 0 ? left : 0;
}

GameErr game_move(Game *g, uint32_t user, int tx, int ty, int64_t now_ms) {
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    if (!gm_step_ok(pl->x, pl->y, tx, ty)) return GE_E_BAD_MOVE;
    if (now_ms - pl->last_move_ms < g->p.move_cooldown_ms) return GE_E_COOLDOWN;
    pl->x = (uint8_t)tx; pl->y = (uint8_t)ty;
    pl->last_move_ms = now_ms;
    pl->quiz_session = 0;                                                   /* rời mỏ: phiên trả lời đang mở bị hủy */
    g->version++;
    return GE_OK;
}

GameErr game_interact(Game *g, uint32_t user, int res, int64_t now_ms, GameQuiz *out) {
    (void)now_ms;
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    if (res < 0 || res >= GE_MINE_RES) return GE_E_BAD_RES;
    int site = gm_site_at(pl->x, pl->y);
    if (site < 0 || gm_sites[site].kind != GM_MINE) return GE_E_NO_MINE;
    int mine = gm_sites[site].index, t = pl->team - 1;
    if (g->right[t][mine][res].held) return GE_E_HAVE_RIGHT;
    if (g->rights_count[t] >= GE_MAX_RIGHTS_PER_TEAM) return GE_E_RIGHT_LIMIT;
    const Question *q = qbank_find(g->bank, g->mine_q[mine][res]);
    if (!q) return GE_E_BAD_RES;
    pl->quiz_session = g->next_session++;                                   /* phiên mới thay phiên cũ (nếu có) */
    pl->quiz_mine = (uint8_t)mine; pl->quiz_res = (uint8_t)res;
    out->question = q; out->session = pl->quiz_session; out->mine = (uint8_t)mine; out->res = (uint8_t)res;
    return GE_OK;
}

GameErr game_answer(Game *g, uint32_t user, uint32_t session, int choice, int64_t now_ms, GameAnswer *out) {
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    if (!session || pl->quiz_session != session) return GE_E_NO_QUIZ;       /* chưa được cấp, của người khác, hoặc đã dùng */
    if (choice < 0 || choice > 3) return GE_E_BAD_CHOICE;                    /* không đóng phiên */
    int mine = pl->quiz_mine, res = pl->quiz_res, t = pl->team - 1;
    const Question *q = qbank_find(g->bank, g->mine_q[mine][res]);
    pl->quiz_session = 0;                                                    /* phiên chỉ dùng được một lần */
    out->mine = (uint8_t)mine; out->res = (uint8_t)res; out->granted = false;
    out->correct = q && choice == q->correct;
    if (!out->correct) {                                                     /* sai: đổi sang câu khác để không thử lại đáp án cũ */
        const Question *nq = pick_question(g, q ? q->diff : QB_EASY);
        if (nq) g->mine_q[mine][res] = nq->id;
        return GE_OK;
    }
    GameRight *rt = &g->right[t][mine][res];
    if (rt->held) return GE_OK;                                              /* đồng đội đã có quyền: không cấp trùng */
    if (g->rights_count[t] >= GE_MAX_RIGHTS_PER_TEAM) return GE_E_RIGHT_LIMIT;
    rt->held = true;
    rt->since_ms = now_ms;
    g->rights_count[t]++;
    g->version++;
    out->granted = true;
    return GE_OK;
}

void game_set_connected(Game *g, uint32_t user, bool connected) {
    GamePlayer *pl = game_player(g, user);
    if (!pl || pl->connected == connected) return;
    pl->connected = connected;
    if (!connected) pl->quiz_session = 0;
    g->version++;
}

void game_rank(const Game *g, int order[LB_TEAMS]) { gp_rank(g->res, order); }

const char *game_err_text(GameErr e) {
    switch (e) {
    case GE_OK: return "ok";
    case GE_E_FINISHED: return "The match is over";
    case GE_E_NOT_PLAYER: return "You are not a player of this match";
    case GE_E_BAD_MOVE: return "Invalid move";
    case GE_E_COOLDOWN: return "Moving too fast";
    case GE_E_NO_MINE: return "There is no mine here";
    case GE_E_BAD_RES: return "Invalid resource";
    case GE_E_NO_QUIZ: return "No such quiz session";
    case GE_E_HAVE_RIGHT: return "Your team already mines this resource here";
    case GE_E_RIGHT_LIMIT: return "Your team reached the mining right limit";
    case GE_E_BAD_CHOICE: return "Invalid answer choice";
    }
    return "?";
}
