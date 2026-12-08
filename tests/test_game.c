/* Unit test Game Engine (Phase 4): bản đồ, ngân hàng câu hỏi, di chuyển, quiz, quyền khai thác, tick, đồng hồ, xếp hạng
 * và mã hóa message. Không dùng socket; đồng hồ là đồng hồ giả (now_ms truyền vào), nên test 4 giờ chạy tức thì. */
#include "check.h"
#include "conquest/game.h"
#include "conquest/game_proto.h"
#include "conquest/protocol.h"
#include "conquest/ui.h"
#include <stdlib.h>
#include <string.h>

static QBank bank;
static const char *QPATH = "assets/questions/questions.vi.txt";

static void load_bank(void) {
    static bool loaded;
    if (loaded) return;
    char err[160];
    if (qbank_load(&bank, QPATH, err, sizeof(err)) != 0) { printf("  không nạp được ngân hàng câu hỏi: %s\n", err); exit(2); }
    loaded = true;
}

/* Hai người chơi đội 1 và 2, một người đội 1 nữa. */
static GameMember mem[3] = { { 11, 1, "alice" }, { 22, 2, "bobby" }, { 33, 1, "carol" } };
static void new_game(Game *g, int64_t t0, uint32_t seed) {
    load_bank();
    GameParams p;
    game_params_default(&p);
    p.move_cooldown_ms = 0;
    CHECK(game_init(g, &bank, &p, 7, seed, t0, mem, 3) == 0);
}
static void walk_to(Game *g, uint32_t user, int x, int y, int64_t now) {
    GamePlayer *pl = game_player(g, user);
    for (int guard = 0; pl->x != x && guard < 200; guard++) game_move(g, user, pl->x + (x > pl->x ? 1 : -1), pl->y, now);
    for (int guard = 0; pl->y != y && guard < 200; guard++) game_move(g, user, pl->x, pl->y + (y > pl->y ? 1 : -1), now);
}
static int correct_choice(const Game *g, int mine, int res) { return qbank_find(g->bank, g->mine_q[mine][res])->correct; }
/* Đi tới mỏ, mở quiz và trả lời đúng; trả về GameAnswer. */
static GameAnswer mine_right(Game *g, uint32_t user, int mine, int res, int64_t now) {
    GameAnswer a = { 0 };
    walk_to(g, user, gm_sites[mine].x, gm_sites[mine].y, now);
    GameQuiz q;
    GameErr e = game_interact(g, user, res, now, &q);
    if (e == GE_OK) game_answer(g, user, q.session, correct_choice(g, mine, res), now, &a);
    return a;
}

/* ---------------- bản đồ & ngân hàng câu hỏi ---------------- */
static void test_map(void) {
    CHECK(GM_SITES == 9 && gm_sites[0].kind == GM_MINE && gm_sites[5].kind == GM_MINE && gm_sites[6].kind == GM_CASTLE);
    for (int i = 0; i < GM_SITES; i++) {
        CHECK(gm_in_bounds(gm_sites[i].x, gm_sites[i].y) && gm_site_at(gm_sites[i].x, gm_sites[i].y) == i);
        CHECK(locations[i].x == gm_sites[i].x && locations[i].y == gm_sites[i].y && !strcmp(locations[i].name, gm_sites[i].name));   /* cùng bản đồ với UI */
    }
    CHECK(gm_site_at(32, 16) == -1);
    CHECK(gm_step_ok(10, 10, 11, 10) && gm_step_ok(10, 10, 10, 9));
    CHECK(!gm_step_ok(10, 10, 11, 11) && !gm_step_ok(10, 10, 12, 10) && !gm_step_ok(10, 10, 10, 10));      /* chéo, nhảy, đứng yên */
    CHECK(!gm_step_ok(GM_X_MIN, 10, GM_X_MIN - 1, 10) && !gm_step_ok(10, GM_Y_MAX, 10, GM_Y_MAX + 1) && !gm_step_ok(-1, 5, 0, 5));
}

