/* Phase 6 (Multiplayer Synchronization) trên TCP thật: server cq_server thật, tới 9 client dùng cùng client model với Terminal UI.
 * Thời gian tăng tốc bằng tham số server (--tick-ms/--match-ms/--move-cooldown-ms), không có lệnh cheat trong giao thức. */
#include "net_harness.h"

static Srv start_mp_server(int tick_ms, int match_ms) {
    char args[200];
    snprintf(args, sizeof(args), "--tick-ms %d --match-ms %d --move-cooldown-ms 0 --max-workers 16 --max-clients 400", tick_ms, match_ms);
    return srv_start(args);
}
static void start_room(Srv *s, Client **cs, int n, const char *prefix, const char *room, const int *teams) {
    make_room(s, cs, n, prefix, room, teams, true);
    call(cs[0], cl_start_match(cs[0]));
    wait_all(cs, n, p_match, NULL, 8000);
    wait_all(cs, n, p_snap, NULL, 3000);
}
static int cmp_u64(const void *a, const void *b) { int64_t x = *(const int64_t *)a, y = *(const int64_t *)b; return x < y ? -1 : x > y; }
static int64_t pct(int64_t *v, int n, int p) { if (!n) return 0; qsort(v, (size_t)n, sizeof(*v), cmp_u64); return v[(int64_t)(n - 1) * p / 100]; }

/* Mọi thông tin CÔNG KHAI (vị trí, kết nối, tài nguyên, quyền, lâu đài, trạng thái) của hai client phải giống hệt nhau. */
static bool same_public(const Client *a, const Client *b) {
    const GpSnapshot *x = &a->snap, *y = &b->snap;
    if (x->n != y->n || x->state != y->state) return false;
    for (int i = 0; i < x->n; i++) {
        const GpPlayer *p = &x->p[i], *q = &y->p[i];
        if (p->user_id != q->user_id || p->team != q->team || p->x != q->x || p->y != q->y || p->connected != q->connected) return false;
    }
    if (memcmp(x->res, y->res, sizeof(x->res)) || memcmp(x->rights, y->rights, sizeof(x->rights))) return false;
    for (int c = 0; c < GM_CASTLES; c++)
        if (x->castle[c].owner != y->castle[c].owner || x->castle[c].item != y->castle[c].item || x->castle[c].def != y->castle[c].def) return false;
    return a->pub == b->pub;
}
static bool all_same(Client **cs, int n) { for (int i = 1; i < n; i++) if (!same_public(cs[0], cs[i])) return false; return true; }
static int p_all_same_n;
static bool settle(Client **cs, int n, int timeout_ms) {          /* bơm tới khi mọi client cùng trạng thái công khai */
    int64_t dl = cq_now_ms() + timeout_ms;
    for (;;) {
        pump(cs, n, 40);
        if (all_same(cs, n)) { pump(cs, n, 40); if (all_same(cs, n)) return true; }
        if (cq_now_ms() > dl) return false;
    }
}
static bool res_sane(const Client *c) {
    for (int t = 0; t < LB_TEAMS; t++) for (int k = 0; k < 4; k++) if (c->snap.res[t][k] > GE_RES_MAX) return false;   /* số âm tràn sẽ lộ ra ở đây */
    return true;
}
static int correct_of(const Client *c) { const Question *q = qbank_find(&g_bank, c->quiz.question_id); return q ? q->correct : -1; }
static int solve(Client *c, int res) {
    if (call(c, cl_interact(c, res)) != CQ_QUIZ_DATA) return -1;
    if (call(c, cl_answer(c, correct_of(c))) != CQ_QUIZ_RESULT) return -1;
    return c->quiz_result.correct ? c->quiz_result.status : -2;
}
static bool goto_site(Client *c, int site) { return walk_to(c, gm_sites[site].x, gm_sites[site].y); }
static int p_got_chat(const Client *c, void *a) { return c->chat_n >= *(unsigned *)a; }

