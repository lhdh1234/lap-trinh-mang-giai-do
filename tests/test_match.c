/* Integration tests for Phase 4 (Game Engine): the real cq_server driven by real TCP clients through the same client model
 * the Terminal UI uses. Server timing is shortened with --tick-ms/--match-ms/--move-cooldown-ms so that a 4-hour match
 * and 30-second ticks are exercised in seconds (no sleeping for hours). Server binary: $CQ_SERVER_BIN or build/cq_server. */
#pragma GCC diagnostic ignored "-Wunused-function"
#include "check.h"
#include "conquest/client_model.h"
#include "conquest/netutil.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---------- server control ---------- */
typedef struct { pid_t pid; int port; char db[160]; } Srv;
static pid_t g_started[64];
static int g_nstarted, g_seq;
static void kill_leftovers(void) { for (int i = 0; i < g_nstarted; i++) kill(g_started[i], SIGKILL); }

static Srv srv_start(const char *args) {
    const char *bin = getenv("CQ_SERVER_BIN");
    if (!bin) bin = "build/cq_server";
    Srv s = { 0, 0, "" };
    snprintf(s.db, sizeof(s.db), "build/test-match-%d-%d.db", (int)getpid(), g_seq++);
    unlink(s.db);
    char copy[512];
    snprintf(copy, sizeof(copy), "%s", args);
    char *argv[40];
    int n = 0;
    argv[n++] = (char *)bin; argv[n++] = "--port"; argv[n++] = "0"; argv[n++] = "--pwhash-fast";
    argv[n++] = "--db"; argv[n++] = s.db; argv[n++] = "--worker-idle-ms"; argv[n++] = "30000";
    for (char *t = strtok(copy, " "); t && n < 38; t = strtok(NULL, " ")) argv[n++] = t;
    argv[n] = NULL;
    int pfd[2];
    if (pipe(pfd) < 0) { perror("pipe"); exit(2); }
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(pfd[1], STDOUT_FILENO);
        int lg = open("build/test-match-server.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (lg >= 0) dup2(lg, STDERR_FILENO);
        close(pfd[0]); close(pfd[1]);
        execv(bin, argv);
        _exit(127);
    }
    close(pfd[1]);
    s.pid = pid;
    char line[64] = "";
    size_t len = 0;
    struct pollfd p = { pfd[0], POLLIN, 0 };
    int64_t deadline = cq_now_ms() + 8000;
    while (len + 1 < sizeof(line) && cq_now_ms() < deadline && !memchr(line, '\n', len)) {
        if (poll(&p, 1, 200) > 0) { ssize_t r = read(pfd[0], line + len, sizeof(line) - 1 - len); if (r <= 0) break; len += (size_t)r; }
    }
    line[len] = 0;
    sscanf(line, "LISTENING %d", &s.port);
    close(pfd[0]);
    if (g_nstarted == 0) atexit(kill_leftovers);
    if (g_nstarted < 64) g_started[g_nstarted++] = pid;
    return s;
}

static int srv_stop(Srv *s, int sig, int timeout_ms) {
    kill(s->pid, sig);
    int64_t deadline = cq_now_ms() + timeout_ms;
    int result = -1;
    while (cq_now_ms() < deadline) {
        int st;
        pid_t r = waitpid(s->pid, &st, WNOHANG);
        if (r == s->pid) {
            for (int i = 0; i < g_nstarted; i++) if (g_started[i] == s->pid) g_started[i] = g_started[--g_nstarted];
            result = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
            break;
        }
        usleep(10000);
    }
    unlink(s->db);
    return result;
}

