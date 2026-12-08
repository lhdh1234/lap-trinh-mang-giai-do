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
static const Question *pick_question_excl(Game *g, QbDiff diff, uint16_t excl) {
    int best = -1, ties = 0;
    for (int i = 0; i < g->bank->n; i++) {
        const Question *q = &g->bank->q[i];
        if (q->diff != diff || q->id == excl || question_in_use(g, q->id)) continue;
        if (best < 0 || g->qused[i] < g->qused[best]) { best = i; ties = 1; }
        else if (g->qused[i] == g->qused[best] && rnd(g) % (uint32_t)(++ties) == 0) best = i;
    }
    if (best < 0) return NULL;
    g->qused[best]++;
    return &g->bank->q[best];
}

static const Question *pick_question(Game *g, QbDiff diff) { return pick_question_excl(g, diff, 0); }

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
        g->castle[c].item = -1;
        g->castle[c].def = GE_CASTLE_START_DEF;
        g->castle[c].version = 1;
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
    for (int c = 0; c < GM_CASTLES; c++) {                                  /* vàng: chỉ lâu đài ĐÃ có chủ tại thời điểm tick, không hồi tố */
        const GameCastle *cs = &g->castle[c];
        if (cs->owner >= 0 && cs->captured_ms <= tick_ms) g->res[cs->owner][RES_GOLD] = add_sat(g->res[cs->owner][RES_GOLD], GE_YIELD_GOLD);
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

/* Hủy phiên quiz của mọi người đang trả lời câu hỏi của lâu đài c (state lâu đài đổi). */
static void castle_changed(Game *g, int c) {
    g->castle[c].version++;
    g->version++;
    for (int i = 0; i < g->npl; i++)
        if (g->pl[i].quiz_session && g->pl[i].quiz_mine == GM_MINES + c) g->pl[i].quiz_session = 0;
}

static GameErr castle_interact(Game *g, GamePlayer *pl, int c, GameQuiz *out) {
    const GameCastle *cs = &g->castle[c];
    if (cs->owner == pl->team - 1) return GE_E_OWN_CASTLE;                  /* không chiếm lâu đài của chính đội mình */
    if (cs->def > 0) return GE_E_DEFENDED;                                  /* còn phòng thủ: phải phá bằng vũ khí, trả lời không đủ */
    const Question *q = qbank_find(g->bank, cs->question);
    if (!q) return GE_E_BAD_RES;
    pl->quiz_session = g->next_session++;
    pl->quiz_mine = (uint8_t)(GM_MINES + c); pl->quiz_res = 0; pl->quiz_cver = cs->version; pl->quiz_qid = q->id;
    out->question = q; out->session = pl->quiz_session; out->mine = pl->quiz_mine; out->res = 0;
    return GE_OK;
}

GameErr game_interact(Game *g, uint32_t user, int res, int64_t now_ms, GameQuiz *out) {
    (void)now_ms;
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    int site = gm_site_near(pl->x, pl->y, NULL);                            /* vùng tương tác (GE_INTERACT_RADIUS), địa điểm gần nhất */
    if (site >= 0 && gm_sites[site].kind == GM_CASTLE) return castle_interact(g, pl, gm_sites[site].index, out);
    if (res < 0 || res >= GE_MINE_RES) return GE_E_BAD_RES;
    if (site < 0 || gm_sites[site].kind != GM_MINE) return GE_E_NO_MINE;
    int mine = gm_sites[site].index, t = pl->team - 1;
    if (g->right[t][mine][res].held) return GE_E_HAVE_RIGHT;
    if (g->rights_count[t] >= GE_MAX_RIGHTS_PER_TEAM) return GE_E_RIGHT_LIMIT;
    const Question *q = qbank_find(g->bank, g->mine_q[mine][res]);
    if (!q) return GE_E_BAD_RES;
    pl->quiz_session = g->next_session++;                                   /* phiên mới thay phiên cũ (nếu có) */
    pl->quiz_mine = (uint8_t)mine; pl->quiz_res = (uint8_t)res; pl->quiz_qid = q->id;
    out->question = q; out->session = pl->quiz_session; out->mine = (uint8_t)mine; out->res = (uint8_t)res;
    return GE_OK;
}

static GameErr castle_answer(Game *g, GamePlayer *pl, int c, int choice, int64_t now_ms, GameAnswer *out) {
    GameCastle *cs = &g->castle[c];
    int t = pl->team - 1;
    const Question *q = qbank_find(g->bank, pl->quiz_qid);                  /* chấm theo câu hỏi ĐÃ cấp cho phiên này */
    pl->quiz_session = 0;                                                   /* một lần dùng */
    out->mine = (uint8_t)(GM_MINES + c); out->res = 0; out->granted = false; out->captured = false; out->prev_owner = cs->owner;
    if (cs->version != pl->quiz_cver || cs->owner == t || cs->def > 0) return GE_E_STALE;   /* điều kiện đã đổi: kiểm tra lại, không chiếm */
    out->correct = q && choice == q->correct;
    if (!out->correct) {
        const Question *nq = pick_question_excl(g, QB_HARD, pl->quiz_qid);
        if (nq) { cs->question = nq->id; cs->qgen++; }
        return GE_OK;
    }
    cs->owner = (int8_t)t;                                                  /* đúng và vẫn hợp lệ: đổi chủ (đúng một đội, theo thứ tự xử lý của server) */
    cs->captured_ms = now_ms;
    const Question *nq = pick_question_excl(g, QB_HARD, pl->quiz_qid);      /* câu mới khác câu vừa dùng để chiếm */
    if (nq) { cs->question = nq->id; cs->qgen++; }
    castle_changed(g, c);
    out->captured = true;
    return GE_OK;
}

GameErr game_answer(Game *g, uint32_t user, uint32_t session, int choice, int64_t now_ms, GameAnswer *out) {
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    if (!session || pl->quiz_session != session) return GE_E_NO_QUIZ;       /* chưa được cấp, của người khác, hoặc đã dùng */
    if (choice < 0 || choice > 3) return GE_E_BAD_CHOICE;                    /* không đóng phiên */
    if (pl->quiz_mine >= GM_MINES) return castle_answer(g, pl, pl->quiz_mine - GM_MINES, choice, now_ms, out);
    int mine = pl->quiz_mine, res = pl->quiz_res, t = pl->team - 1;
    const Question *q = qbank_find(g->bank, pl->quiz_qid);                  /* câu hỏi đã cấp cho phiên này, kể cả khi người khác vừa làm nó bị thay */
    pl->quiz_session = 0;                                                    /* phiên chỉ dùng được một lần */
    out->mine = (uint8_t)mine; out->res = (uint8_t)res; out->granted = false; out->captured = false; out->prev_owner = -1;
    out->correct = q && choice == q->correct;
    if (!out->correct) {                                                     /* sai: đổi sang câu khác để không thử lại đáp án cũ */
        const Question *nq = pick_question(g, q ? q->diff : QB_EASY);
        if (nq && g->mine_q[mine][res] == pl->quiz_qid) g->mine_q[mine][res] = nq->id;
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

int game_castles_owned(const Game *g, int team) {
    int n = 0;
    for (int c = 0; c < GM_CASTLES; c++) if (g->castle[c].owner == team) n++;
    return n;
}

/* Lâu đài đang đứng, hoặc -1. */
static int castle_here(const GamePlayer *pl) {
    int site = gm_site_near(pl->x, pl->y, NULL);
    return site >= 0 && gm_sites[site].kind == GM_CASTLE ? gm_sites[site].index : -1;
}

GameErr game_buy(Game *g, uint32_t user, int item, uint32_t qty, int64_t now_ms, GameBuy *out) {
    (void)now_ms;
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    const ItemDef *it = item_find(item);
    if (!it) return GE_E_BAD_ITEM;
    if (qty < 1 || qty > GE_SHOP_MAX_QTY) return GE_E_BAD_QTY;
    if (GE_SHOP_AT_CASTLE && castle_here(pl) < 0) return GE_E_NO_CASTLE;
    int t = pl->team - 1;
    if ((uint64_t)g->inv[t][item] + qty > GE_INV_MAX) return GE_E_INV_FULL;
    for (int k = 0; k < 3; k++) if ((uint64_t)it->cost[k] * qty > g->res[t][k]) return GE_E_FUNDS;     /* kiểm tra hết TRƯỚC khi trừ */
    for (int k = 0; k < 3; k++) g->res[t][k] -= it->cost[k] * qty;
    g->inv[t][item] += qty;
    g->version++;
    out->item = (uint8_t)item; out->qty = qty; out->new_count = g->inv[t][item];
    return GE_OK;
}

GameErr game_build(Game *g, uint32_t user, int item, int64_t now_ms, GameBuild *out) {
    (void)now_ms;
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    const ItemDef *it = item_find(item);
    if (!it || it->kind != IT_DEFENSE) return GE_E_BAD_ITEM;
    int c = castle_here(pl), t = pl->team - 1;
    if (c < 0) return GE_E_NO_CASTLE;
    GameCastle *cs = &g->castle[c];
    if (cs->owner != t) return GE_E_NOT_OWNER;                              /* trung lập hoặc của đối phương */
    if (cs->item >= 0) return GE_E_HAS_DEFENSE;                             /* không ghi đè, không cộng dồn */
    if (g->inv[t][item] == 0) return GE_E_NO_ITEM;
    g->inv[t][item]--;
    cs->item = (int8_t)item; cs->def = it->power;
    castle_changed(g, c);
    out->castle = (uint8_t)c; out->item = (uint8_t)item; out->def = cs->def;
    return GE_OK;
}

GameErr game_remove_defense(Game *g, uint32_t user, int64_t now_ms, GameBuild *out) {
    (void)now_ms;
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    int c = castle_here(pl), t = pl->team - 1;
    if (c < 0) return GE_E_NO_CASTLE;
    GameCastle *cs = &g->castle[c];
    if (cs->owner != t) return GE_E_NOT_OWNER;
    if (cs->item < 0) return GE_E_NO_DEFENSE;
    out->castle = (uint8_t)c; out->item = (uint8_t)cs->item; out->def = 0;
    cs->item = -1; cs->def = 0;                                             /* không hoàn lại vật phẩm */
    castle_changed(g, c);
    return GE_OK;
}

GameErr game_attack(Game *g, uint32_t user, int weapon, int64_t now_ms, GameAttack *out) {
    (void)now_ms;
    GamePlayer *pl = game_player(g, user);
    if (!pl) return GE_E_NOT_PLAYER;
    if (g->state != GS_RUNNING) return GE_E_FINISHED;
    const ItemDef *it = item_find(weapon);
    if (!it || it->kind != IT_WEAPON) return GE_E_BAD_ITEM;
    int c = castle_here(pl), t = pl->team - 1;
    if (c < 0) return GE_E_NO_CASTLE;
    GameCastle *cs = &g->castle[c];
    if (cs->owner == t) return GE_E_OWN_CASTLE;
    if (cs->def == 0) return GE_E_NO_DEFENSE;                               /* không có gì để phá (kể cả lâu đài trung lập) */
    if (g->inv[t][weapon] == 0) return GE_E_NO_ITEM;
    out->castle = (uint8_t)c; out->weapon = (uint8_t)weapon; out->atk = it->power; out->def_before = cs->def;
    out->destroyed = it->power >= cs->def;                                  /* ATK >= DEF; DEF không bao giờ bị giảm từng phần */
    if (out->destroyed || GE_WEAPON_SPENT_ON_FAIL) { g->inv[t][weapon]--; g->version++; }
    if (out->destroyed) { cs->item = -1; cs->def = 0; castle_changed(g, c); }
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
    case GE_E_NO_CASTLE: return "You are not standing at a castle";
    case GE_E_OWN_CASTLE: return "This castle already belongs to your team";
    case GE_E_DEFENDED: return "The castle is defended: destroy its defence first";
    case GE_E_NO_DEFENSE: return "There is no defence here";
    case GE_E_NO_ITEM: return "Your team does not own that item";
    case GE_E_FUNDS: return "Not enough resources";
    case GE_E_HAS_DEFENSE: return "The castle already has a defence: remove it first";
    case GE_E_NOT_OWNER: return "Your team does not own this castle";
    case GE_E_BAD_ITEM: return "Invalid item";
    case GE_E_BAD_QTY: return "Invalid quantity";
    case GE_E_INV_FULL: return "Inventory limit reached";
    case GE_E_STALE: return "The castle changed: the quiz is no longer valid";
    }
    return "?";
}
