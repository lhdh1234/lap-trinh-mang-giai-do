/* Unit test Phase 5 (Castle & Combat): Item Catalog, lâu đài, quiz chiếm lâu đài, vàng, Shop, kho, phòng thủ, vũ khí, tranh chấp,
 * kết thúc trận và mã hóa message. Không socket; đồng hồ là đồng hồ giả (now_ms truyền vào) nên 30 giây/4 giờ chạy tức thì.
 * Mọi tình huống lỗi phải để state KHÔNG ĐỔI: dùng snap()/same() để so sánh nguyên trạng. */
#include "check.h"
#include "conquest/game.h"
#include "conquest/game_proto.h"
#include "conquest/protocol.h"
#include <string.h>

static QBank bank;
static void load_bank(void) {
    static bool loaded;
    if (loaded) return;
    char err[160];
    if (qbank_load(&bank, "assets/questions/questions.vi.txt", err, sizeof(err)) != 0) { printf("  không nạp được ngân hàng câu hỏi: %s\n", err); exit(2); }
    loaded = true;
}

#define A 11u   /* đội 1 */
#define B 22u   /* đội 2 */
#define A2 33u  /* đội 1, người thứ hai */
#define C 44u   /* đội 3 */
static GameMember mem[4] = { { A, 1, "alice" }, { B, 2, "bobby" }, { A2, 1, "carol" }, { C, 3, "dave" } };
#define T0 1000
#define TICK 30000

static void new_game_p(Game *g, int64_t match_ms) {
    load_bank();
    GameParams p;
    game_params_default(&p);
    p.move_cooldown_ms = 0;
    if (match_ms > 0) p.match_ms = match_ms;
    CHECK(game_init(g, &bank, &p, 9, 1234, T0, mem, 4) == 0);
}
static void new_game(Game *g) { new_game_p(g, 0); }
static void go(Game *g, uint32_t user, int site, int64_t now) {
    GamePlayer *pl = game_player(g, user);
    for (int guard = 0; pl->x != gm_sites[site].x && guard < 200; guard++) game_move(g, user, pl->x + (gm_sites[site].x > pl->x ? 1 : -1), pl->y, now);
    for (int guard = 0; pl->y != gm_sites[site].y && guard < 200; guard++) game_move(g, user, pl->x, pl->y + (gm_sites[site].y > pl->y ? 1 : -1), now);
}
static int site_of(int castle) { return GM_MINES + castle; }
/* Tới lâu đài, mở quiz, trả lời đúng. Trả về kết quả của game_answer (hoặc lỗi interact trong *ie). */
static GameErr capture(Game *g, uint32_t user, int castle, int64_t now, GameAnswer *a) {
    memset(a, 0, sizeof(*a));
    go(g, user, site_of(castle), now);
    GameQuiz q;
    GameErr e = game_interact(g, user, 0, now, &q);
    if (e != GE_OK) return e;
    return game_answer(g, user, q.session, qbank_find(g->bank, q.question->id)->correct, now, a);
}
static void give(Game *g, int team, uint32_t w, uint32_t s, uint32_t i, uint32_t gold) {
    g->res[team][RES_WOOD] = w; g->res[team][RES_STONE] = s; g->res[team][RES_IRON] = i; g->res[team][RES_GOLD] = gold;
}
/* Đội `team` (0..) chiếm lâu đài c ngay (fixture), bỏ qua quiz. */
static void own(Game *g, int c, int team, int64_t now) {
    g->castle[c].owner = (int8_t)team; g->castle[c].captured_ms = now; g->castle[c].version++;
}
static void set_def(Game *g, int c, int item) {
    g->castle[c].item = (int8_t)item; g->castle[c].def = item_catalog[item].power; g->castle[c].version++;
}
/* So sánh nguyên trạng: tài nguyên, kho, lâu đài (không so version toàn cục vì lệnh thất bại không được đổi nó). */
typedef struct { uint32_t res[LB_TEAMS][RES_COUNT], inv[LB_TEAMS][IT_COUNT], version; GameCastle castle[GM_CASTLES]; } Snap;
static Snap snap(const Game *g) {
    Snap s;
    memcpy(s.res, g->res, sizeof(s.res)); memcpy(s.inv, g->inv, sizeof(s.inv)); memcpy(s.castle, g->castle, sizeof(s.castle));
    s.version = g->version;
    return s;
}
static bool same(const Game *g, const Snap *s) {
    return !memcmp(s->res, g->res, sizeof(s->res)) && !memcmp(s->inv, g->inv, sizeof(s->inv)) &&
           !memcmp(s->castle, g->castle, sizeof(s->castle)) && s->version == g->version;
}

/* ---------------- Item Catalog ---------------- */
static void test_catalog(void) {
    static const struct { const char *name; int kind; uint32_t power, c[3]; } want[IT_COUNT] = {
        { "Fence", IT_DEFENSE, 200, { 200, 50, 0 } }, { "Wood Wall", IT_DEFENSE, 1000, { 1000, 100, 100 } },
        { "Stone Wall", IT_DEFENSE, 3000, { 200, 1000, 200 } }, { "Legend Wall", IT_DEFENSE, 8000, { 1000, 2000, 1000 } },
        { "Ballista", IT_WEAPON, 1000, { 1500, 0, 200 } }, { "Catapult", IT_WEAPON, 3000, { 400, 1500, 300 } },
        { "Cannon", IT_WEAPON, 8000, { 500, 2500, 1800 } } };
    CHECK(IT_COUNT == 7);
    for (int i = 0; i < IT_COUNT; i++) {
        const ItemDef *d = item_find(i);
        CHECK(d && d->id == i && d == &item_catalog[i] && !strcmp(d->name, want[i].name) && d->kind == want[i].kind && d->power == want[i].power);
        CHECK(d && d->cost[0] == want[i].c[0] && d->cost[1] == want[i].c[1] && d->cost[2] == want[i].c[2]);
    }
    CHECK(!item_find(-1) && !item_find(IT_COUNT) && !item_find(255));
}

/* ---------------- trạng thái lâu đài ban đầu ---------------- */
static void test_castle_initial(void) {
    Game g;
    new_game(&g);
    for (int c = 0; c < GM_CASTLES; c++) {
        const GameCastle *cs = &g.castle[c];
        const Question *q = qbank_find(&bank, cs->question);
        CHECK(cs->owner == -1 && cs->item == -1 && cs->def == GE_CASTLE_START_DEF && cs->def == 0 && cs->version >= 1);
        CHECK(q && q->diff == QB_HARD);
    }
    CHECK(game_castles_owned(&g, 0) == 0 && game_castles_owned(&g, 1) == 0 && game_castles_owned(&g, 2) == 0);
    for (int t = 0; t < LB_TEAMS; t++) for (int i = 0; i < IT_COUNT; i++) CHECK(g.inv[t][i] == 0);
}