/* ---------------- vùng tương tác (GE_INTERACT_RADIUS): server và client dùng chung gm_site_near ---------------- */
static void test_interaction_zone(void) {
    const int R = GE_INTERACT_RADIUS;
    for (int i = 0; i < GM_SITES; i++)
        for (int j = i + 1; j < GM_SITES; j++) {                                                /* vùng có thể giao nhau: ô giao thuộc địa điểm GẦN HƠN */
            int dx = abs(gm_sites[i].x - gm_sites[j].x), dy = abs(gm_sites[i].y - gm_sites[j].y);
            CHECK((dx > dy ? dx : dy) > R);                                                   /* địa điểm này không nằm trong vùng của địa điểm kia */
        }
    for (int i = 0; i < GM_SITES; i++) {
        int d = -1;
        CHECK(gm_site_near(gm_sites[i].x, gm_sites[i].y, &d) == i && d == 0);                   /* đứng đúng ô vẫn tương tác */
        for (int dy = -R; dy <= R; dy++)
            for (int dx = -R; dx <= R; dx++) {
                int x = gm_sites[i].x + dx, y = gm_sites[i].y + dy;
                if (!gm_in_bounds(x, y)) continue;
                int got = gm_site_near(x, y, &d);                                                /* mọi ô trong vùng có địa điểm, là địa điểm gần nhất */
                int di = abs(gm_sites[i].x - x) > abs(gm_sites[i].y - y) ? abs(gm_sites[i].x - x) : abs(gm_sites[i].y - y);
                CHECK(got >= 0 && d <= di && (d < di || got <= i));
            }
        int fx = gm_sites[i].x + R + 1, fy = gm_sites[i].y;                                      /* ngay ngoài vùng */
        if (gm_in_bounds(fx, fy)) CHECK(gm_site_near(fx, fy, &d) == -1 && d == R + 1 && gm_site_nearest(fx, fy, NULL) == i);
    }
    CHECK(gm_site_near(32, 16, NULL) == -1);                                                     /* ngã tư giữa bản đồ: không có địa điểm */
    /* Server xác thực bằng cùng quy tắc: M1 từ ô cách R, và từ xa bị từ chối. */
    Game g;
    new_game(&g, 0, 4);
    GameQuiz q;
    walk_to(&g, 11, gm_sites[0].x + R, gm_sites[0].y, 0);
    CHECK(game_interact(&g, 11, RES_WOOD, 0, &q) == GE_OK && q.mine == 0);
    walk_to(&g, 11, gm_sites[0].x + R + 1, gm_sites[0].y, 0);
    CHECK(game_interact(&g, 11, RES_WOOD, 0, &q) == GE_E_NO_MINE);                               /* ngoài vùng: không tương tác từ xa */
    walk_to(&g, 11, gm_sites[6].x, gm_sites[6].y + R, 0);                                        /* lâu đài C1 từ ô cách R */
    CHECK(game_interact(&g, 11, 0, 0, &q) == GE_OK && q.mine == GM_MINES + 0);
    /* Cả 9 địa điểm đều tới được từ ô xuất phát và mở được câu hỏi (mỏ: cả 3 tài nguyên). */
    for (int i = 0; i < GM_SITES; i++) {
        Game h;
        new_game(&h, 0, 4);
        walk_to(&h, 11, gm_sites[i].x, gm_sites[i].y, 0);
        if (gm_sites[i].kind == GM_MINE) {
            for (int r = 0; r < GE_MINE_RES; r++) CHECK(game_interact(&h, 11, r, 0, &q) == GE_OK && q.mine == gm_sites[i].index && q.res == r);
        } else {
            CHECK(game_interact(&h, 11, 0, 0, &q) == GE_OK && q.mine == GM_MINES + gm_sites[i].index);
        }
    }
}

static void test_question_bank(void) {
    load_bank();
    char err[160];
    CHECK(bank.n == 100 && qbank_check_counts(&bank, err, sizeof(err)) == 0);
    int diff[3] = { 0, 0, 0 }, ans[4] = { 0, 0, 0, 0 }, per_diff_ans[3][4] = { { 0 } };
    for (int i = 0; i < bank.n; i++) {
        const Question *q = &bank.q[i];
        diff[q->diff]++; ans[q->correct]++; per_diff_ans[q->diff][q->correct]++;
        CHECK(q->correct < 4 && qbank_valid_utf8(q->text) && strlen(q->text) > 10 && strlen(q->text) < 200);
        CHECK(q->explanation[0] && q->category[0]);
        for (int o = 0; o < 4; o++) CHECK(q->opt[o][0] && qbank_valid_utf8(q->opt[o]) && strlen(q->opt[o]) < 100);
        for (int j = i + 1; j < bank.n; j++) CHECK(q->id != bank.q[j].id && strcmp(q->text, bank.q[j].text) != 0);
        for (int a = 0; a < 4; a++) for (int b = a + 1; b < 4; b++) CHECK(strcmp(q->opt[a], q->opt[b]) != 0);
    }
    CHECK(diff[0] == 40 && diff[1] == 40 && diff[2] == 20);
    for (int a = 0; a < 4; a++) CHECK(ans[a] == 25);                                  /* đáp án đúng phân bố đều A-D */
    for (int d = 0; d < 3; d++) for (int a = 0; a < 4; a++) CHECK(per_diff_ans[d][a] == (d == 2 ? 5 : 10));
    CHECK(qbank_find(&bank, 1) && !qbank_find(&bank, 0) && !qbank_find(&bank, 101));
    /* hai ví dụ trong yêu cầu */
    const Question *q1 = qbank_find(&bank, 1);
    CHECK(q1 && !strcmp(q1->text, "Cái gì càng lấy đi thì càng lớn?") && !strcmp(q1->opt[q1->correct], "Cái hố"));
    const Question *q2 = NULL;
    for (int i = 0; i < bank.n; i++) if (!strncmp(bank.q[i].text, "Trong một cuộc đua", 18)) q2 = &bank.q[i];
    CHECK(q2 && !strcmp(q2->opt[q2->correct], "Thứ hai") && q2->diff == QB_MEDIUM);
    /* bộ nạp từ chối dữ liệu xấu */
    FILE *f = fopen("build/bad-qbank.txt", "w");
    if (f) {
        fputs("1|a|easy|Câu hỏi?|A1|B1|C1|D1|E|x\n", f); fclose(f);
        CHECK(qbank_load(&bank, "build/bad-qbank.txt", err, sizeof(err)) != 0);                  /* đáp án E */
        f = fopen("build/bad-qbank.txt", "w"); fputs("1|a|easy|Câu hỏi?|A1|B1|B1|D1|A|x\n", f); fclose(f);
        CHECK(qbank_load(&bank, "build/bad-qbank.txt", err, sizeof(err)) != 0);                  /* phương án trùng */
        f = fopen("build/bad-qbank.txt", "w"); fputs("1|a|easy|Câu hỏi?|A1|B1\n", f); fclose(f);
        CHECK(qbank_load(&bank, "build/bad-qbank.txt", err, sizeof(err)) != 0);                  /* thiếu trường */
        f = fopen("build/bad-qbank.txt", "wb"); fputs("1|a|easy|C\xff\xfe?|A1|B1|C1|D1|A|x\n", f); fclose(f);
        CHECK(qbank_load(&bank, "build/bad-qbank.txt", err, sizeof(err)) != 0);                  /* UTF-8 sai */
        remove("build/bad-qbank.txt");
    }
    CHECK(qbank_load(&bank, "không-tồn-tại.txt", err, sizeof(err)) != 0);
    qbank_load(&bank, QPATH, err, sizeof(err));
}