static int children_of(pid_t parent, pid_t *out, int max, int *zombies) {
    int n = 0;
    if (zombies) *zombies = 0;
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d)) != NULL) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[320], buf[512];
        snprintf(path, sizeof(path), "/proc/%s/stat", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        size_t r = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        buf[r] = 0;
        char *rp = strrchr(buf, ')');
        char state; int ppid;
        if (rp && sscanf(rp + 2, "%c %d", &state, &ppid) == 2 && ppid == parent) {
            if (state == 'Z' && zombies) (*zombies)++;
            if (n < max) out[n] = (pid_t)atoi(e->d_name);
            n++;
        }
    }
    if (d) closedir(d);
    return n;
}
static int fd_count(pid_t pid) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/fd", (int)pid);
    DIR *d = opendir(path);
    if (!d) return -1;
    int n = 0;
    while (readdir(d)) n++;
    closedir(d);
    return n - 2;
}
static pid_t lobby_pid(Srv *s) { pid_t kids[16]; return children_of(s->pid, kids, 16, NULL) > 0 ? kids[0] : 0; }

/* ---------- client helpers ---------- */
static int p_connected(const Client *c, void *a) { (void)a; return c->connected; }
static int p_closed(const Client *c, void *a) { (void)a; return c->closed; }
static int p_members(const Client *c, void *a) { return c->in_room && c->room.n == *(int *)a; }
static int p_nrooms(const Client *c, void *a) { return c->nrooms == *(int *)a; }
static int p_match(const Client *c, void *a) { (void)a; return c->match_started && c->have_bootstrap; }
static int p_pongs(const Client *c, void *a) { return c->pong_n >= *(unsigned *)a; }
static int p_event(const Client *c, void *a) { return c->event_code == *(int *)a; }
static int p_waiting_unready(const Client *c, void *a) {
    (void)a;
    if (!c->in_room || c->room.state != LB_ROOM_WAITING) return 0;
    for (int i = 0; i < c->room.n; i++) if (c->room.m[i].ready) return 0;
    return 1;
}

static Client *cnew(Srv *s) {
    Client *c = calloc(1, sizeof(*c));
    if (cl_connect(c, "127.0.0.1", (uint16_t)s->port, "test-client", 3000) != 0) { c->closed = true; return c; }
    cl_wait_until(c, p_connected, NULL, 3000);
    return c;
}
static int call(Client *c, uint32_t req) { return cl_call(c, req, 4000); }
static Client *login_as(Srv *s, const char *name) {
    Client *c = cnew(s);
    if (call(c, cl_register(c, name, "secret-pw")) != CQ_OK) printf("  register '%s' failed: %s\n", name, c->error_text);
    if (call(c, cl_login(c, name, "secret-pw")) != CQ_AUTH_OK) printf("  login '%s' failed: %s\n", name, c->error_text);
    return c;
}
static void cfree(Client *c) { if (!c) return; cl_close(c, false); free(c); }

/* Pumps every client until pred holds for all of them. */
static int wait_all(Client **cs, int n, int (*pred)(const Client *, void *), void *arg, int timeout_ms) {
    int64_t dl = cq_now_ms() + timeout_ms;
    for (;;) {
        int ok = 1;
        for (int i = 0; i < n; i++) if (!pred(cs[i], arg)) ok = 0;
        if (ok) return 1;
        if (cq_now_ms() > dl) return 0;
        struct pollfd pf[64];
        for (int i = 0; i < n; i++) pf[i] = (struct pollfd){ cs[i]->closed ? -1 : cl_fd(cs[i]), cs[i]->closed ? 0 : cl_events(cs[i]), 0 };
        poll(pf, (nfds_t)n, 30);
        for (int i = 0; i < n; i++) if (!cs[i]->closed) cl_pump(cs[i], pf[i].revents);
    }
}
static void pump(Client **cs, int n, int ms) {
    int64_t dl = cq_now_ms() + ms;
    while (cq_now_ms() < dl) {
        struct pollfd pf[64];
        for (int i = 0; i < n; i++) pf[i] = (struct pollfd){ cs[i]->closed ? -1 : cl_fd(cs[i]), cs[i]->closed ? 0 : cl_events(cs[i]), 0 };
        poll(pf, (nfds_t)n, 10);
        for (int i = 0; i < n; i++) if (!cs[i]->closed) cl_pump(cs[i], pf[i].revents);
    }
}
static bool err_is(Client *c, int type, int code) { return type == CQ_ERROR && c->error_code == code; }