/* ---------------- quiz & chiếm lâu đài ---------------- */
static void test_capture_flow(void) {
    Game g;
    new_game(&g);
    GameQuiz q;
    GameAnswer a;
    /* không chiếm từ xa: đứng giữa bản đồ, không ở lâu đài nào */
    CHECK(game_interact(&g, A, 0, T0, &q) == GE_E_NO_MINE);
    CHECK(game_answer(&g, A, 1, 0, T0, &a) == GE_E_NO_QUIZ);
    CHECK(g.castle[0].owner == -1);
    /* sai đáp án: không đổi chủ, câu hỏi bị thay, phiên đã dùng */
    go(&g, A, site_of(0), T0);
    CHECK(game_interact(&g, A, 0, T0, &q) == GE_OK && q.mine == site_of(0) && q.res == 0);
    uint16_t first = q.question->id;
    CHECK(first == g.castle[0].question && q.question->diff == QB_HARD);
    uint32_t ver = g.castle[0].version;
    CHECK(game_answer(&g, A, q.session, (q.question->correct + 1) % 4, T0, &a) == GE_OK && !a.correct && !a.captured);
    CHECK(g.castle[0].owner == -1 && g.castle[0].version == ver);
    CHECK(g.castle[0].question != first && qbank_find(&bank, g.castle[0].question)->diff == QB_HARD);
    CHECK(game_answer(&g, A, q.session, q.question->correct, T0, &a) == GE_E_NO_QUIZ);        /* phiên đã dùng, không chiếm lại bằng replay */
    CHECK(g.castle[0].owner == -1);
    /* đáp án ngoài khoảng: lỗi, không đóng phiên */
    CHECK(game_interact(&g, A, 0, T0, &q) == GE_OK);
    CHECK(game_answer(&g, A, q.session, 4, T0, &a) == GE_E_BAD_CHOICE && game_answer(&g, A, q.session, -1, T0, &a) == GE_E_BAD_CHOICE);
    /* đúng: chiếm, câu hỏi mới khác câu vừa dùng, version tăng */
    uint16_t used = q.question->id;
    ver = g.castle[0].version;
    CHECK(game_answer(&g, A, q.session, q.question->correct, T0 + 5, &a) == GE_OK && a.correct && a.captured && a.prev_owner == -1);
    CHECK(g.castle[0].owner == 0 && g.castle[0].version == ver + 1 && g.castle[0].question != used && g.castle[0].captured_ms == T0 + 5);
    CHECK(game_castles_owned(&g, 0) == 1);
    /* không chiếm lâu đài của chính đội mình (cả đồng đội) */
    CHECK(game_interact(&g, A, 0, T0, &q) == GE_E_OWN_CASTLE);
    go(&g, A2, site_of(0), T0);
    CHECK(game_interact(&g, A2, 0, T0, &q) == GE_E_OWN_CASTLE);
    /* đội khác chiếm lại khi không có phòng thủ; chủ cũ mất, đúng một chủ */
    CHECK(capture(&g, B, 0, T0 + 10, &a) == GE_OK && a.captured && a.prev_owner == 0);
    CHECK(g.castle[0].owner == 1 && game_castles_owned(&g, 0) == 0 && game_castles_owned(&g, 1) == 1);
    /* người không thuộc trận / trận chưa có */
    CHECK(game_interact(&g, 9999, 0, T0, &q) == GE_E_NOT_PLAYER);
}

/* Hai đội cùng có phiên cho một lâu đài, cùng trả lời đúng: server xử lý tuần tự, chỉ đúng một đội thắng; phiên kia bị vô hiệu. */
static void test_two_teams_race(void) {
    Game g;
    new_game(&g);
    GameQuiz qa, qb;
    GameAnswer a;
    go(&g, A, site_of(1), T0); go(&g, B, site_of(1), T0); go(&g, C, site_of(1), T0);
    CHECK(game_interact(&g, A, 0, T0, &qa) == GE_OK && game_interact(&g, B, 0, T0, &qb) == GE_OK);
    CHECK(qa.question->id == qb.question->id);
    CHECK(game_answer(&g, B, qb.session, qb.question->correct, T0 + 1, &a) == GE_OK && a.captured);     /* B đến trước */
    CHECK(game_answer(&g, A, qa.session, qa.question->correct, T0 + 2, &a) == GE_E_NO_QUIZ);            /* phiên của A bị hủy khi state đổi */
    CHECK(g.castle[1].owner == 1 && game_castles_owned(&g, 0) == 0);
    /* phiên cũ sau khi đổi chủ không dùng được, mở lại phải bắt đầu bằng câu hỏi mới */
    GameQuiz qa2;
    CHECK(game_interact(&g, A, 0, T0 + 3, &qa2) == GE_OK && qa2.question->id != qa.question->id && qa2.session != qa.session);
    CHECK(game_answer(&g, A, qa.session, qa.question->correct, T0 + 3, &a) == GE_E_NO_QUIZ);
}