/* ---------------- khởi tạo, câu hỏi theo độ khó, độc lập giữa các trận ---------------- */
static void test_init_and_question_assignment(void) {
    Game g, h;
    new_game(&g, 1000, 1);
    CHECK(g.npl == 3 && g.state == GS_RUNNING && g.match_id == 7 && g.end_ms == 1000 + GE_MATCH_MS && g.next_tick_ms == 1000 + GE_TICK_MS);
    CHECK(g.pl[0].user_id == 11 && g.pl[0].team == 1 && !strcmp(g.pl[0].name, "alice") && g.pl[0].x == LB_MOCK_SPAWN_X && g.pl[0].y == LB_MOCK_SPAWN_Y);
    for (int t = 0; t < LB_TEAMS; t++) for (int r = 0; r < RES_COUNT; r++) CHECK(g.res[t][r] == 0);
    uint16_t seen[40];
    int ns = 0;
    for (int m = 0; m < GM_MINES; m++) for (int r = 0; r < 3; r++) {
        const Question *q = qbank_find(&bank, g.mine_q[m][r]);
        CHECK(q && q->diff == (r == RES_WOOD ? QB_EASY : QB_MEDIUM));                        /* gỗ = dễ; đá, sắt = trung bình */
        for (int k = 0; k < ns; k++) CHECK(seen[k] != g.mine_q[m][r]);
        seen[ns++] = g.mine_q[m][r];
    }
    for (int c = 0; c < GM_CASTLES; c++) {
        const Question *q = qbank_find(&bank, g.castle[c].question);
        CHECK(q && q->diff == QB_HARD && g.castle[c].owner == -1 && g.castle[c].def == 0);   /* chuẩn bị Phase 5, chưa có nghiệp vụ */
        for (int k = 0; k < ns; k++) CHECK(seen[k] != g.castle[c].question);
        seen[ns++] = g.castle[c].question;
    }
    new_game(&h, 5000, 2);                                                                    /* trận thứ hai: hoàn toàn độc lập */
    mine_right(&g, 11, 0, RES_WOOD, 1000);
    CHECK(g.rights_count[0] == 1 && h.rights_count[0] == 0 && h.version == 1);
    GamePlayer *pa = game_player(&g, 11), *pb = game_player(&h, 11);
    CHECK(pa->x != pb->x);
    /* ngân hàng không đủ câu -> init thất bại, không crash */
    QBank tiny = bank;
    tiny.n = 10;
    GameParams p;
    game_params_default(&p);
    Game t;
    CHECK(game_init(&t, &tiny, &p, 1, 1, 0, mem, 3) != 0);
}

