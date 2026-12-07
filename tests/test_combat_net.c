/* Integration tests Phase 5 (Castle & Combat) over REAL TCP: cq_server thật + client thật (cùng client model với Terminal UI).
 * Thời gian được tăng tốc bằng tham số server --tick-ms/--match-ms/--move-cooldown-ms (không có lệnh cheat trong giao thức):
 * tài nguyên có được bằng cách khai thác thật (quiz thật) rồi chờ các tick ngắn. Binary server: $CQ_SERVER_BIN hoặc build/cq_server. */
#include "net_harness.h"

#define TICK_MS 40
#define MATCH_MS 14000

static Srv start_combat_server(void) {
    char args[160];
    snprintf(args, sizeof(args), "--tick-ms %d --match-ms %d --move-cooldown-ms 0", TICK_MS, MATCH_MS);
    return srv_start(args);
}

typedef struct { int castle, owner; } COwn;
static int p_castle_owner(const Client *c, void *a) { const COwn *o = a; return c->have_snapshot && c->snap.castle[o->castle].owner == o->owner; }
typedef struct { int castle, item; uint32_t def; } CDef;
static int p_castle_def(const Client *c, void *a) {
    const CDef *d = a;
    return c->have_snapshot && c->snap.castle[d->castle].item == d->item && c->snap.castle[d->castle].def == d->def;
}
typedef struct { int item; uint32_t n; } InvArg;
static int p_inv(const Client *c, void *a) { const InvArg *i = a; return c->have_inventory && c->inventory.count[i->item] == i->n; }
static int p_catalog(const Client *c, void *a) { (void)a; return c->have_catalog && c->have_inventory && c->have_snapshot; }

static int correct_of(const Client *c) { const Question *q = qbank_find(&g_bank, c->quiz.question_id); return q ? q->correct : -1; }
/* Mở quiz ở vị trí hiện tại; trả lời đúng. Trả về status của QUIZ_RESULT (-1 nếu lỗi). */
static int solve(Client *c, int res) {
    if (call(c, cl_interact(c, res)) != CQ_QUIZ_DATA) return -1;
    if (call(c, cl_answer(c, correct_of(c))) != CQ_QUIZ_RESULT) return -1;
    return c->quiz_result.correct ? c->quiz_result.status : -2;
}
static bool goto_site(Client *c, int site) { return walk_to(c, gm_sites[site].x, gm_sites[site].y); }
static bool res_sane(const Client *c) {
    for (int t = 0; t < LB_TEAMS; t++) for (int k = 0; k < 4; k++) if (c->snap.res[t][k] >= GE_RES_MAX + 1u) return false;   /* tràn số âm sẽ lộ ra ở đây */
    return true;
}