/* Phiên quiz mở rồi chủ lâu đài xây phòng thủ: phiên của đối phương hết hiệu lực; mở lại gặp DEFENDED. */
static void test_stale_quiz_after_defense(void) {
    Game g;
    new_game(&g);
    GameQuiz q;
    GameAnswer a;
    own(&g, 0, 0, T0);
    g.inv[0][IT_FENCE] = 1;
    go(&g, B, site_of(0), T0); go(&g, A, site_of(0), T0);
    CHECK(game_interact(&g, B, 0, T0, &q) == GE_OK);
    GameBuild b;
    CHECK(game_build(&g, A, IT_FENCE, T0 + 1, &b) == GE_OK && b.def == 200);
    CHECK(game_answer(&g, B, q.session, q.question->correct, T0 + 2, &a) == GE_E_NO_QUIZ);
    CHECK(g.castle[0].owner == 0 && g.castle[0].def == 200);                                          /* không bỏ qua phòng thủ bằng quiz */
    CHECK(game_interact(&g, B, 0, T0 + 3, &q) == GE_E_DEFENDED);
    /* vũ khí phá phòng thủ làm phiên đang mở của người khác (đội C) hết hiệu lực dù nó mở trước đó khi chưa có phòng thủ là không thể: kiểm tra phá + mở lại */
    g.inv[1][IT_BALLISTA] = 1;
    GameAttack at;
    CHECK(game_attack(&g, B, IT_BALLISTA, T0 + 4, &at) == GE_OK && at.destroyed);
    CHECK(game_interact(&g, B, 0, T0 + 5, &q) == GE_OK);                                              /* đã hết phòng thủ nên mở được quiz */
    /* chủ xây lại trong lúc B đang trả lời: phiên bị hủy, B không chiếm được */
    g.inv[0][IT_WOOD_WALL] = 1;
    CHECK(game_build(&g, A, IT_WOOD_WALL, T0 + 6, &b) == GE_OK);
    CHECK(game_answer(&g, B, q.session, q.question->correct, T0 + 7, &a) == GE_E_NO_QUIZ && g.castle[0].owner == 0);
    /* ngắt kết nối hủy phiên đang mở */
    g.castle[0].item = -1; g.castle[0].def = 0; g.castle[0].version++;
    CHECK(game_interact(&g, B, 0, T0 + 8, &q) == GE_OK);
    game_set_connected(&g, B, false);
    CHECK(game_answer(&g, B, q.session, q.question->correct, T0 + 9, &a) == GE_E_NO_QUIZ && g.castle[0].owner == 0);
}

/* ---------------- vàng ---------------- */
static void test_gold(void) {
    Game g;
    new_game(&g);
    GameAdv adv;
    /* lâu đài trung lập: không sinh vàng */
    game_advance(&g, T0 + TICK, &adv);
    CHECK(adv.ticks == 1 && g.res[0][RES_GOLD] == 0 && g.res[1][RES_GOLD] == 0 && g.res[2][RES_GOLD] == 0);
    /* 1 lâu đài = +5, 2 = +10, 3 = +15 mỗi tick */
    own(&g, 0, 0, T0 + TICK + 1);
    game_advance(&g, T0 + 2 * TICK, &adv);
    CHECK(g.res[0][RES_GOLD] == 5 && g.res[1][RES_GOLD] == 0);
    own(&g, 1, 0, T0 + 2 * TICK + 1);
    game_advance(&g, T0 + 3 * TICK, &adv);
    CHECK(g.res[0][RES_GOLD] == 5 + 10);
    own(&g, 2, 0, T0 + 3 * TICK + 1);
    game_advance(&g, T0 + 4 * TICK, &adv);
    CHECK(g.res[0][RES_GOLD] == 5 + 10 + 15);
    /* chủ mới hưởng vàng từ tick SAU khi chiếm; không hồi tố cho chủ mới, chủ cũ không nhận thêm */
    uint32_t a0 = g.res[0][RES_GOLD];
    own(&g, 0, 1, T0 + 4 * TICK + 10);
    game_advance(&g, T0 + 5 * TICK, &adv);
    CHECK(g.res[1][RES_GOLD] == 5 && g.res[0][RES_GOLD] == a0 + 10);
    /* tick muộn: trả bù đúng từng tick, không nhân đôi, không bỏ sót */
    uint32_t b0 = g.res[1][RES_GOLD], a1 = g.res[0][RES_GOLD];
    game_advance(&g, T0 + 8 * TICK + 7, &adv);
    CHECK(adv.ticks == 3 && g.res[1][RES_GOLD] == b0 + 15 && g.res[0][RES_GOLD] == a1 + 30);
    game_advance(&g, T0 + 8 * TICK + 7, &adv);                                                        /* gọi lại cùng thời điểm: không trả thêm */
    CHECK(adv.ticks == 0 && g.res[1][RES_GOLD] == b0 + 15);
    /* chiếm đúng tại thời điểm tick: lâu đài chiếm tại tick_ms chưa kịp (captured_ms <= tick_ms thì được tính) */
    Game h;
    new_game(&h);
    CHECK(h.next_tick_ms == T0 + TICK);
    own(&h, 0, 0, T0 + TICK);                                                                         /* chiếm đúng mốc tick */
    game_advance(&h, T0 + TICK, &adv);
    CHECK(h.res[0][RES_GOLD] == 5);
    own(&h, 1, 0, T0 + 2 * TICK + 1);                                                                 /* chiếm sau mốc: chưa có vàng tick đó */
    game_advance(&h, T0 + 2 * TICK + 2, &adv);
    CHECK(h.res[0][RES_GOLD] == 5 + 5);
}

/* Hết giờ: trả đủ các tick hợp lệ, rồi đóng băng; không vàng/tài nguyên sau hạn; MATCH_FINISHED chỉ báo một lần. */
static void test_match_end(void) {
    Game g;
    new_game_p(&g, 100000);                                                                           /* tick ở 30/60/90 s, hết giờ ở 100 s */
    own(&g, 0, 0, T0);
    own(&g, 1, 1, T0);
    GameAdv adv;
    game_advance(&g, T0 + 99999, &adv);
    CHECK(adv.ticks == 3 && !adv.finished_now && g.res[0][RES_GOLD] == 15 && g.res[1][RES_GOLD] == 15);
    game_advance(&g, T0 + 100000, &adv);
    CHECK(adv.finished_now && g.state == GS_FINISHED && g.res[0][RES_GOLD] == 15);
    Snap s = snap(&g);
    game_advance(&g, T0 + 100000 + 10 * TICK, &adv);                                                  /* sau hạn: không tick, không vàng, không báo lại */
    CHECK(adv.ticks == 0 && !adv.finished_now && same(&g, &s) && g.ticks_done == 3);
    /* mọi lệnh bị khóa */
    GameQuiz q; GameAnswer a; GameBuy by; GameBuild bd; GameAttack at;
    g.res[0][RES_WOOD] = 5000; g.inv[0][IT_BALLISTA] = 1; s = snap(&g);
    go(&g, A, site_of(1), T0);
    CHECK(game_buy(&g, A, IT_FENCE, 1, T0 + 100001, &by) == GE_E_FINISHED);
    CHECK(game_build(&g, A, IT_FENCE, T0 + 100001, &bd) == GE_E_FINISHED);
    CHECK(game_remove_defense(&g, A, T0 + 100001, &bd) == GE_E_FINISHED);
    CHECK(game_attack(&g, A, IT_BALLISTA, T0 + 100001, &at) == GE_E_FINISHED);
    CHECK(game_interact(&g, A, 0, T0 + 100001, &q) == GE_E_FINISHED);
    CHECK(game_answer(&g, A, 1, 0, T0 + 100001, &a) == GE_E_FINISHED);
    CHECK(same(&g, &s));
}

