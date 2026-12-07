/* Harness for the real-TCP integration tests (Phase 4/5): spawns cq_server, drives it through the Terminal-UI client model. */
#ifndef CQ_NET_HARNESS_H
#define CQ_NET_HARNESS_H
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
        { int r_ = call(c, cl_move(c, nx, ny)); if (r_ != CQ_MOVE_RESULT) { printf("  walk_to: r=%d err=%s nc=%s closed=%d st=%d (%d,%d)->(%d,%d)\n", r_, c->error_text, c->nc.error, c->closed, (int)c->nc.state, x, y, nx, ny); return false; } }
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

#endif