/* ---------------- di chuyển ---------------- */
static void test_movement(void) {
    Game g;
    new_game(&g, 0, 3);
    GamePlayer *a = game_player(&g, 11);
    uint32_t v = g.version;
    CHECK(game_move(&g, 11, 33, 16, 10) == GE_OK && a->x == 33 && a->y == 16 && g.version == v + 1);
    CHECK(game_move(&g, 11, 34, 17, 10) == GE_E_BAD_MOVE);                                    /* chéo */
    CHECK(game_move(&g, 11, 36, 16, 10) == GE_E_BAD_MOVE && a->x == 33);                      /* dịch chuyển tùy ý */
    CHECK(game_move(&g, 11, 33, 16, 10) == GE_E_BAD_MOVE);                                    /* đứng yên */
    CHECK(game_move(&g, 11, 300, 16, 10) == GE_E_BAD_MOVE);
    CHECK(game_move(&g, 99, 33, 16, 10) == GE_E_NOT_PLAYER);                                  /* không thuộc trận */
    GamePlayer *b = game_player(&g, 22);
    CHECK(b->x == LB_MOCK_SPAWN_X);                                                           /* lệnh của A không đụng tới B */
    for (int i = 0; i < 40; i++) game_move(&g, 11, a->x - 1, a->y, 10);
    CHECK(a->x == GM_X_MIN);                                                                  /* đứng ở biên, không ra ngoài */
    CHECK(game_move(&g, 11, GM_X_MIN - 1, a->y, 10) == GE_E_BAD_MOVE);
    /* cooldown */
    GameParams p;
    game_params_default(&p);
    Game c;
    CHECK(game_init(&c, &bank, &p, 1, 1, 0, mem, 3) == 0);
    CHECK(game_move(&c, 11, 33, 16, 100) == GE_OK);
    CHECK(game_move(&c, 11, 34, 16, 100 + GE_MOVE_COOLDOWN_MS - 1) == GE_E_COOLDOWN);
    CHECK(game_move(&c, 11, 34, 16, 100 + GE_MOVE_COOLDOWN_MS) == GE_OK);
}

/* ---------------- quiz ---------------- */
static void test_quiz_sessions(void) {
    Game g;
    new_game(&g, 0, 4);
    GameQuiz q;
    GameAnswer a;
    CHECK(game_interact(&g, 11, RES_WOOD, 0, &q) == GE_E_NO_MINE);                            /* đang ở giữa bản đồ */
    walk_to(&g, 11, gm_sites[0].x, gm_sites[0].y, 0);
    CHECK(game_interact(&g, 11, 3, 0, &q) == GE_E_BAD_RES && game_interact(&g, 11, -1, 0, &q) == GE_E_BAD_RES);
    CHECK(game_interact(&g, 99, RES_WOOD, 0, &q) == GE_E_NOT_PLAYER);
    CHECK(game_interact(&g, 11, RES_WOOD, 0, &q) == GE_OK && q.mine == 0 && q.res == RES_WOOD && q.question->diff == QB_EASY);
    uint32_t s1 = q.session;
    CHECK(game_answer(&g, 22, s1, 0, 0, &a) == GE_E_NO_QUIZ);                                 /* phiên của người khác */
    CHECK(game_answer(&g, 11, s1 + 100, 0, 0, &a) == GE_E_NO_QUIZ && game_answer(&g, 11, 0, 0, 0, &a) == GE_E_NO_QUIZ);
    CHECK(game_answer(&g, 11, s1, 4, 0, &a) == GE_E_BAD_CHOICE && game_answer(&g, 11, s1, -1, 0, &a) == GE_E_BAD_CHOICE);
    int right = correct_choice(&g, 0, RES_WOOD);
    CHECK(game_answer(&g, 11, s1, right, 0, &a) == GE_OK && a.correct && a.granted);          /* lựa chọn sai chưa đóng phiên */
    CHECK(game_answer(&g, 11, s1, right, 0, &a) == GE_E_NO_QUIZ);                             /* xử lý lặp: không có lần hai */
    CHECK(g.rights_count[0] == 1 && g.right[0][0][RES_WOOD].held);
    CHECK(game_interact(&g, 11, RES_WOOD, 0, &q) == GE_E_HAVE_RIGHT);                         /* đã có quyền */
    /* người đồng đội đội 1 đi tới cùng mỏ, trả lời đúng lần nữa: không cấp trùng */
    walk_to(&g, 33, gm_sites[0].x, gm_sites[0].y, 0);
    CHECK(game_interact(&g, 33, RES_WOOD, 0, &q) == GE_E_HAVE_RIGHT);
    CHECK(g.rights_count[0] == 1);
    /* sai: không cấp quyền, câu hỏi bị đổi, thử lại ngay được */
    uint16_t before = g.mine_q[0][RES_STONE];
    CHECK(game_interact(&g, 11, RES_STONE, 0, &q) == GE_OK);
    int wrong = (correct_choice(&g, 0, RES_STONE) + 1) % 4;
    CHECK(game_answer(&g, 11, q.session, wrong, 0, &a) == GE_OK && !a.correct && !a.granted);
    CHECK(g.rights_count[0] == 1 && g.mine_q[0][RES_STONE] != before);
    CHECK(qbank_find(&bank, g.mine_q[0][RES_STONE])->diff == QB_MEDIUM);
    /* rời mỏ giữa chừng: phiên bị hủy */
    CHECK(game_interact(&g, 11, RES_IRON, 0, &q) == GE_OK);
    CHECK(game_move(&g, 11, gm_sites[0].x + 1, gm_sites[0].y, 0) == GE_OK);
    CHECK(game_answer(&g, 11, q.session, 0, 0, &a) == GE_E_NO_QUIZ);
    /* ngắt kết nối giữa chừng: phiên bị hủy, engine không crash */
    walk_to(&g, 11, gm_sites[0].x, gm_sites[0].y, 0);
    CHECK(game_interact(&g, 11, RES_IRON, 0, &q) == GE_OK);
    game_set_connected(&g, 11, false);
    CHECK(game_answer(&g, 11, q.session, 0, 0, &a) == GE_E_NO_QUIZ && !game_player(&g, 11)->connected);
    game_set_connected(&g, 11, true);
    /* phiên mới thay phiên cũ */
    CHECK(game_interact(&g, 11, RES_IRON, 0, &q) == GE_OK);
    uint32_t old = q.session;
    CHECK(game_interact(&g, 11, RES_IRON, 0, &q) == GE_OK && q.session != old);
    CHECK(game_answer(&g, 11, old, 0, 0, &a) == GE_E_NO_QUIZ);
    /* đội khác (bobby) có quyền độc lập trên cùng mỏ & loại */
    GameAnswer b = mine_right(&g, 22, 0, RES_WOOD, 0);
    CHECK(b.correct && b.granted && g.rights_count[1] == 1 && g.right[1][0][RES_WOOD].held);
}