/* Xếp hạng vàng -> sắt -> đá -> gỗ; hòa hoàn toàn thì đội nhỏ hơn đứng trước (chính sách demo, ghi trong docs). */
static void test_ranking_castle(void) {
    Game g;
    new_game(&g);
    int o[LB_TEAMS];
    give(&g, 0, 999, 999, 999, 10); give(&g, 1, 1, 1, 1, 11); give(&g, 2, 0, 0, 0, 5);
    game_rank(&g, o);
    CHECK(o[0] == 1 && o[1] == 0 && o[2] == 2);                                                       /* vàng quyết định, không cộng điểm */
    give(&g, 0, 10, 10, 5, 7); give(&g, 1, 1, 99, 6, 7); give(&g, 2, 99, 99, 4, 7);
    game_rank(&g, o);
    CHECK(o[0] == 1 && o[1] == 0 && o[2] == 2);                                                       /* hòa vàng -> sắt */
    give(&g, 0, 1, 20, 5, 7); give(&g, 1, 9, 30, 5, 7); give(&g, 2, 99, 10, 5, 7);
    game_rank(&g, o);
    CHECK(o[0] == 1 && o[1] == 0 && o[2] == 2);                                                       /* hòa vàng, sắt -> đá */
    give(&g, 0, 5, 5, 5, 7); give(&g, 1, 9, 5, 5, 7); give(&g, 2, 7, 5, 5, 7);
    game_rank(&g, o);
    CHECK(o[0] == 1 && o[1] == 2 && o[2] == 0);                                                       /* hòa 3 tiêu chí đầu -> gỗ */
    give(&g, 0, 5, 5, 5, 7); give(&g, 1, 5, 5, 5, 7); give(&g, 2, 5, 5, 5, 7);
    game_rank(&g, o);
    CHECK(o[0] == 0 && o[1] == 1 && o[2] == 2);                                                       /* hòa hoàn toàn: theo số đội */
    /* số lâu đài không tham gia xếp hạng */
    give(&g, 0, 0, 0, 0, 5); give(&g, 1, 0, 0, 0, 6); give(&g, 2, 0, 0, 0, 0);
    own(&g, 0, 0, T0); own(&g, 1, 0, T0); own(&g, 2, 0, T0);
    game_rank(&g, o);
    CHECK(o[0] == 1 && o[1] == 0);
}

/* ---------------- Shop & kho ---------------- */
static void test_shop(void) {
    Game g;
    new_game(&g);
    GameBuy by;
    go(&g, A, site_of(0), T0);
    give(&g, 0, 100000, 100000, 100000, 0);
    /* mua đủ 7 vật phẩm, đúng giá, trừ nguyên tử */
    for (int i = 0; i < IT_COUNT; i++) {
        uint32_t w = g.res[0][RES_WOOD], s = g.res[0][RES_STONE], ir = g.res[0][RES_IRON];
        CHECK(game_buy(&g, A, i, 3, T0, &by) == GE_OK && by.item == i && by.qty == 3 && by.new_count == 3);
        CHECK(g.res[0][RES_WOOD] == w - 3 * item_catalog[i].cost[0] && g.res[0][RES_STONE] == s - 3 * item_catalog[i].cost[1] &&
              g.res[0][RES_IRON] == ir - 3 * item_catalog[i].cost[2] && g.inv[0][i] == 3);
    }
    CHECK(g.res[1][RES_WOOD] == 0 && g.inv[1][IT_FENCE] == 0);                                        /* đội khác không bị ảnh hưởng */
    CHECK(g.res[0][RES_GOLD] == 0);                                                                   /* vàng không dùng để mua trong demo */
    /* kho dùng chung theo đội: người thứ hai của đội 1 dùng được, đội 2 thì không */
    own(&g, 0, 0, T0);
    go(&g, A2, site_of(0), T0);
    GameBuild bd;
    CHECK(game_build(&g, A2, IT_FENCE, T0, &bd) == GE_OK && g.inv[0][IT_FENCE] == 2);
    go(&g, B, site_of(1), T0); own(&g, 1, 1, T0);
    CHECK(game_build(&g, B, IT_FENCE, T0, &bd) == GE_E_NO_ITEM);

    /* thất bại không đổi gì */
    new_game(&g);
    go(&g, A, site_of(0), T0);
    give(&g, 0, 1000, 100, 100, 3);
    Snap s = snap(&g);
    CHECK(game_buy(&g, A, -1, 1, T0, &by) == GE_E_BAD_ITEM && game_buy(&g, A, IT_COUNT, 1, T0, &by) == GE_E_BAD_ITEM && game_buy(&g, A, 255, 1, T0, &by) == GE_E_BAD_ITEM);
    CHECK(game_buy(&g, A, IT_FENCE, 0, T0, &by) == GE_E_BAD_QTY && game_buy(&g, A, IT_FENCE, GE_SHOP_MAX_QTY + 1, T0, &by) == GE_E_BAD_QTY);
    CHECK(game_buy(&g, A, IT_FENCE, 0xFFFFFFFFu, T0, &by) == GE_E_BAD_QTY);
    CHECK(same(&g, &s));
    CHECK(game_buy(&g, A, IT_LEGEND_WALL, 1, T0, &by) == GE_E_FUNDS && same(&g, &s));                 /* thiếu cả ba */
    CHECK(game_buy(&g, A, IT_BALLISTA, 1, T0, &by) == GE_E_FUNDS && same(&g, &s));                    /* đủ gỗ, thiếu sắt */
    give(&g, 0, 1000, 49, 0, 0); s = snap(&g);
    CHECK(game_buy(&g, A, IT_FENCE, 1, T0, &by) == GE_E_FUNDS && same(&g, &s));                       /* thiếu đúng 1 đá */
    give(&g, 0, 199, 50, 0, 0); s = snap(&g);
    CHECK(game_buy(&g, A, IT_FENCE, 1, T0, &by) == GE_E_FUNDS && same(&g, &s));                       /* thiếu đúng 1 gỗ */
    give(&g, 0, 200, 50, 0, 0);
    CHECK(game_buy(&g, A, IT_FENCE, 1, T0, &by) == GE_OK && g.res[0][RES_WOOD] == 0 && g.res[0][RES_STONE] == 0);  /* đủ chính xác: về đúng 0, không âm */
    CHECK(game_buy(&g, 9999, IT_FENCE, 1, T0, &by) == GE_E_NOT_PLAYER);
    /* phải đứng ở lâu đài (chính sách demo) */
    GamePlayer *pl = game_player(&g, A2);
    CHECK(gm_site_at(pl->x, pl->y) < 0);
    give(&g, 0, 1000, 1000, 1000, 0); s = snap(&g);
    CHECK(game_buy(&g, A2, IT_FENCE, 1, T0, &by) == GE_E_NO_CASTLE && same(&g, &s));
    /* giới hạn kho: không tràn */
    g.inv[0][IT_FENCE] = GE_INV_MAX; s = snap(&g);
    CHECK(game_buy(&g, A, IT_FENCE, 1, T0, &by) == GE_E_INV_FULL && same(&g, &s));
    g.inv[0][IT_FENCE] = GE_INV_MAX - 1;
    CHECK(game_buy(&g, A, IT_FENCE, 2, T0, &by) == GE_E_INV_FULL && g.inv[0][IT_FENCE] == GE_INV_MAX - 1);
    CHECK(game_buy(&g, A, IT_FENCE, 1, T0, &by) == GE_OK && g.inv[0][IT_FENCE] == GE_INV_MAX);
    /* tiền không đủ cho số lượng lớn: tích cost*qty không tràn số */
    give(&g, 0, 500u * 99 - 1, 2500u * 99, 1800u * 99, 0); g.inv[0][IT_CANNON] = 0; s = snap(&g);
    CHECK(game_buy(&g, A, IT_CANNON, 99, T0, &by) == GE_E_FUNDS && same(&g, &s));
}