/* Vòng chơi đầy đủ 12 bước: chiếm lâu đài -> vàng -> khai thác -> mua -> xây -> mua vũ khí -> tấn công -> phá phòng thủ -> quiz chiếm -> kết thúc. */
static void test_full_loop(void) {
    Srv s = start_combat_server();
    Client *cs[2];
    const int teams[2] = { 1, 2 };
    make_room(&s, cs, 2, "fl", "Loop", teams, true);
    call(cs[0], cl_start_match(cs[0]));
    CHECK(wait_all(cs, 2, p_match, NULL, 8000) && wait_all(cs, 2, p_snap, NULL, 3000));
    CHECK(wait_all(cs, 2, p_catalog, NULL, 3000));
    Client *a = cs[0], *b = cs[1];
    /* catalog đến từ server và khớp bảng giá yêu cầu (client không có bản sao riêng) */
    for (int i = 0; i < 2; i++) {
        const Client *c = cs[i];
        CHECK(c->catalog.n == IT_COUNT && !strcmp(c->catalog.it[0].name, "Fence") && c->catalog.it[0].power == 200 && c->catalog.it[0].cost[0] == 200 && c->catalog.it[0].cost[1] == 50);
        CHECK(!strcmp(c->catalog.it[6].name, "Cannon") && c->catalog.it[6].power == 8000 && c->catalog.it[6].cost[1] == 2500 && c->catalog.it[6].cost[2] == 1800);
        CHECK(c->inventory.n == IT_COUNT);
        for (int k = 0; k < IT_COUNT; k++) CHECK(c->inventory.count[k] == 0);
        for (int k = 0; k < GM_CASTLES; k++) CHECK(c->snap.castle[k].owner == 0 && c->snap.castle[k].item == GP_NO_ITEM && c->snap.castle[k].def == 0);
    }
    /* không chiếm từ xa: đứng ở giữa bản đồ thì quiz/mua/xây/tấn công đều bị từ chối rõ ràng */
    CHECK(err_is(a, call(a, cl_interact(a, 0)), CQ_E_NO_MINE));
    CHECK(err_is(a, call(a, cl_buy(a, IT_FENCE, 1)), CQ_E_NO_CASTLE));
    CHECK(err_is(a, call(a, cl_build(a, IT_FENCE)), CQ_E_NO_CASTLE));
    CHECK(err_is(a, call(a, cl_attack(a, IT_BALLISTA)), CQ_E_NO_CASTLE));
    CHECK(err_is(a, call(a, cl_remove_defense(a)), CQ_E_NO_CASTLE));
    /* B và A khai thác thật: A gỗ+đá (Fence), B gỗ+sắt (Ballista) tại M1 */
    CHECK(goto_site(a, 0) && solve(a, 0) == 1 && solve(a, 1) == 1);
    CHECK(goto_site(b, 0) && solve(b, 0) == 1 && solve(b, 2) == 1);
    /* chiếm C1 (A) và C2 (B) bằng quiz khó thật */
    CHECK(goto_site(a, GM_MINES + 0));
    CHECK(solve(a, 0) == 3 && a->quiz_result.mine == GM_MINES + 0);
    COwn o1 = { 0, 1 };
    CHECK(wait_all(cs, 2, p_castle_owner, &o1, 3000));                                    /* cả hai client thấy chủ */
    CHECK(goto_site(b, GM_MINES + 1));
    CHECK(solve(b, 0) == 3);
    COwn o2 = { 1, 2 };
    CHECK(wait_all(cs, 2, p_castle_owner, &o2, 3000));
    CHECK(err_is(a, call(a, cl_interact(a, 0)), CQ_E_OWN_CASTLE));                        /* không chiếm lâu đài của mình */
    /* vàng: mỗi lâu đài +5 mỗi tick cho chủ, đội kia không có */
    ResArg g1 = { 0, RES_GOLD, 10 }, g2 = { 1, RES_GOLD, 10 };
    CHECK(wait_all(cs, 2, p_res, &g1, 3000) && wait_all(cs, 2, p_res, &g2, 3000));
    CHECK(a->snap.res[0][RES_GOLD] % 5 == 0 && a->snap.res[2][RES_GOLD] == 0);
    /* Shop: quỹ chưa đủ -> lỗi và không đổi gì; sai id/số lượng -> lỗi rõ */
    CHECK(err_is(a, call(a, cl_buy(a, 99, 1)), CQ_E_INVALID_INPUT));
    CHECK(err_is(a, call(a, cl_buy(a, IT_FENCE, 0)), CQ_E_INVALID_INPUT));
    CHECK(err_is(a, call(a, cl_buy(a, IT_FENCE, 1000)), CQ_E_INVALID_INPUT));
    CHECK(err_is(a, call(a, cl_build(a, IT_FENCE)), CQ_E_NO_ITEM));
    CHECK(err_is(a, call(a, cl_remove_defense(a)), CQ_E_NO_DEFENSE));
    CHECK(err_is(a, call(a, cl_attack(a, IT_BALLISTA)), CQ_E_OWN_CASTLE));
    ResArg w = { 0, RES_WOOD, 200 }, st = { 0, RES_STONE, 50 };
    CHECK(wait_all(cs, 2, p_res, &w, 5000) && wait_all(cs, 2, p_res, &st, 5000));
    CHECK(call(a, cl_buy(a, IT_FENCE, 1)) == CQ_SHOP_BUY_RESULT && a->buy_result.item == IT_FENCE && a->buy_result.qty == 1 && a->buy_result.new_count == 1);
    InvArg f1 = { IT_FENCE, 1 };
    CHECK(wait_all(cs, 1, p_inv, &f1, 2000));
    CHECK(b->inventory.count[IT_FENCE] == 0);                                             /* kho của đội kia không bị lộ/đổi */
    /* xây: không ghi đè, không cộng dồn */
    CHECK(call(a, cl_build(a, IT_FENCE)) == CQ_DEFENSE_BUILD_RESULT && a->build_result.item == IT_FENCE && a->build_result.def == 200 && a->build_result.castle == 0);
    CDef fence = { 0, IT_FENCE, 200 };
    CHECK(wait_all(cs, 2, p_castle_def, &fence, 3000));
    InvArg f0 = { IT_FENCE, 0 };
    CHECK(wait_all(cs, 1, p_inv, &f0, 2000));
    CHECK(err_is(a, call(a, cl_build(a, IT_FENCE)), CQ_E_HAS_DEFENSE));
    /* B: vũ khí cần 1500 gỗ + 200 sắt (khai thác thật) */
    ResArg bw = { 1, RES_WOOD, 1500 }, bi = { 1, RES_IRON, 200 };
    CHECK(wait_all(cs, 2, p_res, &bw, 9000) && wait_all(cs, 2, p_res, &bi, 9000));
    CHECK(err_is(b, call(b, cl_buy(b, IT_CANNON, 1)), CQ_E_FUNDS));                       /* Cannon 2500 đá: thiếu tiền, không đổi gì */
    CHECK(call(b, cl_buy(b, IT_BALLISTA, 1)) == CQ_SHOP_BUY_RESULT && b->buy_result.new_count == 1);
    InvArg bal = { IT_BALLISTA, 1 };
    CHECK(wait_all(cs + 1, 1, p_inv, &bal, 2000));
    /* B tới C1: bị chặn quiz vì còn phòng thủ; không tấn công nhầm loại vật phẩm */
    CHECK(goto_site(b, GM_MINES + 0));
    CHECK(err_is(b, call(b, cl_interact(b, 0)), CQ_E_DEFENDED));
    CHECK(err_is(b, call(b, cl_attack(b, IT_FENCE)), CQ_E_INVALID_INPUT));
    CHECK(err_is(b, call(b, cl_build(b, IT_FENCE)), CQ_E_NOT_OWNER));
    /* gửi lại cùng request id: server không xử lý hai lần */
    uint32_t used = b->nc.next_request_id;
    b->nc.next_request_id = used - 1;
    uint32_t dup = cl_attack(b, IT_BALLISTA);
    b->reply_req = 0;                                                                     /* bỏ trả lời cũ trùng id */
    CHECK(err_is(b, call(b, dup), CQ_E_DUPLICATE));
    CHECK(b->nc.next_request_id == used);
    /* tấn công thật: ATK 1000 >= DEF 200 -> phá; chủ cũ vẫn giữ lâu đài (chưa chiếm) */
    CHECK(call(b, cl_attack(b, IT_BALLISTA)) == CQ_ATTACK_RESULT && b->attack_result.destroyed == 1 && b->attack_result.atk == 1000 && b->attack_result.def_before == 200);
    CDef none = { 0, GP_NO_ITEM, 0 };
    CHECK(wait_all(cs, 2, p_castle_def, &none, 3000));
    CHECK(a->snap.castle[0].owner == 1 && b->snap.castle[0].owner == 1);
    InvArg b0 = { IT_BALLISTA, 0 };
    CHECK(wait_all(cs + 1, 1, p_inv, &b0, 2000));
    CHECK(err_is(b, call(b, cl_attack(b, IT_BALLISTA)), CQ_E_NO_DEFENSE));   /* vũ khí đã dùng hết, không phòng thủ */
    /* B trả lời quiz khó -> chiếm; chủ cũ mất lâu đài */
    CHECK(solve(b, 0) == 3);
    COwn o3 = { 0, 2 };
    CHECK(wait_all(cs, 2, p_castle_owner, &o3, 3000));
    CHECK(b->castle_update.reason == GP_CASTLE_CAPTURED || a->castle_update.reason == GP_CASTLE_CAPTURED);
    CHECK(res_sane(a) && res_sane(b));
    /* hết giờ: kết thúc đúng một lần, bảng xếp hạng thật, khóa mọi lệnh */
    CHECK(wait_all(cs, 2, p_finished, NULL, MATCH_MS + 4000));
    pump(cs, 2, 300);
    for (int i = 0; i < 2; i++) {
        const Client *c = cs[i];
        CHECK(c->finished_n == 1 && c->snap.state == GS_FINISHED && c->finished.n == LB_TEAMS);
        int castles = 0;
        for (int r = 0; r < LB_TEAMS; r++) {
            castles += c->finished.r[r].castles;
            if (r > 0) {                                                                  /* vàng -> sắt -> đá -> gỗ giảm dần; không có điểm tổng */
                const uint32_t *p = c->finished.r[r - 1].res, *q = c->finished.r[r].res;
                CHECK(p[3] > q[3] || (p[3] == q[3] && (p[2] > q[2] || (p[2] == q[2] && (p[1] > q[1] || (p[1] == q[1] && p[0] >= q[0]))))));
            }
        }
        CHECK(castles == 2);                                                              /* B giữ C1, C2; A mất C1 */
    }
    CHECK(a->finished.r[0].team == b->finished.r[0].team);                                /* mọi client nhận cùng kết quả */
    CHECK(err_is(a, call(a, cl_buy(a, IT_FENCE, 1)), CQ_E_GAME_OVER));
    CHECK(err_is(b, call(b, cl_attack(b, IT_BALLISTA)), CQ_E_GAME_OVER));
    CHECK(err_is(b, call(b, cl_build(b, IT_FENCE)), CQ_E_GAME_OVER));
    CHECK(err_is(b, call(b, cl_interact(b, 0)), CQ_E_GAME_OVER));
    for (int i = 0; i < 2; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* Hai đồng đội cùng đội gửi hàng loạt yêu cầu mua đồng thời (pipeline, không chờ trả lời): không bao giờ chi vượt quỹ,
 * số lần thành công = số vật phẩm trong kho, mọi yêu cầu đều có đúng một trả lời. */
static void test_concurrent_buys_same_team(void) {
    Srv s = start_combat_server();
    Client *cs[3];
    const int teams[3] = { 1, 1, 2 };
    make_room(&s, cs, 3, "cb", "Buys", teams, true);
    call(cs[0], cl_start_match(cs[0]));
    CHECK(wait_all(cs, 3, p_match, NULL, 8000) && wait_all(cs, 3, p_snap, NULL, 3000) && wait_all(cs, 3, p_catalog, NULL, 3000));
    Client *a1 = cs[0], *a2 = cs[1];
    CHECK(goto_site(a1, 0) && solve(a1, 0) == 1 && solve(a1, 1) == 1);                    /* gỗ + đá cho đội 1 */
    CHECK(goto_site(a1, GM_MINES) && goto_site(a2, GM_MINES + 1));
    ResArg w = { 0, RES_WOOD, 450 }, st = { 0, RES_STONE, 120 };
    CHECK(wait_all(cs, 3, p_res, &w, 9000) && wait_all(cs, 3, p_res, &st, 9000));
    enum { N = 30 };
    unsigned before = a1->buy_n + a2->buy_n;
    for (int i = 0; i < N; i++) { cl_buy(a1, IT_FENCE, 1); cl_buy(a2, IT_FENCE, 1); }
    pump(cs, 3, 1500);                                                                    /* mọi trả lời về; mỗi lần mua thành công tăng buy_n đúng một lần */
    int ok = (int)(a1->buy_n + a2->buy_n - before);
    CHECK(ok >= 2 && ok < 2 * N);
    CHECK(a1->have_inventory && a1->inventory.count[IT_FENCE] == (uint32_t)ok && a2->inventory.count[IT_FENCE] == (uint32_t)ok);
    CHECK(res_sane(a1) && res_sane(a2) && res_sane(cs[2]));
    CHECK(cs[2]->inventory.count[IT_FENCE] == 0);
    for (int i = 0; i < 3; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* Hai trận song song: trạng thái lâu đài/kho/vàng hoàn toàn độc lập. */
static void test_two_matches_isolated(void) {
    Srv s = start_combat_server();
    Client *m1[2], *m2[2];
    const int teams[2] = { 1, 2 };
    make_room(&s, m1, 2, "p1", "Iso1", teams, true);
    make_room(&s, m2, 2, "p2", "Iso2", teams, true);
    call(m1[0], cl_start_match(m1[0]));
    call(m2[0], cl_start_match(m2[0]));
    CHECK(wait_all(m1, 2, p_match, NULL, 8000) && wait_all(m2, 2, p_match, NULL, 8000));
    CHECK(wait_all(m1, 2, p_catalog, NULL, 4000) && wait_all(m2, 2, p_catalog, NULL, 4000));
    CHECK(goto_site(m1[0], GM_MINES + 2));
    CHECK(solve(m1[0], 0) == 3);
    COwn mine1 = { 2, 1 };
    CHECK(wait_all(m1, 2, p_castle_owner, &mine1, 3000));
    ResArg gold = { 0, RES_GOLD, 5 };
    CHECK(wait_all(m1, 2, p_res, &gold, 3000));
    pump(m2, 2, 300);
    for (int i = 0; i < 2; i++) {
        CHECK(m2[i]->snap.castle[2].owner == 0 && m2[i]->snap.res[0][RES_GOLD] == 0 && m2[i]->snap.res[1][RES_GOLD] == 0);
        CHECK(m2[i]->castle_n == 0);
    }
    for (int i = 0; i < 2; i++) { cfree(m1[i]); cfree(m2[i]); }
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* Ngắt kết nối giữa quiz lâu đài: phiên bị hủy, lâu đài không đổi chủ, trận vẫn chạy cho người còn lại. */
static void test_disconnect_during_castle_quiz(void) {
    Srv s = start_combat_server();
    Client *cs[2];
    const int teams[2] = { 1, 2 };
    make_room(&s, cs, 2, "dq", "DiscQ", teams, true);
    call(cs[0], cl_start_match(cs[0]));
    CHECK(wait_all(cs, 2, p_match, NULL, 8000) && wait_all(cs, 2, p_snap, NULL, 3000));
    Client *a = cs[0], *b = cs[1];
    CHECK(goto_site(a, GM_MINES));
    CHECK(call(a, cl_interact(a, 0)) == CQ_QUIZ_DATA && a->quiz.mine == GM_MINES);
    cl_close(a, true);
    pump(cs + 1, 1, 400);
    CHECK(b->snap.castle[0].owner == 0);
    CHECK(goto_site(b, GM_MINES));
    CHECK(solve(b, 0) == 3);                                                              /* lâu đài vẫn chiếm được bình thường sau khi A rời */
    COwn ob = { 0, 2 };
    CHECK(wait_all(cs + 1, 1, p_castle_owner, &ob, 3000));
    cfree(a);
    cfree(b);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    signal(SIGPIPE, SIG_IGN);
    char err[160];
    if (qbank_load(&g_bank, GE_QBANK_PATH, err, sizeof(err)) != 0) { fprintf(stderr, "question bank: %s\n", err); return 2; }
    RUN(test_full_loop);
    RUN(test_concurrent_buys_same_team);
    RUN(test_two_matches_isolated);
    RUN(test_disconnect_during_castle_quiz);
    TEST_END();
}