static void test_wrong_answers_do_not_exhaust_pool(void) {
    Game g;
    new_game(&g, 0, 5);
    walk_to(&g, 11, gm_sites[1].x, gm_sites[1].y, 0);
    GameQuiz q;
    GameAnswer a;
    int distinct = 0;
    uint16_t seen[60];
    for (int i = 0; i < 60; i++) {                                                           /* sai liên tục: vẫn luôn có câu hợp lệ */
        CHECK(game_interact(&g, 11, RES_WOOD, 0, &q) == GE_OK);
        bool fresh = true;
        for (int k = 0; k < distinct; k++) if (seen[k] == q.question->id) fresh = false;
        if (fresh && distinct < 60) seen[distinct++] = q.question->id;
        CHECK(q.question->diff == QB_EASY);
        game_answer(&g, 11, q.session, (q.question->correct + 1) % 4, 0, &a);
    }
    CHECK(distinct >= 30);                                                                    /* xoay vòng qua nhiều câu, ít lặp */
}

/* ---------------- quyền khai thác, tick, tài nguyên ---------------- */
static void test_yields_per_tick(void) {
    Game g;
    new_game(&g, 0, 6);
    GameAdv adv;
    CHECK(mine_right(&g, 11, 0, RES_WOOD, 1000).granted);
    CHECK(mine_right(&g, 11, 1, RES_STONE, 1000).granted);
    CHECK(mine_right(&g, 11, 2, RES_IRON, 1000).granted);
    game_advance(&g, GE_TICK_MS - 1, &adv);                                                   /* chưa tới tick */
    CHECK(adv.ticks == 0 && g.res[0][RES_WOOD] == 0);
    game_advance(&g, GE_TICK_MS, &adv);
    CHECK(adv.ticks == 1 && g.res[0][RES_WOOD] == 30 && g.res[0][RES_STONE] == 15 && g.res[0][RES_IRON] == 5 && g.res[0][RES_GOLD] == 0);
    CHECK(g.res[1][RES_WOOD] == 0 && g.res[2][RES_WOOD] == 0);                                // chỉ đội có quyền
    game_advance(&g, GE_TICK_MS, &adv);                                                       /* gọi lại cùng thời điểm: không tính trùng */
    CHECK(adv.ticks == 0 && g.res[0][RES_WOOD] == 30);
    game_advance(&g, 2 * GE_TICK_MS + 5, &adv);
    CHECK(adv.ticks == 1 && g.res[0][RES_WOOD] == 60 && g.res[0][RES_STONE] == 30 && g.res[0][RES_IRON] == 10);
    /* tick đến muộn: 10 tick trong một lần xử lý = đúng 10 lần, không mất, không nhân đôi */
    game_advance(&g, 12 * GE_TICK_MS + 1, &adv);
    CHECK(adv.ticks == 10 && g.res[0][RES_WOOD] == 12 * 30 && g.res[0][RES_STONE] == 12 * 15 && g.res[0][RES_IRON] == 12 * 5);
    CHECK(g.ticks_done == 12 && g.next_tick_ms == 13 * GE_TICK_MS);
    /* nhiều mỏ cùng loại, nhiều đội */
    mine_right(&g, 11, 3, RES_WOOD, 12 * GE_TICK_MS + 1);
    mine_right(&g, 22, 0, RES_WOOD, 12 * GE_TICK_MS + 1);
    mine_right(&g, 22, 4, RES_IRON, 12 * GE_TICK_MS + 1);
    game_advance(&g, 13 * GE_TICK_MS, &adv);
    CHECK(g.res[0][RES_WOOD] == 12 * 30 + 60 && g.res[1][RES_WOOD] == 30 && g.res[1][RES_IRON] == 5 && g.res[1][RES_STONE] == 0);
}