/* Hai thành viên cùng đội mua đồng thời khi quỹ chỉ đủ cho một: server xử lý tuần tự nên đúng một lần thành công, không âm. */
static void test_shop_concurrent_same_team(void) {
    Game g;
    new_game(&g);
    go(&g, A, site_of(0), T0); go(&g, A2, site_of(1), T0);
    give(&g, 0, 250, 60, 0, 0);
    GameBuy by;
    GameErr e1 = game_buy(&g, A, IT_FENCE, 1, T0, &by);
    GameErr e2 = game_buy(&g, A2, IT_FENCE, 1, T0, &by);
    CHECK(e1 == GE_OK && e2 == GE_E_FUNDS);
    CHECK(g.inv[0][IT_FENCE] == 1 && g.res[0][RES_WOOD] == 50 && g.res[0][RES_STONE] == 10);
    /* mọi tổ hợp: tổng đã mua * giá <= quỹ ban đầu */
    for (int n = 0; n < 8; n++) {
        Game h;
        new_game(&h);
        go(&h, A, site_of(0), T0); go(&h, A2, site_of(1), T0);
        give(&h, 0, 1000, 100, 100, 0);
        int ok = 0;
        for (int k = 0; k < 6; k++) ok += game_buy(&h, (k + n) % 2 ? A : A2, IT_WOOD_WALL, 1, T0, &by) == GE_OK;
        CHECK(ok == 1 && h.inv[0][IT_WOOD_WALL] == 1 && h.res[0][RES_WOOD] == 0);
    }
}

/* ---------------- xây / phá bỏ phòng thủ ---------------- */
static void test_build_remove(void) {
    Game g;
    new_game(&g);
    GameBuild b;
    give(&g, 0, 0, 0, 0, 0);
    for (int i = 0; i < IT_COUNT; i++) g.inv[0][i] = 2;
    go(&g, A, site_of(0), T0);
    /* lâu đài trung lập / của đối phương: không xây được */
    Snap s = snap(&g);
    CHECK(game_build(&g, A, IT_FENCE, T0, &b) == GE_E_NOT_OWNER && same(&g, &s));
    own(&g, 0, 1, T0); s = snap(&g);
    CHECK(game_build(&g, A, IT_FENCE, T0, &b) == GE_E_NOT_OWNER && same(&g, &s));
    CHECK(game_remove_defense(&g, A, T0, &b) == GE_E_NOT_OWNER);
    own(&g, 0, 0, T0);
    /* ngoài lâu đài: không xây từ xa */
    go(&g, A2, 0, T0);
    CHECK(game_build(&g, A2, IT_FENCE, T0, &b) == GE_E_NO_CASTLE);
    /* vật phẩm không phải công trình / không tồn tại */
    s = snap(&g);
    CHECK(game_build(&g, A, IT_BALLISTA, T0, &b) == GE_E_BAD_ITEM && game_build(&g, A, 77, T0, &b) == GE_E_BAD_ITEM && game_build(&g, A, -1, T0, &b) == GE_E_BAD_ITEM);
    CHECK(same(&g, &s));
    /* chưa có phòng thủ để phá bỏ */
    CHECK(game_remove_defense(&g, A, T0, &b) == GE_E_NO_DEFENSE);
    /* xây đủ 4 loại lần lượt: DEF đúng catalog, tiêu thụ đúng 1 */
    static const uint32_t def[4] = { 200, 1000, 3000, 8000 };
    for (int i = 0; i < 4; i++) {
        uint32_t before = g.inv[0][i];
        CHECK(game_build(&g, A, i, T0, &b) == GE_OK && b.castle == 0 && b.item == i && b.def == def[i]);
        CHECK(g.castle[0].item == i && g.castle[0].def == def[i] && g.inv[0][i] == before - 1);
        /* không cộng dồn, không ghi đè, không nâng cấp bằng cách xây tiếp */
        s = snap(&g);
        for (int j = 0; j < 4; j++) CHECK(game_build(&g, A, j, T0, &b) == GE_E_HAS_DEFENSE);
        CHECK(same(&g, &s));
        /* phá bỏ: không hoàn lại */
        uint32_t inv_before[IT_COUNT];
        memcpy(inv_before, g.inv[0], sizeof(inv_before));
        uint32_t w = g.res[0][RES_WOOD];
        CHECK(game_remove_defense(&g, A, T0, &b) == GE_OK && b.item == i && b.def == 0);
        CHECK(g.castle[0].item == -1 && g.castle[0].def == 0 && !memcmp(inv_before, g.inv[0], sizeof(inv_before)) && g.res[0][RES_WOOD] == w);
    }
    /* hết vật phẩm */
    g.inv[0][IT_FENCE] = 0; s = snap(&g);
    CHECK(game_build(&g, A, IT_FENCE, T0, &b) == GE_E_NO_ITEM && same(&g, &s));
    /* đối thủ đứng cùng lâu đài không xây/phá bỏ được */
    go(&g, B, site_of(0), T0);
    g.inv[1][IT_FENCE] = 1;
    CHECK(game_build(&g, B, IT_FENCE, T0, &b) == GE_E_NOT_OWNER && g.inv[1][IT_FENCE] == 1);
}