/* Builds a room of `n` users already in teams, all Ready except (optionally) the host. cs[0] is the host. */
static void make_room(Srv *s, Client **cs, int n, const char *prefix, const char *room, const int *teams, bool host_ready) {
    char name[32];
    for (int i = 0; i < n; i++) { snprintf(name, sizeof(name), "%s%d", prefix, i); cs[i] = login_as(s, name); }
    call(cs[0], cl_create_room(cs[0], room));
    uint32_t id = cs[0]->room.id;
    for (int i = 1; i < n; i++) call(cs[i], cl_join_room(cs[i], id));
    for (int i = 0; i < n; i++) call(cs[i], cl_join_team(cs[i], teams[i]));
    for (int i = host_ready ? 0 : 1; i < n; i++) call(cs[i], cl_ready(cs[i], true));
}

#include "conquest/game.h"
#include "conquest/qbank.h"

static QBank g_bank;

/* ---------- game helpers ---------- */
typedef struct { uint32_t user; int x, y; } PosArg;
static int p_snap(const Client *c, void *a) { (void)a; return c->have_snapshot; }
static int p_finished(const Client *c, void *a) { (void)a; return c->have_finished; }
static int p_pos(const Client *c, void *a) {
    const PosArg *p = a;
    const GpPlayer *g = cl_game_player(c, p->user);
    return g && g->x == p->x && g->y == p->y;
}
static int p_conn(const Client *c, void *a) { const GpPlayer *g = cl_game_player(c, *(uint32_t *)a); return g && !g->connected; }
typedef struct { int team, res; uint32_t min; } ResArg;
static int p_res(const Client *c, void *a) { const ResArg *r = a; return c->have_snapshot && c->snap.res[r->team][r->res] >= r->min; }
typedef struct { int team, mine, res; } RightArg;
static int p_right(const Client *c, void *a) {
    const RightArg *r = a;
    return c->have_snapshot && (c->snap.rights[r->team] >> (r->mine * GE_MINE_RES + r->res) & 1u);
}
static bool has_right(const Client *c, int team, int mine, int res) { RightArg r = { team, mine, res }; return p_right(c, &r); }

static Srv start_game_server(const char *extra) {
    char args[256];
    snprintf(args, sizeof(args), "--tick-ms 400 --match-ms 6000 --move-cooldown-ms 0 %s", extra);
    return srv_start(args);
}

/* Walks the player to (tx,ty) one grid step at a time, like the UI does. Returns true when every step was accepted. */
static bool walk_to(Client *c, int tx, int ty) {
    const GpPlayer *me = cl_game_player(c, c->user_id);
    if (!me) return false;
    int x = me->x, y = me->y;
    while (x != tx || y != ty) {
        int nx = x, ny = y;
        if (x != tx) nx += tx > x ? 1 : -1; else ny += ty > y ? 1 : -1;
        if (call(c, cl_move(c, nx, ny)) != CQ_MOVE_RESULT) return false;
        x = nx; y = ny;
    }
    return true;
}
static int correct_for(const Client *c) { const Question *q = qbank_find(&g_bank, c->quiz.question_id); return q ? q->correct : -1; }

/* Room of two players (teams 1 and 2) -> match started and snapshot received. */
static void start_two(Srv *s, Client **cs, const char *prefix, const char *room) {
    const int teams[2] = { 1, 2 };
    make_room(s, cs, 2, prefix, room, teams, true);
    call(cs[0], cl_start_match(cs[0]));
    wait_all(cs, 2, p_match, NULL, 8000);
    wait_all(cs, 2, p_snap, NULL, 3000);
}

static int count_zombies_after(Srv *s) {
    int z = -1;
    for (int i = 0; i < 60; i++) { pid_t k[8]; int n = children_of(s->pid, k, 8, &z); if (n == 1 && z == 0) break; usleep(50000); }
    return z;
}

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
