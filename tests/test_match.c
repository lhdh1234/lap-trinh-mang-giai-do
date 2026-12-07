#include "net_harness.h"

/* ======================= TESTS ======================= */
static void test_snapshot_and_identity(void) {
    Srv s = start_game_server("");
    Client *cs[2];
    start_two(&s, cs, "id", "Snap");
    for (int i = 0; i < 2; i++) {
        const Client *c = cs[i];
        CHECK(c->have_snapshot && c->snap.state == GS_RUNNING && c->snap.n == 2);
        CHECK(c->snap.remaining_ms > 0 && c->snap.remaining_ms <= 6000);
        const GpPlayer *me = cl_game_player(c, c->user_id);
        CHECK(me && me->x == LB_MOCK_SPAWN_X && me->y == LB_MOCK_SPAWN_Y && me->team == c->match.team && me->connected);
        CHECK(me && !strcmp(me->name, c->username));
        for (int t = 0; t < LB_TEAMS; t++) { CHECK(c->snap.rights[t] == 0); for (int k = 0; k < 4; k++) CHECK(c->snap.res[t][k] == 0); }
    }
    for (int i = 0; i < 2; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_mining_flow_and_finish(void) {
    Srv s = start_game_server("");
    Client *cs[2];
    start_two(&s, cs, "mn", "Mine");
    Client *a = cs[0], *b = cs[1];
    uint32_t ua = a->user_id;
    CHECK(walk_to(a, gm_sites[0].x, gm_sites[0].y));                                  /* M1 */
    PosArg pa = { ua, gm_sites[0].x, gm_sites[0].y };
    CHECK(wait_all(cs, 2, p_pos, &pa, 3000));                                         /* both clients see the move */
    CHECK(call(a, cl_interact(a, 0)) == CQ_QUIZ_DATA && a->have_quiz && a->quiz.mine == 0 && a->quiz.res == 0);
    CHECK(a->quiz.text[0] && a->quiz.opt[0][0] && a->quiz.opt[3][0] && qbank_find(&g_bank, a->quiz.question_id)->diff == QB_EASY);
    int right = correct_for(a);
    CHECK(right >= 0);
    uint32_t sess = a->quiz.session;
    CHECK(call(a, cl_answer(a, (right + 1) % 4)) == CQ_QUIZ_RESULT && a->quiz_result.correct == 0 && a->quiz_result.status == 0);
    CHECK(!has_right(a, 0, 0, 0));                                                    /* wrong answer: no mining right */
    CHECK(!a->have_quiz);
    CHECK(err_is(a, call(a, nc_send(&a->nc, CQ_QUIZ_ANSWER, (uint8_t[]){ sess >> 24, sess >> 16, sess >> 8, sess, 0 }, 5)), CQ_E_NO_QUIZ));   /* replay of a used session */
    CHECK(call(a, cl_interact(a, 0)) == CQ_QUIZ_DATA);                                 /* retry at once, no penalty */
    right = correct_for(a);
    CHECK(a->quiz.session != sess);
    CHECK(call(a, cl_answer(a, right)) == CQ_QUIZ_RESULT && a->quiz_result.correct == 1 && a->quiz_result.status == 1);
    RightArg ra = { 0, 0, 0 };
    CHECK(wait_all(cs, 2, p_right, &ra, 3000));                                       /* the other team's client sees the right too */
    CHECK(err_is(a, call(a, cl_interact(a, 0)), CQ_E_HAVE_RIGHT));                    /* already mined by this team */
    ResArg wood = { 0, RES_WOOD, GE_YIELD_WOOD };
    CHECK(wait_all(cs, 2, p_res, &wood, 3000));
    CHECK(wait_all(cs, 2, p_finished, NULL, 9000));                                   /* match ends on its own clock */
    for (int i = 0; i < 2; i++) {
        const Client *c = cs[i];
        CHECK(c->snap.res[0][RES_WOOD] >= GE_YIELD_WOOD && c->snap.res[0][RES_WOOD] % GE_YIELD_WOOD == 0);   /* only whole ticks are ever paid */
        CHECK(c->snap.res[0][RES_STONE] == 0 && c->snap.res[0][RES_IRON] == 0 && c->snap.res[0][RES_GOLD] == 0);
        CHECK(c->snap.res[1][RES_WOOD] == 0 && c->snap.res[2][RES_WOOD] == 0);       /* other teams own nothing */
        CHECK(c->finished.n == LB_TEAMS && c->finished.r[0].team == 0 && c->finished.r[0].res[RES_WOOD] == c->snap.res[0][RES_WOOD]);
        CHECK(c->snap.state == GS_FINISHED);
    }
    CHECK(a->snap.res[0][RES_WOOD] == b->snap.res[0][RES_WOOD]);                      /* both clients saw the same totals */
    uint32_t final_wood = a->snap.res[0][RES_WOOD];
    pump(cs, 2, 1200);                                                                /* no tick, no second MATCH_FINISHED after the end */
    CHECK(a->finished_n == 1 && b->finished_n == 1);
    CHECK(a->snap.res[0][RES_WOOD] == final_wood && b->snap.res[0][RES_WOOD] == final_wood);
    CHECK(err_is(a, call(a, cl_move(a, gm_sites[0].x + 1, gm_sites[0].y)), CQ_E_GAME_OVER));    /* state is frozen */
    CHECK(err_is(b, call(b, cl_interact(b, 0)), CQ_E_GAME_OVER));
    for (int i = 0; i < 2; i++) cl_close(cs[i], true);
    CHECK(count_zombies_after(&s) == 0);
    for (int i = 0; i < 2; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_server_rejects_cheating(void) {
    Srv s = start_game_server("--match-ms 30000");
    Client *cs[2];
    start_two(&s, cs, "ch", "Cheat");
    Client *a = cs[0], *b = cs[1];
    int x = LB_MOCK_SPAWN_X, y = LB_MOCK_SPAWN_Y;
    CHECK(err_is(a, call(a, cl_move(a, x + 5, y)), CQ_E_BAD_MOVE));                   /* teleport */
    CHECK(err_is(a, call(a, cl_move(a, x + 1, y + 1)), CQ_E_BAD_MOVE));               /* diagonal */
    CHECK(err_is(a, call(a, cl_move(a, x, y)), CQ_E_BAD_MOVE));                       /* no-op */
    CHECK(err_is(a, call(a, cl_move(a, 0, 0)), CQ_E_BAD_MOVE));                       /* outside the map */
    CHECK(err_is(a, call(a, cl_move(a, 255, 255)), CQ_E_BAD_MOVE));
    CHECK(err_is(a, call(a, cl_interact(a, 0)), CQ_E_NO_MINE));                       /* not standing on a mine */
    CHECK(err_is(a, call(a, cl_interact(a, 9)), CQ_E_INVALID_INPUT));                 /* no such resource */
    uint8_t fake[5] = { 0, 0, 0, 77, 0 };
    CHECK(err_is(a, call(a, nc_send(&a->nc, CQ_QUIZ_ANSWER, fake, 5)), CQ_E_NO_QUIZ));  /* answer without a question */
    CHECK(err_is(a, call(a, cl_create_room(a, "x")), CQ_E_BAD_STATE));                /* lobby commands are closed in a match */
    CHECK(!a->closed && !b->closed);                                                  /* refusals never close the connection */
    CHECK(walk_to(a, gm_sites[0].x, gm_sites[0].y));
    CHECK(call(a, cl_interact(a, 1)) == CQ_QUIZ_DATA);                                /* stone: medium question */
    CHECK(qbank_find(&g_bank, a->quiz.question_id)->diff == QB_MEDIUM);
    uint32_t sess = a->quiz.session;
    uint8_t steal[5] = { sess >> 24, sess >> 16, sess >> 8, sess, 0 };
    CHECK(err_is(b, call(b, nc_send(&b->nc, CQ_QUIZ_ANSWER, steal, 5)), CQ_E_NO_QUIZ));    /* somebody else's session */
    CHECK(call(a, cl_move(a, gm_sites[0].x + 1, gm_sites[0].y)) == CQ_MOVE_RESULT);    /* a legal step cancels the open question */
    uint8_t bad_choice[5] = { sess >> 24, sess >> 16, sess >> 8, sess, 9 };
    CHECK(err_is(a, call(a, nc_send(&a->nc, CQ_QUIZ_ANSWER, bad_choice, 5)), CQ_E_NO_QUIZ));   /* the quiz was dropped by the move */
    CHECK(!has_right(a, 0, 0, 1) && !has_right(b, 0, 0, 1));
    for (int i = 0; i < 2; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_disconnect_in_the_middle_of_a_quiz(void) {
    Srv s = start_game_server("--match-ms 30000");
    Client *cs[2];
    start_two(&s, cs, "dq", "Drop");
    Client *a = cs[0], *b = cs[1];
    uint32_t ua = a->user_id;
    CHECK(walk_to(a, gm_sites[0].x, gm_sites[0].y));
    CHECK(call(a, cl_interact(a, 0)) == CQ_QUIZ_DATA);
    cl_close(a, false);                                                               /* vanishes with a question open */
    CHECK(wait_all(&b, 1, p_conn, &ua, 4000));                                        /* the other client is told */
    const GpPlayer *g = cl_game_player(b, ua);
    CHECK(g && !g->connected && g->x == gm_sites[0].x && g->y == gm_sites[0].y);      /* last position is kept */
    CHECK(!has_right(b, 0, 0, 0));                                                    /* the open question granted nothing */
    CHECK(walk_to(b, gm_sites[1].x, gm_sites[1].y));                                  /* the match goes on for the others */
    CHECK(call(b, cl_interact(b, 0)) == CQ_QUIZ_DATA);
    CHECK(call(b, cl_answer(b, correct_for(b))) == CQ_QUIZ_RESULT && b->quiz_result.status == 1);
    RightArg rb = { 1, 1, 0 };
    CHECK(wait_all(&b, 1, p_right, &rb, 2000));
    cfree(a); cfree(b);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_two_matches_in_parallel(void) {
    Srv s = start_game_server("--match-ms 30000");
    Client *m1[2], *m2[2];
    start_two(&s, m1, "pa", "Alpha");
    start_two(&s, m2, "pb", "Beta");
    CHECK(m1[0]->match.worker_pid != m2[0]->match.worker_pid && m1[0]->match.match_id != m2[0]->match.match_id);
    CHECK(walk_to(m1[0], gm_sites[0].x, gm_sites[0].y));
    CHECK(call(m1[0], cl_interact(m1[0], 0)) == CQ_QUIZ_DATA);
    CHECK(call(m1[0], cl_answer(m1[0], correct_for(m1[0]))) == CQ_QUIZ_RESULT && m1[0]->quiz_result.status == 1);
    ResArg wood = { 0, RES_WOOD, GE_YIELD_WOOD };
    CHECK(wait_all(m1, 2, p_res, &wood, 3000));                                       /* match 1 pays its team */
    pump(m2, 2, 1000);
    CHECK(m2[0]->snap.res[0][RES_WOOD] == 0 && m2[1]->snap.res[0][RES_WOOD] == 0);    /* match 2 is untouched */
    CHECK(m2[0]->snap.rights[0] == 0 && m2[1]->snap.rights[0] == 0);
    const GpPlayer *g = cl_game_player(m2[1], m1[0]->user_id);
    CHECK(g == NULL);                                                                 /* players of the other match are unknown here */
    CHECK(m2[0]->snap.n == 2 && m2[0]->snap.p[0].x == LB_MOCK_SPAWN_X);               /* and nobody moved over there */
    for (int i = 0; i < 2; i++) { cl_close(m1[i], true); cl_close(m2[i], true); }
    for (int i = 0; i < 2; i++) { cfree(m1[i]); cfree(m2[i]); }
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_move_cooldown_is_enforced_by_the_server(void) {
    Srv s = srv_start("--tick-ms 400 --match-ms 20000 --move-cooldown-ms 300");
    Client *cs[2];
    start_two(&s, cs, "cd", "Cool");
    Client *a = cs[0];
    int x = LB_MOCK_SPAWN_X, y = LB_MOCK_SPAWN_Y;
    CHECK(call(a, cl_move(a, x + 1, y)) == CQ_MOVE_RESULT);
    CHECK(err_is(a, call(a, cl_move(a, x + 2, y)), CQ_E_BAD_MOVE));                   /* too fast: speed hacks do not work */
    usleep(350000);
    CHECK(call(a, cl_move(a, x + 2, y)) == CQ_MOVE_RESULT);
    for (int i = 0; i < 2; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_matches_do_not_leak_descriptors_or_zombies(void) {
    Srv s = start_game_server("--match-ms 30000");
    int base_sup = -1, base_lobby = -1;
    for (int round = 0; round < 5; round++) {
        Client *cs[2];
        char pre[16];
        snprintf(pre, sizeof(pre), "lk%d_", round);
        start_two(&s, cs, pre, "Leak");
        CHECK(walk_to(cs[0], gm_sites[0].x, gm_sites[0].y));
        CHECK(call(cs[0], cl_interact(cs[0], 0)) == CQ_QUIZ_DATA);                    /* leave a quiz open on purpose */
        for (int i = 0; i < 2; i++) cl_close(cs[i], true);
        CHECK(count_zombies_after(&s) == 0);                                          /* worker exited and was reaped */
        for (int i = 0; i < 2; i++) cfree(cs[i]);
        if (round == 0) { base_sup = fd_count(s.pid); base_lobby = fd_count(lobby_pid(&s)); }   /* warm-up round = baseline */
    }
    printf("    fds supervisor %d->%d lobby %d->%d\n", base_sup, fd_count(s.pid), base_lobby, fd_count(lobby_pid(&s)));
    CHECK(fd_count(s.pid) == base_sup && fd_count(lobby_pid(&s)) == base_lobby);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    signal(SIGPIPE, SIG_IGN);
    char err[160];
    if (qbank_load(&g_bank, GE_QBANK_PATH, err, sizeof(err)) != 0) { fprintf(stderr, "question bank: %s\n", err); return 2; }
    RUN(test_snapshot_and_identity);
    RUN(test_mining_flow_and_finish);
    RUN(test_server_rejects_cheating);
    RUN(test_disconnect_in_the_middle_of_a_quiz);
    RUN(test_two_matches_in_parallel);
    RUN(test_move_cooldown_is_enforced_by_the_server);
    RUN(test_matches_do_not_leak_descriptors_or_zombies);
    TEST_END();
}