/* ---------------- vũ khí & chiến đấu: ma trận 3 vũ khí x 4 phòng thủ ---------------- */
static void test_combat_matrix(void) {
    for (int w = IT_BALLISTA; w <= IT_CANNON; w++) {
        for (int d = IT_FENCE; d <= IT_LEGEND_WALL; d++) {
            Game g;
            new_game(&g);
            own(&g, 2, 1, T0);                                                                        /* chủ: đội 2 */
            set_def(&g, 2, d);
            g.inv[0][w] = 2;
            go(&g, A, site_of(2), T0);
            GameAttack at;
            uint32_t gold_b = g.res[1][RES_GOLD];
            bool expect = item_catalog[w].power >= item_catalog[d].power;
            CHECK(game_attack(&g, A, w, T0, &at) == GE_OK);
            CHECK(at.destroyed == expect && at.atk == item_catalog[w].power && at.def_before == item_catalog[d].power && at.castle == 2);
            CHECK(g.inv[0][w] == 1);                                                                  /* vũ khí dùng một lần, kể cả khi ATK < DEF (demo) */
            if (expect) CHECK(g.castle[2].def == 0 && g.castle[2].item == -1);
            else CHECK(g.castle[2].def == item_catalog[d].power && g.castle[2].item == d);            /* không giảm từng phần */
            CHECK(g.castle[2].owner == 1);                                                            /* phá phòng thủ KHÔNG tự chiếm */
            CHECK(g.res[1][RES_GOLD] == gold_b);
        }
    }
    /* các trường hợp ATK == DEF theo catalog */
    static const int eq[3][2] = { { IT_BALLISTA, IT_WOOD_WALL }, { IT_CATAPULT, IT_STONE_WALL }, { IT_CANNON, IT_LEGEND_WALL } };
    for (int i = 0; i < 3; i++) {
        Game g;
        new_game(&g);
        own(&g, 0, 1, T0); set_def(&g, 0, eq[i][1]); g.inv[0][eq[i][0]] = 1;
        go(&g, A, site_of(0), T0);
        GameAttack at;
        CHECK(item_catalog[eq[i][0]].power == item_catalog[eq[i][1]].power);
        CHECK(game_attack(&g, A, eq[i][0], T0, &at) == GE_OK && at.destroyed && g.castle[0].def == 0 && g.inv[0][eq[i][0]] == 0);
    }
}

static void test_attack_rules(void) {
    Game g;
    new_game(&g);
    GameAttack at;
    GameQuiz q;
    GameAnswer a;
    own(&g, 0, 1, T0); set_def(&g, 0, IT_STONE_WALL);
    g.inv[0][IT_BALLISTA] = 1; g.inv[0][IT_CATAPULT] = 1; g.inv[0][IT_FENCE] = 1;
    Snap s = snap(&g);
    /* không tấn công từ xa */
    CHECK(game_attack(&g, A, IT_BALLISTA, T0, &at) == GE_E_NO_CASTLE && same(&g, &s));
    go(&g, A, site_of(0), T0); s = snap(&g);
    /* vật phẩm không phải vũ khí / không tồn tại */
    CHECK(game_attack(&g, A, IT_FENCE, T0, &at) == GE_E_BAD_ITEM && game_attack(&g, A, 50, T0, &at) == GE_E_BAD_ITEM && game_attack(&g, A, -3, T0, &at) == GE_E_BAD_ITEM);
    /* chưa sở hữu vũ khí */
    CHECK(game_attack(&g, A, IT_CANNON, T0, &at) == GE_E_NO_ITEM && same(&g, &s));
    /* quiz khi đang có phòng thủ: không được */
    CHECK(game_interact(&g, A, 0, T0, &q) == GE_E_DEFENDED && same(&g, &s));
    /* Ballista (1000) < Stone Wall (3000): vẫn tiêu thụ, tường nguyên vẹn */
    CHECK(game_attack(&g, A, IT_BALLISTA, T0, &at) == GE_OK && !at.destroyed && g.castle[0].def == 3000 && g.inv[0][IT_BALLISTA] == 0);
    CHECK(game_attack(&g, A, IT_BALLISTA, T0, &at) == GE_E_NO_ITEM);                                  /* hết vũ khí cuối */
    /* phá tường: chủ cũ giữ lâu đài, chưa chiếm */
    CHECK(game_attack(&g, A, IT_CATAPULT, T0, &at) == GE_OK && at.destroyed && g.castle[0].owner == 1 && g.castle[0].def == 0);
    CHECK(game_attack(&g, A, IT_CATAPULT, T0, &at) == GE_E_NO_DEFENSE);
    /* chủ cũ vẫn nhận vàng cho tới khi bị chiếm */
    GameAdv adv;
    game_advance(&g, T0 + TICK, &adv);
    CHECK(g.res[1][RES_GOLD] == 5 && g.res[0][RES_GOLD] == 0);
    /* sau khi phá: quiz mở được, chiếm xong vàng chuyển sang chủ mới */
    CHECK(capture(&g, A, 0, T0 + TICK + 1, &a) == GE_OK && a.captured && a.prev_owner == 1);
    game_advance(&g, T0 + 2 * TICK, &adv);
    CHECK(g.res[0][RES_GOLD] == 5 && g.res[1][RES_GOLD] == 5);
    /* không tấn công lâu đài của chính mình (cả khi đồng đội xây) */
    g.inv[0][IT_BALLISTA] = 1; set_def(&g, 0, IT_FENCE); s = snap(&g);
    CHECK(game_attack(&g, A, IT_BALLISTA, T0, &at) == GE_E_OWN_CASTLE && same(&g, &s));
    /* lâu đài trung lập (không phòng thủ): không có gì để tấn công, không tiêu thụ */
    go(&g, A, site_of(1), T0); s = snap(&g);
    CHECK(game_attack(&g, A, IT_BALLISTA, T0, &at) == GE_E_NO_DEFENSE && same(&g, &s));
}