/* ===== chat đội ===== */
static void test_team_chat(void) {
    Srv s = start_mp_server(400, 20000);
    Client *cs[4], *other[2];
    const int teams[4] = { 1, 1, 2, 2 }, t2[2] = { 1, 2 };
    start_room(&s, cs, 4, "ch", "ChatA", teams);
    start_room(&s, other, 2, "ot", "ChatB", t2);
    Client *a0 = cs[0], *a1 = cs[1], *b0 = cs[2], *b1 = cs[3];
    unsigned one = 1;
    CHECK(call(a0, cl_chat(a0, "Xin chào đội mình! Đi mỏ M1 nhé 🙂")) == CQ_CHAT_MESSAGE);
    CHECK(wait_all(cs, 2, p_got_chat, &one, 3000));                                   /* người gửi cũng nhận bản server đã chuẩn hóa */
    pump(cs, 4, 300); pump(other, 2, 100);
    CHECK(a1->nchat == 1 && !strcmp(a1->chat[0].text, "Xin chào đội mình! Đi mỏ M1 nhé 🙂"));
    CHECK(a1->chat[0].team == 1 && a1->chat[0].user_id == a0->user_id && !strcmp(a1->chat[0].name, a0->username));   /* danh tính do SERVER gán */
    CHECK(a0->nchat == 1 && b0->nchat == 0 && b1->nchat == 0);                        /* đội khác không nhận */
    CHECK(other[0]->nchat == 0 && other[1]->nchat == 0);                              /* trận khác không nhận */
    /* nội dung không hợp lệ: lỗi lệnh, kết nối vẫn mở, không ai nhận */
    static const char *bad[] = { "\x1b[2J\x1b[31mxoa man hinh", "dong 1\ndong 2", "tab\there", "\x7f", "bidi \xe2\x80\xae dao nguoc",
                                 "\xc2\x9b" "31m C1 control", "\xff\xfe loi utf8", "\xc0\xaf overlong", "   ", "\xed\xa0\x80 surrogate" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        size_t l = strlen(bad[i]);
        uint8_t b[300];
        b[0] = (uint8_t)l; memcpy(b + 1, bad[i], l);
        uint32_t req = nc_send(&a0->nc, CQ_CHAT_SEND, b, l + 1);
        CHECK(err_is(a0, call(a0, req), CQ_E_INVALID_INPUT));
    }
    {   /* 201 byte: quá giới hạn -> INVALID_INPUT (không phải đóng kết nối) */
        uint8_t b[260];
        b[0] = 201; memset(b + 1, 'x', 201);
        CHECK(err_is(a0, call(a0, nc_send(&a0->nc, CQ_CHAT_SEND, b, 202)), CQ_E_INVALID_INPUT));
        b[0] = 50;                                                                    /* độ dài khai báo lệch với payload: từ chối */
        CHECK(err_is(a0, call(a0, nc_send(&a0->nc, CQ_CHAT_SEND, b, 202)), CQ_E_INVALID_INPUT));
    }
    CHECK(err_is(a0, call(a0, cl_chat(a0, "")), CQ_E_INVALID_INPUT) && !a0->closed);
    pump(cs, 4, 200);
    CHECK(a1->nchat == 1 && b0->nchat == 0);
    /* đúng 200 byte được chấp nhận; chống spam: tối đa GE_CHAT_BURST tin / cửa sổ */
    char full[GE_CHAT_MAX_BYTES + 1];
    memset(full, 'y', GE_CHAT_MAX_BYTES); full[GE_CHAT_MAX_BYTES] = 0;
    int ok = 1, limited = 0;                                                          /* 1 tin đã gửi ở trên */
    CHECK(cl_chat(a0, full) != 0);
    for (int i = 0; i < 8; i++) {
        uint32_t r = cl_chat(a0, i ? "spam" : full);
        int t = call(a0, r);
        if (t == CQ_ERROR && a0->error_code == CQ_E_RATE_LIMITED) limited++; else if (t != CQ_ERROR) ok++;
    }
    CHECK(limited >= 1 && ok <= GE_CHAT_BURST + 1);
    pump(cs, 4, 300);
    CHECK(a1->nchat <= GE_CHAT_HISTORY && b0->nchat == 0 && b1->nchat == 0);
    /* người chơi đội 2 vẫn chat bình thường với đội mình, không bị ảnh hưởng bởi giới hạn của người khác */
    unsigned bn = 1;
    CHECK(cl_chat(b0, "đội xanh chat") != 0);
    CHECK(wait_all(cs + 2, 2, p_got_chat, &bn, 3000));
    pump(cs, 4, 300);
    CHECK(a0->nchat == a1->nchat && b0->chat[b0->nchat - 1].team == 2);
    for (int i = 0; i < 4; i++) cfree(cs[i]);
    for (int i = 0; i < 2; i++) cfree(other[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* Sau khi trận kết thúc chat bị đóng (chính sách demo): GAME_OVER, không phát tin nào. */
static void test_chat_closed_after_finish(void) {
    Srv s = start_mp_server(100, 1500);
    Client *cs[2];
    const int teams[2] = { 1, 2 };
    start_room(&s, cs, 2, "cf", "ChatEnd", teams);
    CHECK(wait_all(cs, 2, p_finished, NULL, 6000));
    CHECK(err_is(cs[0], call(cs[0], cl_chat(cs[0], "gg")), CQ_E_GAME_OVER));
    pump(cs, 2, 200);
    CHECK(cs[1]->nchat == 0 && cs[0]->nchat == 0);
    for (int i = 0; i < 2; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* ===== 9 người, 3 đội: di chuyển đồng thời, đồng bộ, resync, ngắt kết nối, kết thúc ===== */
typedef struct { uint32_t req; int64_t sent; } Inflight;

static void test_nine_players_sync(void) {
    Srv s = start_mp_server(80, 14000);
    Client *cs[9];
    const int teams[9] = { 1, 1, 1, 2, 2, 2, 3, 3, 3 };
    start_room(&s, cs, 9, "n9", "Nine", teams);
    CHECK(wait_all(cs, 9, p_snap, NULL, 5000));
    CHECK(cs[0]->snap.n == 9);
    for (int i = 0; i < 9; i++) { CHECK(cs[i]->ver_gaps == 0 && cs[i]->ver_stale == 0); }
    CHECK(all_same(cs, 9));                                                           /* snapshot ban đầu giống nhau */
    /* 9 người đi cùng lúc: mỗi người một hướng/độ dài khác nhau, gửi liên tục không chờ người khác */
    Inflight fl[9];
    memset(fl, 0, sizeof(fl));
    int64_t lat[9 * 120];
    int nlat = 0, bad = 0;
    for (int step = 0; step < 120; step++) {
        for (int i = 0; i < 9; i++) {
            const GpPlayer *me = cl_game_player(cs[i], cs[i]->user_id);
            int dx = (i % 3 == 0) ? (step % 2 ? -1 : 1) : 0, dy = (i % 3 == 1) ? (step % 2 ? -1 : 1) : 0;
            if (i % 3 == 2) dx = (step / 20) % 2 ? -1 : 1;
            int nx = me->x + dx, ny = me->y + dy;
            if (!gm_in_bounds(nx, ny)) { nx = me->x; ny = me->y + (me->y > 16 ? -1 : 1); }
            fl[i].req = cl_move(cs[i], nx, ny);
            fl[i].sent = cq_now_ms();
        }
        int64_t dl = cq_now_ms() + 3000;
        for (;;) {
            int done = 1;
            for (int i = 0; i < 9; i++) if (cs[i]->reply_req != fl[i].req) done = 0;
            if (done || cq_now_ms() > dl) { if (!done) bad++; break; }
            pump(cs, 9, 1);
        }
        for (int i = 0; i < 9; i++) if (cs[i]->reply_type == CQ_MOVE_RESULT && cs[i]->reply_req == fl[i].req) lat[nlat++] = cq_now_ms() - fl[i].sent;
    }
    CHECK(bad == 0);
    CHECK(settle(cs, 9, 4000));                                                       /* vị trí của 9 người giống nhau trên 9 màn hình */
    for (int i = 0; i < 9; i++) CHECK(cs[i]->ver_gaps == 0 && cs[i]->ver_stale == 0 && !cs[i]->need_resync);
    printf("    9 người x 120 bước: p50 %lld ms, p95 %lld ms, p99 %lld ms\n", (long long)pct(lat, nlat, 50), (long long)pct(lat, nlat, 95), (long long)pct(lat, nlat, 99));
    /* mỗi client thấy đúng vị trí của chính mình theo server */
    for (int i = 0; i < 9; i++) for (int j = 0; j < 9; j++) {
        const GpPlayer *p = cl_game_player(cs[j], cs[i]->user_id), *q = cl_game_player(cs[i], cs[i]->user_id);
        CHECK(p && q && p->x == q->x && p->y == q->y && p->team == q->team);
    }
    /* khai thác thật + chiếm lâu đài: sự kiện công khai (quyền, lâu đài, tài nguyên) và riêng tư (kho) trộn lẫn mà không tạo lệch giả */
    CHECK(goto_site(cs[0], 0) && solve(cs[0], 0) == 1);                               /* đội 1 gỗ ở M1 */
    CHECK(goto_site(cs[3], 0) && solve(cs[3], 0) == 1);                               /* đội 2 gỗ ở M1 */
    CHECK(goto_site(cs[6], GM_MINES + 2));
    CHECK(solve(cs[6], 0) == 3);                                                      /* đội 3 chiếm C3 */
    CHECK(settle(cs, 9, 4000));
    CHECK(cs[0]->snap.castle[2].owner == 3 && cs[8]->snap.castle[2].owner == 3);
    CHECK(goto_site(cs[1], GM_MINES));                                                /* người đội 1 đứng ở C1 để mua: kết quả lỗi là riêng tư */
    CHECK(err_is(cs[1], call(cs[1], cl_buy(cs[1], IT_CANNON, 1)), CQ_E_FUNDS));
    unsigned before_gaps = 0;
    for (int i = 0; i < 9; i++) before_gaps += cs[i]->ver_gaps;
    CHECK(before_gaps == 0);
    CHECK(cs[0]->inventory.n == IT_COUNT && cs[3]->inventory.n == IT_COUNT);          /* kho riêng của từng đội */
    /* resync: làm hỏng mô hình client 4 rồi xin snapshot mới -> khớp lại với các client khác */
    Client *v = cs[4];
    memset(v->snap.res, 0x5A, sizeof(v->snap.res));
    v->snap.castle[0].owner = 2; v->snap.p[0].x = 3; v->snap.rights[1] = 0xFFFF;
    CHECK(!same_public(v, cs[0]));
    unsigned snaps = v->snapshot_n;
    uint32_t rq = cl_resync(v);
    CHECK(rq != 0 && call(v, rq) == CQ_GAME_SNAPSHOT);
    CHECK(v->snapshot_n == snaps + 1 && v->resyncs >= 1);
    CHECK(settle(cs, 9, 4000));                                                       /* sau resync: giống hệt các client khác */
    CHECK(err_is(v, call(v, cl_resync(v)), CQ_E_RATE_LIMITED));                       /* không cho spam resync */
    /* ngắt kết nối giữa trận: người khác thấy connected=0, trận vẫn chạy */
    uint32_t gone = cs[8]->user_id;
    cl_close(cs[8], true);
    for (int i = 0; i < 8; i++) { int64_t dl = cq_now_ms() + 3000; while (cq_now_ms() < dl) { pump(cs, 8, 20); const GpPlayer *p = cl_game_player(cs[i], gone); if (p && !p->connected) break; } }
    for (int i = 0; i < 8; i++) { const GpPlayer *p = cl_game_player(cs[i], gone); CHECK(p && !p->connected); }
    CHECK(settle(cs, 8, 4000));
    ResArg more = { 0, RES_WOOD, GE_YIELD_WOOD * 2 };
    CHECK(wait_all(cs, 8, p_res, &more, 6000));                                       /* tài nguyên vẫn sinh cho đội sau khi một người rời */
    /* kết thúc: cùng một kết quả trên mọi client còn lại, đúng một lần */
    CHECK(wait_all(cs, 8, p_finished, NULL, 20000));
    pump(cs, 8, 300);
    for (int i = 0; i < 8; i++) {
        CHECK(cs[i]->finished_n == 1 && cs[i]->snap.state == GS_FINISHED && res_sane(cs[i]));
        CHECK(!memcmp(&cs[i]->finished, &cs[0]->finished, sizeof(cs[0]->finished)));
        for (int r = 0; r < LB_TEAMS; r++) {                                          /* kết quả cuối khớp tài nguyên đã đồng bộ */
            int t = cs[i]->finished.r[r].team;
            CHECK(cs[i]->finished.r[r].res[RES_WOOD] == cs[i]->snap.res[t][RES_WOOD] && cs[i]->finished.r[r].res[RES_GOLD] == cs[i]->snap.res[t][RES_GOLD]);
        }
    }
    CHECK(cs[0]->ver_gaps == 0 && cs[5]->ver_gaps == 0);
    for (int i = 0; i < 9; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* Hai đội cùng có phiên quiz ở một lâu đài trung lập, gửi đáp án ĐÚNG gần như đồng thời (pipeline): đúng một đội chiếm, đội kia bị từ chối. */
static void test_castle_quiz_race_over_tcp(void) {
    Srv s = start_mp_server(400, 20000);
    Client *cs[3];
    const int teams[3] = { 1, 2, 3 };
    start_room(&s, cs, 3, "rq", "Race", teams);
    for (int i = 0; i < 3; i++) CHECK(goto_site(cs[i], GM_MINES + 1));
    for (int i = 0; i < 3; i++) CHECK(call(cs[i], cl_interact(cs[i], 0)) == CQ_QUIZ_DATA);
    uint32_t rq[3];
    for (int i = 0; i < 3; i++) rq[i] = cl_answer(cs[i], correct_of(cs[i]));
    CHECK(rq[0] && rq[1] && rq[2]);
    pump(cs, 3, 600);
    int captured = 0, rejected = 0;
    for (int i = 0; i < 3; i++) {
        if (cs[i]->reply_req == rq[i] && cs[i]->reply_type == CQ_QUIZ_RESULT && cs[i]->quiz_result.status == 3) captured++;
        else if (cs[i]->reply_req == rq[i] && cs[i]->reply_type == CQ_ERROR && cs[i]->error_code == CQ_E_NO_QUIZ) rejected++;
    }
    CHECK(captured == 1 && rejected == 2);
    CHECK(settle(cs, 3, 3000));
    CHECK(cs[0]->snap.castle[1].owner >= 1 && cs[0]->snap.castle[1].owner <= 3);
    int owners = 0;
    for (int c = 0; c < 3; c++) if (cs[0]->snap.castle[c].owner) owners++;
    CHECK(owners == 1);
    for (int i = 0; i < 3; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* Lệnh dồn dập ngay trước và sau hạn trận: không lệnh nào đổi state sau khi kết thúc, kết quả đúng một lần và khớp tài nguyên cuối. */
static void test_commands_around_deadline(void) {
    Srv s = start_mp_server(50, 2500);
    Client *cs[4];
    const int teams[4] = { 1, 1, 2, 2 };
    start_room(&s, cs, 4, "dl", "Deadline", teams);
    CHECK(goto_site(cs[0], GM_MINES) && goto_site(cs[2], GM_MINES + 1));
    CHECK(solve(cs[0], 0) == 3 && solve(cs[2], 0) == 3);
    int sent = 0;
    int64_t until = cq_now_ms() + 3200;                                               /* bắn lệnh qua cả thời điểm kết thúc */
    while (cq_now_ms() < until) {
        for (int i = 0; i < 4; i++) {
            if (cs[i]->closed) continue;
            cl_buy(cs[i], IT_FENCE, 1); cl_build(cs[i], IT_FENCE); cl_attack(cs[i], IT_BALLISTA); cl_chat(cs[i], "tin"); sent += 4;
        }
        pump(cs, 4, 15);
    }
    pump(cs, 4, 300);
    for (int i = 0; i < 4; i++) {
        CHECK(!cs[i]->closed && cs[i]->finished_n == 1 && res_sane(cs[i]));
        CHECK(memcmp(&cs[i]->finished, &cs[0]->finished, sizeof(cs[0]->finished)) == 0);
        for (int r = 0; r < LB_TEAMS; r++) {
            int t = cs[i]->finished.r[r].team;
            CHECK(cs[i]->finished.r[r].res[RES_GOLD] == cs[i]->snap.res[t][RES_GOLD] && cs[i]->finished.r[r].res[RES_WOOD] == cs[i]->snap.res[t][RES_WOOD]);
        }
        CHECK(cs[i]->ver_gaps == 0 && cs[i]->ver_stale == 0);
    }
    CHECK(settle(cs, 4, 2000));
    uint32_t g0 = cs[0]->snap.res[0][RES_GOLD];
    pump(cs, 4, 400);
    CHECK(cs[0]->snap.res[0][RES_GOLD] == g0);                                        /* đóng băng sau khi kết thúc */
    printf("    %d lệnh dồn dập quanh hạn trận\n", sent);
    for (int i = 0; i < 4; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* Client đọc chậm (không bao giờ bơm socket) không được làm chậm người khác. */
static void test_slow_client_does_not_block_match(void) {
    Srv s = start_mp_server(50, 15000);
    Client *cs[6];
    const int teams[6] = { 1, 1, 2, 2, 3, 3 };
    start_room(&s, cs, 6, "sl", "Slow", teams);
    Client **fast = cs;                                                               /* cs[5] là client chậm: bị bỏ rơi hoàn toàn */
    int64_t lat[400];
    int n = 0;
    for (int step = 0; step < 400; step++) {
        int i = step % 5;
        const GpPlayer *me = cl_game_player(fast[i], fast[i]->user_id);
        int nx = me->x + (step / 5 % 2 ? -1 : 1);
        int64_t t0 = cq_now_ms();
        if (call(fast[i], cl_move(fast[i], nx, me->y)) == CQ_MOVE_RESULT) lat[n++] = cq_now_ms() - t0;
        pump(fast, 5, 0);
    }
    CHECK(n >= 380);
    int64_t p95 = pct(lat, n, 95);
    printf("    5 client nhanh + 1 client không đọc: p50 %lld ms, p95 %lld ms\n", (long long)pct(lat, n, 50), (long long)p95);
    CHECK(p95 < 150);
    CHECK(settle(fast, 5, 3000));
    for (int i = 0; i < 6; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    signal(SIGPIPE, SIG_IGN);
    char err[160];
    if (qbank_load(&g_bank, GE_QBANK_PATH, err, sizeof(err)) != 0) { fprintf(stderr, "question bank: %s\n", err); return 2; }
    (void)p_all_same_n;
    RUN(test_team_chat);
    RUN(test_chat_closed_after_finish);
    RUN(test_nine_players_sync);
    RUN(test_castle_quiz_race_over_tcp);
    RUN(test_commands_around_deadline);
    RUN(test_slow_client_does_not_block_match);
    TEST_END();
}