static void test_right_timing_around_tick(void) {
    Game g;
    new_game(&g, 0, 7);
    GameAdv adv;
    /* Trả lời đúng ở 29,9 s nhưng vòng lặp chậm tới 30,5 s mới xử lý: engine xử lý tick TRƯỚC khi áp lệnh (match.c gọi advance trước) */
    game_advance(&g, GE_TICK_MS + 500, &adv);
    CHECK(adv.ticks == 1);
    CHECK(mine_right(&g, 11, 0, RES_WOOD, GE_TICK_MS + 500).granted);
    CHECK(g.res[0][RES_WOOD] == 0);                                                           /* quyền cấp sau tick 1: bắt đầu trả từ tick 2 */
    game_advance(&g, 2 * GE_TICK_MS, &adv);
    CHECK(g.res[0][RES_WOOD] == 30);
    /* quyền cấp đúng vào thời điểm tick: tick tính trước, nên không được trả cho tick đó */
    mine_right(&g, 11, 1, RES_STONE, 3 * GE_TICK_MS);
    game_advance(&g, 3 * GE_TICK_MS, &adv);
    CHECK(g.res[0][RES_STONE] == 15);                                                         /* since == tick: tính (<=) */
}

static void test_rights_limit(void) {
    Game g;
    new_game(&g, 0, 8);
    int granted = 0;
    for (int m = 0; m < GM_MINES; m++) for (int r = 0; r < 3; r++) if (mine_right(&g, 11, m, r, 0).granted) granted++;
    CHECK(granted == GM_MINES * GE_MINE_RES && g.rights_count[0] == 18 && g.rights_count[1] == 0);
    GameAdv adv;
    game_advance(&g, GE_TICK_MS, &adv);
    CHECK(g.res[0][RES_WOOD] == 6 * 30 && g.res[0][RES_STONE] == 6 * 15 && g.res[0][RES_IRON] == 6 * 5);
}

static void test_overflow_saturates(void) {
    Game g;
    new_game(&g, 0, 9);
    g.res[0][RES_WOOD] = GE_RES_MAX - 10;
    mine_right(&g, 11, 0, RES_WOOD, 0);
    GameAdv adv;
    game_advance(&g, 5 * GE_TICK_MS, &adv);
    CHECK(g.res[0][RES_WOOD] == GE_RES_MAX);                                                  /* bão hòa, không tràn */
}

/* ---------------- đồng hồ trận ---------------- */
static void test_match_timer(void) {
    Game g;
    new_game(&g, 1000, 10);
    GameAdv adv;
    mine_right(&g, 11, 0, RES_WOOD, 1000);
    CHECK(game_remaining_ms(&g, 1000) == GE_MATCH_MS && game_next_deadline(&g) == 1000 + GE_TICK_MS);
    int64_t end = 1000 + GE_MATCH_MS;
    game_advance(&g, end - 1, &adv);                                                          /* tới sát deadline */
    CHECK(g.state == GS_RUNNING && !adv.finished_now && g.ticks_done == 480 - 1 && g.res[0][RES_WOOD] == 479 * 30);
    CHECK(game_next_deadline(&g) == end && game_remaining_ms(&g, end - 1) == 1);
    game_advance(&g, end, &adv);
    CHECK(adv.finished_now && g.state == GS_FINISHED && adv.ticks == 1 && g.res[0][RES_WOOD] == 480 * 30);   /* tick cuối trùng deadline */
    uint32_t ver = g.version;
    game_advance(&g, end + 10 * GE_TICK_MS, &adv);                                            /* về sau: không gì thay đổi, không finished lần hai */
    CHECK(!adv.finished_now && adv.ticks == 0 && g.res[0][RES_WOOD] == 480 * 30 && g.version == ver && game_next_deadline(&g) == 0);
    GameQuiz q;
    GameAnswer a;
    CHECK(game_move(&g, 22, 33, 16, end) == GE_E_FINISHED);
    CHECK(game_interact(&g, 11, RES_STONE, end, &q) == GE_E_FINISHED);
    CHECK(game_answer(&g, 11, 1, 0, end, &a) == GE_E_FINISHED);
    CHECK(g.version == ver && game_remaining_ms(&g, end) == 0);
    /* trận bị bỏ lỡ cả tiếng đồng hồ: một lần advance vẫn trả đúng 480 tick rồi kết thúc */
    Game h;
    new_game(&h, 0, 11);
    mine_right(&h, 11, 0, RES_IRON, 0);
    game_advance(&h, GE_MATCH_MS * 3, &adv);
    CHECK(h.ticks_done == 480 && adv.ticks == 480 && adv.finished_now && h.res[0][RES_IRON] == 480 * 5);
    /* match ngắn cho test tích hợp: chu kỳ 100 ms, 1 s */
    GameParams p;
    game_params_default(&p);
    p.tick_ms = 100; p.match_ms = 1000; p.move_cooldown_ms = 0;
    Game s;
    game_init(&s, &bank, &p, 1, 1, 0, mem, 3);
    mine_right(&s, 11, 0, RES_WOOD, 0);
    game_advance(&s, 5000, &adv);
    CHECK(s.res[0][RES_WOOD] == 10 * 30 && adv.finished_now);
}