/* Hai bên cùng tấn công/dùng vũ khí cuối: tuần tự, không nhân đôi vật phẩm, không phá hai lần. */
static void test_combat_races(void) {
    Game g;
    new_game(&g);
    GameAttack at;
    own(&g, 1, 2, T0); set_def(&g, 1, IT_FENCE);
    g.inv[0][IT_BALLISTA] = 1;                                                                        /* đội 1 chỉ có MỘT vũ khí, hai người cùng đội */
    go(&g, A, site_of(1), T0); go(&g, A2, site_of(1), T0);
    CHECK(game_attack(&g, A, IT_BALLISTA, T0, &at) == GE_OK && at.destroyed);
    CHECK(game_attack(&g, A2, IT_BALLISTA, T0, &at) == GE_E_NO_DEFENSE && g.inv[0][IT_BALLISTA] == 0);
    /* hai đội khác nhau cùng đánh một phòng thủ: đội đến sau gặp NO_DEFENSE và không mất vũ khí */
    new_game(&g);
    own(&g, 1, 2, T0); set_def(&g, 1, IT_FENCE);
    g.inv[0][IT_BALLISTA] = 1; g.inv[1][IT_BALLISTA] = 1;
    go(&g, A, site_of(1), T0); go(&g, B, site_of(1), T0);
    CHECK(game_attack(&g, A, IT_BALLISTA, T0, &at) == GE_OK && at.destroyed);
    CHECK(game_attack(&g, B, IT_BALLISTA, T0, &at) == GE_E_NO_DEFENSE && g.inv[1][IT_BALLISTA] == 1);
    /* phá xong, hai đội cùng trả lời quiz: chỉ một chủ */
    GameQuiz qa, qb;
    GameAnswer a;
    CHECK(game_interact(&g, A, 0, T0, &qa) == GE_OK && game_interact(&g, B, 0, T0, &qb) == GE_OK);
    CHECK(game_answer(&g, A, qa.session, qa.question->correct, T0, &a) == GE_OK && a.captured);
    CHECK(game_answer(&g, B, qb.session, qb.question->correct, T0, &a) == GE_E_NO_QUIZ);
    CHECK(g.castle[1].owner == 0 && game_castles_owned(&g, 1) == 0);
    /* chủ xây lại ngay sau khi bị phá, trước khi đối phương mở quiz: quiz bị chặn */
    new_game(&g);
    own(&g, 0, 1, T0); set_def(&g, 0, IT_FENCE);
    g.inv[0][IT_BALLISTA] = 1; g.inv[1][IT_FENCE] = 1;
    go(&g, A, site_of(0), T0); go(&g, B, site_of(0), T0);
    CHECK(game_attack(&g, A, IT_BALLISTA, T0, &at) == GE_OK && at.destroyed);
    GameBuild bd;
    CHECK(game_build(&g, B, IT_FENCE, T0, &bd) == GE_OK);
    CHECK(game_interact(&g, A, 0, T0, &qa) == GE_E_DEFENDED && g.castle[0].owner == 1);
}

/* Ngắt kết nối không tạo/nhân đôi vật phẩm; kho thuộc đội và còn nguyên khi người mua ngắt. */
static void test_disconnect_keeps_inventory(void) {
    Game g;
    new_game(&g);
    GameBuy by;
    go(&g, A, site_of(0), T0);
    give(&g, 0, 1000, 1000, 1000, 0);
    CHECK(game_buy(&g, A, IT_FENCE, 2, T0, &by) == GE_OK);
    Snap s = snap(&g);
    game_set_connected(&g, A, false);
    CHECK(!memcmp(s.inv, g.inv, sizeof(s.inv)) && !memcmp(s.res, g.res, sizeof(s.res)));
    game_set_connected(&g, A, true);
    game_set_connected(&g, A, true);
    CHECK(g.inv[0][IT_FENCE] == 2);
    own(&g, 0, 0, T0);
    GameBuild bd;
    CHECK(game_build(&g, A, IT_FENCE, T0, &bd) == GE_OK && g.inv[0][IT_FENCE] == 1);
}