/* ---------------- xếp hạng ---------------- */
static void test_ranking(void) {
    Game g;
    new_game(&g, 0, 12);
    int o[3];
    game_rank(&g, o);
    CHECK(o[0] == 0 && o[1] == 1 && o[2] == 2);                                               /* hòa hết: theo số đội */
    g.res[1][RES_WOOD] = 5;
    game_rank(&g, o);
    CHECK(o[0] == 1);                                                                         /* gỗ là tiêu chí cuối (tạm thời) */
    g.res[2][RES_STONE] = 1;
    game_rank(&g, o);
    CHECK(o[0] == 2 && o[1] == 1 && o[2] == 0);                                               /* đá hơn gỗ */
    g.res[0][RES_IRON] = 1;
    game_rank(&g, o);
    CHECK(o[0] == 0);                                                                         /* sắt hơn đá */
    g.res[1][RES_GOLD] = 1;
    game_rank(&g, o);
    CHECK(o[0] == 1 && o[1] == 0 && o[2] == 2);                                               /* vàng cao nhất */
}

/* ---------------- mã hóa message ---------------- */
/* QUIZ_DATA có đúng các trường đã khai báo và không gì thêm: không chỗ nào để lộ đáp án/lời giải. */
static void test_quiz_payload_has_no_answer(void) {
    QBank bank;
    char err[160];
    CHECK(qbank_load(&bank, GE_QBANK_PATH, err, sizeof(err)) == 0);
    for (int i = 0; i < bank.n; i++) {
        const Question *q = &bank.q[i];
        GpQuiz in, out;
        memset(&in, 0, sizeof(in));
        in.session = 7; in.mine = 1; in.res = 2; in.question_id = q->id;
        snprintf(in.text, sizeof(in.text), "%s", q->text);
        for (int k = 0; k < 4; k++) snprintf(in.opt[k], sizeof(in.opt[k]), "%s", q->opt[k]);
        uint8_t buf[1400];
        size_t n = gp_pack_quiz(buf, sizeof(buf), &in);
        size_t want = 4 + 1 + 1 + 2 + 1 + strlen(q->text);
        for (int k = 0; k < 4; k++) want += 1 + strlen(q->opt[k]);
        CHECK(n == want && gp_unpack_quiz(buf, n, &out));                          /* không byte thừa */
        CHECK(!gp_unpack_quiz(buf, n + 1, &out) || n + 1 == n);                    /* byte thừa bị từ chối */
        buf[n] = 0;
        CHECK(!strstr((const char *)buf + 8, q->explanation) || q->explanation[0] == 0);
    }
}