/* ---------------- mã hóa message Phase 5 ---------------- */
static void test_codecs(void) {
    uint8_t buf[2048];
    size_t n;
    GpCatalog c, c2;
    memset(&c, 0, sizeof(c));
    c.n = IT_COUNT;
    for (int i = 0; i < IT_COUNT; i++) {
        c.it[i].id = item_catalog[i].id; c.it[i].kind = item_catalog[i].kind; c.it[i].power = item_catalog[i].power;
        memcpy(c.it[i].cost, item_catalog[i].cost, sizeof(c.it[i].cost));
        snprintf(c.it[i].name, sizeof(c.it[i].name), "%s", item_catalog[i].name);
    }
    n = gp_pack_catalog(buf, sizeof(buf), &c);
    CHECK(n > 0 && cq_payload_valid(CQ_ITEM_CATALOG, buf, n) && gp_unpack_catalog(buf, n, &c2) && c2.n == IT_COUNT);
    CHECK(!strcmp(c2.it[6].name, "Cannon") && c2.it[6].power == 8000 && c2.it[6].cost[2] == 1800 && c2.it[0].kind == IT_DEFENSE && c2.it[4].kind == IT_WEAPON);
    CHECK(!gp_unpack_catalog(buf, n - 1, &c2) && !gp_unpack_catalog(buf, 0, &c2) && gp_pack_catalog(buf, 5, &c) == 0);
    uint8_t bad[2048];
    memcpy(bad, buf, n); bad[0] = 0;
    CHECK(!gp_unpack_catalog(bad, n, &c2));                                                           /* n = 0 hoặc không khớp độ dài */

    int item, qty;
    n = gp_pack_buy_request(buf, sizeof(buf), 3, 12);
    CHECK(n == 3 && cq_payload_valid(CQ_SHOP_BUY_REQUEST, buf, n) && gp_unpack_buy_request(buf, n, &item, &qty) && item == 3 && qty == 12);
    CHECK(!gp_unpack_buy_request(buf, 2, &item, &qty));
    GpBuyResult br = { 4, 5, 77 }, br2;
    n = gp_pack_buy_result(buf, sizeof(buf), &br);
    CHECK(n == 7 && cq_payload_valid(CQ_SHOP_BUY_RESULT, buf, n) && gp_unpack_buy_result(buf, n, &br2) && br2.item == 4 && br2.qty == 5 && br2.new_count == 77);
    GpInventory iv, iv2;
    memset(&iv, 0, sizeof(iv));
    iv.n = IT_COUNT;
    for (int i = 0; i < IT_COUNT; i++) iv.count[i] = (uint32_t)(i * 1000 + 1);
    n = gp_pack_inventory(buf, sizeof(buf), &iv);
    CHECK(n == 1 + 4 * IT_COUNT && cq_payload_valid(CQ_INVENTORY_STATE, buf, n) && gp_unpack_inventory(buf, n, &iv2) && iv2.n == IT_COUNT && iv2.count[6] == 6001);
    CHECK(!gp_unpack_inventory(buf, n - 1, &iv2));
    GpBuildResult bd = { 2, 3, 8000 }, bd2;
    n = gp_pack_build_result(buf, sizeof(buf), &bd);
    CHECK(n == 6 && cq_payload_valid(CQ_DEFENSE_BUILD_RESULT, buf, n) && gp_unpack_build_result(buf, n, &bd2) && bd2.castle == 2 && bd2.item == 3 && bd2.def == 8000);
    GpAttackResult at = { 1, 5, 1, 3000, 1000 }, at2;
    n = gp_pack_attack_result(buf, sizeof(buf), &at);
    CHECK(n == 11 && cq_payload_valid(CQ_ATTACK_RESULT, buf, n) && gp_unpack_attack_result(buf, n, &at2) && at2.destroyed == 1 && at2.atk == 3000 && at2.def_before == 1000);
    GpCastleUpdate cu = { 99, 2, 3, 0xFF, 0, 12, GP_CASTLE_CAPTURED }, cu2;
    n = gp_pack_castle_update(buf, sizeof(buf), &cu);
    CHECK(n == 16 && cq_payload_valid(CQ_CASTLE_STATE_UPDATED, buf, n) && gp_unpack_castle_update(buf, n, &cu2) && cu2.owner == 3 && cu2.item == 0xFF && cu2.reason == GP_CASTLE_CAPTURED && cu2.cversion == 12);
    CHECK(!gp_unpack_castle_update(buf, n - 1, &cu2));
    /* yêu cầu rỗng / sai độ dài bị từ chối ở tầng khung */
    CHECK(cq_payload_valid(CQ_DEFENSE_REMOVE_REQUEST, buf, 0) && !cq_payload_valid(CQ_DEFENSE_REMOVE_REQUEST, buf, 1));
    CHECK(cq_payload_valid(CQ_DEFENSE_BUILD_REQUEST, buf, 1) && !cq_payload_valid(CQ_DEFENSE_BUILD_REQUEST, buf, 0));
    CHECK(cq_payload_valid(CQ_ATTACK_REQUEST, buf, 1) && !cq_payload_valid(CQ_ATTACK_REQUEST, buf, 2));
    CHECK(!cq_payload_valid(CQ_SHOP_BUY_REQUEST, buf, 2) && !cq_payload_valid(CQ_SHOP_BUY_RESULT, buf, 8));

    /* snapshot có 3 lâu đài, kể cả owner/item/def */
    GpSnapshot s, s2;
    memset(&s, 0, sizeof(s));
    s.version = 5; s.state = 1; s.n = 0;
    s.castle[0] = (GpCastle){ 0, GP_NO_ITEM, 0, 1 };
    s.castle[1] = (GpCastle){ 2, 1, 1000, 4 };
    s.castle[2] = (GpCastle){ 3, 3, 8000, 9 };
    n = gp_pack_snapshot(buf, sizeof(buf), &s);
    CHECK(n > 0 && cq_payload_valid(CQ_GAME_SNAPSHOT, buf, n) && gp_unpack_snapshot(buf, n, &s2));
    CHECK(s2.castle[0].owner == 0 && s2.castle[0].item == GP_NO_ITEM && s2.castle[1].owner == 2 && s2.castle[1].def == 1000 && s2.castle[2].item == 3 && s2.castle[2].cversion == 9);
    CHECK(!gp_unpack_snapshot(buf, n - 1, &s2));
    /* MATCH_FINISHED mang số lâu đài mỗi đội */
    GpFinished f, f2;
    memset(&f, 0, sizeof(f));
    f.version = 9; f.ticks = 8; f.n = 3;
    for (int i = 0; i < 3; i++) { f.r[i].team = (uint8_t)i; f.r[i].castles = (uint8_t)(3 - i); f.r[i].res[3] = (uint32_t)(50 - i); }
    n = gp_pack_finished(buf, sizeof(buf), &f);
    CHECK(n == 9 + 3 * 18 && gp_unpack_finished(buf, n, &f2) && f2.r[0].castles == 3 && f2.r[2].castles == 1 && f2.r[1].res[3] == 49);
    /* QUIZ_DATA của lâu đài không có đáp án đúng: kích thước chỉ gồm câu hỏi + 4 phương án */
    Game g;
    new_game(&g);
    GameQuiz q;
    go(&g, A, site_of(0), T0);
    CHECK(game_interact(&g, A, 0, T0, &q) == GE_OK);
    GpQuiz gq;
    memset(&gq, 0, sizeof(gq));
    gq.session = q.session; gq.mine = q.mine; gq.res = q.res; gq.question_id = q.question->id;
    snprintf(gq.text, sizeof(gq.text), "%s", q.question->text);
    for (int i = 0; i < 4; i++) snprintf(gq.opt[i], sizeof(gq.opt[i]), "%s", q.question->opt[i]);
    n = gp_pack_quiz(buf, sizeof(buf), &gq);
    size_t expect = 4 + 1 + 1 + 2 + 1 + strlen(gq.text);
    for (int i = 0; i < 4; i++) expect += 1 + strlen(gq.opt[i]);
    CHECK(n == expect && gp_unpack_quiz(buf, n, &gq) && gq.mine == site_of(0));
    CHECK(!memmem(buf, n, q.question->explanation, strlen(q.question->explanation)));
}

int main(void) {
    RUN(test_catalog);
    RUN(test_castle_initial);
    RUN(test_capture_flow);
    RUN(test_two_teams_race);
    RUN(test_stale_quiz_after_defense);
    RUN(test_gold);
    RUN(test_match_end);
    RUN(test_ranking_castle);
    RUN(test_shop);
    RUN(test_shop_concurrent_same_team);
    RUN(test_build_remove);
    RUN(test_combat_matrix);
    RUN(test_attack_rules);
    RUN(test_combat_races);
    RUN(test_disconnect_keeps_inventory);
    RUN(test_codecs);
    TEST_END();
}