static void test_protocol_codecs(void) {
    Game g;
    new_game(&g, 0, 13);
    uint8_t buf[2048];
    GpSnapshot s;
    memset(&s, 0, sizeof(s));
    s.version = 9; s.state = 1; s.remaining_ms = 123456; s.next_tick_ms = 777; s.ticks = 3; s.res[1][RES_IRON] = 42; s.rights[2] = 0x5;
    s.n = 2;
    s.p[0] = (GpPlayer){ 11, 1, 32, 16, 1, "alice" };
    s.p[1] = (GpPlayer){ 22, 2, 12, 6, 0, "bobby" };
    size_t n = gp_pack_snapshot(buf, sizeof(buf), &s);
    GpSnapshot r;
    CHECK(n >= 78 && cq_payload_valid(CQ_GAME_SNAPSHOT, buf, n) && gp_unpack_snapshot(buf, n, &r));
    CHECK(r.version == 9 && r.remaining_ms == 123456 && r.res[1][RES_IRON] == 42 && r.rights[2] == 5 && r.n == 2 && !strcmp(r.p[1].name, "bobby") && r.p[1].x == 12);
    CHECK(!gp_unpack_snapshot(buf, n - 1, &r) && !gp_unpack_snapshot(buf, 10, &r));
    buf[n++] = 0;
    CHECK(!gp_unpack_snapshot(buf, n, &r));                                                   /* dư byte */
    /* quiz: không có chỗ nào cho đáp án / giải thích */
    GameQuiz q;
    walk_to(&g, 11, gm_sites[0].x, gm_sites[0].y, 0);
    CHECK(game_interact(&g, 11, RES_STONE, 0, &q) == GE_OK);
    GpQuiz gq;
    memset(&gq, 0, sizeof(gq));
    gq.session = q.session; gq.mine = q.mine; gq.res = q.res; gq.question_id = q.question->id;
    snprintf(gq.text, sizeof(gq.text), "%s", q.question->text);
    for (int i = 0; i < 4; i++) snprintf(gq.opt[i], sizeof(gq.opt[i]), "%s", q.question->opt[i]);
    n = gp_pack_quiz(buf, sizeof(buf), &gq);
    GpQuiz back;
    CHECK(n > 0 && cq_payload_valid(CQ_QUIZ_DATA, buf, n) && gp_unpack_quiz(buf, n, &back) && !strcmp(back.text, q.question->text));
    CHECK(!memmem(buf, n, q.question->explanation, strlen(q.question->explanation)));        /* lời giải thích không được gửi */
    CHECK(n == 8 + 5 + strlen(q.question->text) + strlen(q.question->opt[0]) + strlen(q.question->opt[1]) + strlen(q.question->opt[2]) + strlen(q.question->opt[3]));
    int x, y, c;
    uint32_t sess;
    n = gp_pack_move_request(buf, sizeof(buf), 33, 17);
    CHECK(n == 2 && gp_unpack_move_request(buf, n, &x, &y) && x == 33 && y == 17);
    n = gp_pack_answer(buf, sizeof(buf), 5, 3);
    CHECK(n == 5 && gp_unpack_answer(buf, n, &sess, &c) && sess == 5 && c == 3);
    GpPlayerMoved pm = { 4, 11, 5, 6, 1 }, pm2;
    n = gp_pack_player_moved(buf, sizeof(buf), &pm);
    CHECK(n == 11 && gp_unpack_player_moved(buf, n, &pm2) && pm2.user_id == 11 && pm2.x == 5);
    GpQuizResult qr = { 5, 1, 1, 2, 1 }, qr2;
    n = gp_pack_quiz_result(buf, sizeof(buf), &qr);
    CHECK(n == 8 && gp_unpack_quiz_result(buf, n, &qr2) && qr2.status == 1 && qr2.mine == 2);
    buf[5] = 9;
    CHECK(!gp_unpack_quiz_result(buf, n, &qr2));                                              /* status ngoài miền */
    GpRight rt = { 3, 1, 4, 2, 1 }, rt2;
    n = gp_pack_right(buf, sizeof(buf), &rt);
    CHECK(n == 8 && gp_unpack_right(buf, n, &rt2) && rt2.team == 1 && rt2.mine == 4);
    GpResources rs, rs2;
    memset(&rs, 0, sizeof(rs));
    rs.version = 2; rs.tick_no = 7; rs.res[2][RES_WOOD] = 90;
    n = gp_pack_resources(buf, sizeof(buf), &rs);
    CHECK(n == 56 && cq_payload_valid(CQ_RESOURCE_UPDATED, buf, n) && gp_unpack_resources(buf, n, &rs2) && rs2.res[2][0] == 90 && rs2.tick_no == 7);
    GpTimeSync ts = { 1, 5000, 100, 1 }, ts2;
    n = gp_pack_time_sync(buf, sizeof(buf), &ts);
    CHECK(n == 13 && gp_unpack_time_sync(buf, n, &ts2) && ts2.remaining_ms == 5000);
    GpFinished fin, fin2;
    memset(&fin, 0, sizeof(fin));
    fin.version = 8; fin.ticks = 480; fin.n = 3;
    for (int i = 0; i < 3; i++) { fin.r[i].team = (uint8_t)(2 - i); fin.r[i].res[0] = (uint32_t)(i * 10); }
    n = gp_pack_finished(buf, sizeof(buf), &fin);
    CHECK(n == 9 + 3 * 18 && gp_unpack_finished(buf, n, &fin2) && fin2.n == 3 && fin2.r[0].team == 2 && fin2.r[2].res[0] == 20);
    CHECK(!cq_payload_valid(CQ_MOVE_REQUEST, buf, 3) && !cq_payload_valid(CQ_QUIZ_ANSWER, buf, 4));
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    RUN(test_map);
    RUN(test_interaction_zone);
    RUN(test_question_bank);
    RUN(test_init_and_question_assignment);
    RUN(test_movement);
    RUN(test_quiz_sessions);
    RUN(test_wrong_answers_do_not_exhaust_pool);
    RUN(test_yields_per_tick);
    RUN(test_right_timing_around_tick);
    RUN(test_rights_limit);
    RUN(test_overflow_saturates);
    RUN(test_match_timer);
    RUN(test_ranking);
    RUN(test_quiz_payload_has_no_answer);
    RUN(test_protocol_codecs);
    TEST_END();
}
