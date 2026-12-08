/* Integration tests for Phase 3: the real cq_server (lobby worker + forked match workers) driven over TCP through
 * the same client model the Terminal UI uses. Each test starts its own server; players enter with a guest nickname.
 * Server binary: $CQ_SERVER_BIN or build/cq_server. */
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
typedef struct { pid_t pid; int port; } Srv;
static pid_t g_started[64];
static int g_nstarted;
static void kill_leftovers(void) { for (int i = 0; i < g_nstarted; i++) kill(g_started[i], SIGKILL); }

static Srv srv_start(const char *args) {
    const char *bin = getenv("CQ_SERVER_BIN");
    if (!bin) bin = "build/cq_server";
    Srv s = { 0, 0 };
    char copy[512];
    snprintf(copy, sizeof(copy), "%s", args);
    char *argv[40];
    int n = 0;
    argv[n++] = (char *)bin; argv[n++] = "--port"; argv[n++] = "0"; argv[n++] = "--worker-idle-ms"; argv[n++] = "30000";
    for (char *t = strtok(copy, " "); t && n < 38; t = strtok(NULL, " ")) argv[n++] = t;
    argv[n] = NULL;
    int pfd[2];
    if (pipe(pfd) < 0) { perror("pipe"); exit(2); }
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(pfd[1], STDOUT_FILENO);
        int lg = open("build/test-lobby-server.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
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
    if (call(c, cl_join_guest(c, name)) != CQ_GUEST_JOINED) printf("  join '%s' failed: %s\n", name, c->error_text);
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

/* ======================= GUEST SESSIONS ======================= */
/* Hand-built GUEST_JOIN (1 length byte + name bytes) so that the client helper cannot pre-filter bad input. */
static int raw_join(Client *c, const char *name, size_t n) {
    uint8_t buf[200];
    buf[0] = (uint8_t)n;
    memcpy(buf + 1, name, n);
    return call(c, nc_send(&c->nc, CQ_GUEST_JOIN, buf, n + 1));
}

static void test_guest_join_leave(void) {
    Srv s = srv_start("");
    Client *a = cnew(&s), *b = cnew(&s);
    CHECK(a->connected && b->connected);
    CHECK(call(a, cl_join_guest(a, "alice")) == CQ_GUEST_JOINED && a->logged_in && !strcmp(a->username, "alice") && a->user_id > 0);
    CHECK(err_is(b, call(b, cl_join_guest(b, "alice")), CQ_E_NAME_ALREADY_IN_USE));             /* duplicate nickname */
    CHECK(err_is(b, call(b, cl_join_guest(b, "ALICE")), CQ_E_NAME_ALREADY_IN_USE));             /* case-insensitive */
    CHECK(err_is(b, call(b, cl_join_guest(b, " alice ")), CQ_E_NAME_ALREADY_IN_USE));           /* trimmed before comparing */
    CHECK(!b->logged_in && !b->closed);                                                         /* stays on the name screen, no auto suffix */
    CHECK(err_is(a, call(a, cl_join_guest(a, "alice2")), CQ_E_ALREADY_JOINED));                 /* one session per connection */
    CHECK(err_is(a, call(a, cl_join_guest(a, "other-name")), CQ_E_ALREADY_JOINED));
    CHECK(!strcmp(a->username, "alice"));
    CHECK(call(b, cl_join_guest(b, "Trần Văn Đạt")) == CQ_GUEST_JOINED && !strcmp(b->username, "Trần Văn Đạt"));   /* Vietnamese UTF-8 */
    CHECK(b->user_id != a->user_id);                                                            /* server-assigned, unique */
    CHECK(call(a, cl_guest_leave(a)) == CQ_OK && !a->logged_in);
    CHECK(err_is(a, call(a, cl_list_rooms(a)), CQ_E_NO_SESSION));                               /* lobby closed again */
    CHECK(call(b, cl_join_guest(b, "alice")) == CQ_E_ALREADY_JOINED || b->logged_in);           /* b keeps its own session */
    Client *c = cnew(&s);
    CHECK(call(c, cl_join_guest(c, "alice")) == CQ_GUEST_JOINED);                               /* name released by GUEST_LEAVE */
    cl_close(c, false);                                                                         /* abrupt disconnect */
    int ok = 0;
    for (int i = 0; i < 40 && !ok; i++) { usleep(50000); ok = call(a, cl_join_guest(a, "alice")) == CQ_GUEST_JOINED; }
    CHECK(ok);                                                                                  /* name released on disconnect */
    cfree(a); cfree(b); cfree(c);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_guest_invalid_names(void) {
    Srv s = srv_start("");
    Client *a = cnew(&s);
    CHECK(err_is(a, raw_join(a, "ab", 2), CQ_E_INVALID_INPUT));                                 /* too short */
    CHECK(err_is(a, raw_join(a, "   ", 3), CQ_E_INVALID_INPUT));                                /* blank */
    CHECK(err_is(a, raw_join(a, "abcdefghijklmnopqrstu", 21), CQ_E_INVALID_INPUT));             /* 21 chars */
    CHECK(err_is(a, raw_join(a, "bad\x01name", 8), CQ_E_INVALID_INPUT));                        /* control char */
    CHECK(err_is(a, raw_join(a, "bad\x1b[31mred", 11), CQ_E_INVALID_INPUT));                    /* ANSI escape */
    CHECK(err_is(a, raw_join(a, "bad;name", 8), CQ_E_INVALID_INPUT));                           /* punctuation outside the policy */
    CHECK(err_is(a, raw_join(a, "\xff\xfe\xfd\xfc", 4), CQ_E_INVALID_INPUT));                   /* malformed UTF-8 */
    CHECK(err_is(a, raw_join(a, "a\xe2\x80\xae" "bc", 6), CQ_E_INVALID_INPUT));                 /* bidi override */
    CHECK(!a->closed && !a->logged_in);
    CHECK(call(a, cl_join_guest(a, "Nguyễn Hoàng")) == CQ_GUEST_JOINED);                        /* 12 chars, 14+ bytes: counted in characters */
    cfree(a);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_lobby_requires_session(void) {
    Srv s = srv_start("");
    Client *c = cnew(&s);
    CHECK(err_is(c, call(c, cl_list_rooms(c)), CQ_E_NO_SESSION));
    CHECK(err_is(c, call(c, cl_create_room(c, "x")), CQ_E_NO_SESSION));
    CHECK(err_is(c, call(c, cl_join_room(c, 1)), CQ_E_NO_SESSION));
    CHECK(err_is(c, call(c, cl_leave_room(c)), CQ_E_NO_SESSION));
    CHECK(err_is(c, call(c, cl_join_team(c, 1)), CQ_E_NO_SESSION));
    CHECK(err_is(c, call(c, cl_leave_team(c)), CQ_E_NO_SESSION));
    CHECK(err_is(c, call(c, cl_ready(c, true)), CQ_E_NO_SESSION));
    CHECK(err_is(c, call(c, cl_start_match(c)), CQ_E_NO_SESSION));
    CHECK(err_is(c, call(c, cl_guest_leave(c)), CQ_E_NO_SESSION));
    CHECK(!c->closed && !c->in_room);                                                          /* refused, but the connection is fine */
    CHECK(call(c, cl_join_guest(c, "erin")) == CQ_GUEST_JOINED);
    cfree(c);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_concurrent_same_name(void) {
    Srv s = srv_start("");
    enum { N = 6 };
    Client *c[N];
    uint32_t rq[N];
    for (int i = 0; i < N; i++) c[i] = cnew(&s);
    for (int i = 0; i < N; i++) rq[i] = cl_join_guest(c[i], "Racer");                           /* all requests in flight at once */
    int won = 0, lost = 0;
    for (int i = 0; i < N; i++) {
        int r = call(c[i], rq[i]);
        if (r == CQ_GUEST_JOINED) won++; else if (c[i]->error_code == CQ_E_NAME_ALREADY_IN_USE) lost++;
    }
    CHECK(won == 1 && lost == N - 1);                                                           /* exactly one session owns the nickname */
    for (int i = 0; i < N; i++) cfree(c[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_join_rate_limit(void) {
    Srv s = srv_start("--join-limit 4 --join-window-ms 1500");
    Client *a = cnew(&s);
    int limited = 0;
    for (int i = 0; i < 8 && !limited; i++) {
        char nm[16];
        snprintf(nm, sizeof(nm), "spam%02d", i);
        int r = call(a, cl_join_guest(a, nm));
        if (r == CQ_GUEST_JOINED) call(a, cl_guest_leave(a));
        else limited = a->error_code == CQ_E_RATE_LIMITED;
    }
    CHECK(limited);                                                                             /* session creation is rate limited per IP */
    sleep(2);
    CHECK(call(a, cl_join_guest(a, "afterwait")) == CQ_GUEST_JOINED);                           /* window expired */
    cfree(a);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_malformed_requests(void) {
    Srv s = srv_start("");
    Client *a = cnew(&s), *b = cnew(&s), *c = cnew(&s);
    uint8_t one = 1;
    nc_send(&a->nc, CQ_GUEST_JOIN, &one, 1);                                                         /* payload too short for the type */
    CHECK(cl_wait_until(a, p_closed, NULL, 3000) == 1 && a->error_code == CQ_E_BAD_PAYLOAD);
    uint8_t liar[4] = { 200, 'a', 'b', 'c' };                                                   /* well-sized, lies about string length */
    CHECK(err_is(b, call(b, nc_send(&b->nc, CQ_GUEST_JOIN, liar, sizeof(liar))), CQ_E_INVALID_INPUT));
    CHECK(!b->closed);
    CHECK(call(b, cl_join_guest(b, "frank")) == CQ_GUEST_JOINED);                                                                    /* still usable afterwards */
    nc_send(&c->nc, CQ_ROOM_LIST, (const uint8_t *)"\0\0", 2);                                  /* a server-to-client type */
    CHECK(cl_wait_until(c, p_closed, NULL, 3000) == 1 && c->error_code == CQ_E_BAD_STATE);
    cfree(a); cfree(b); cfree(c);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* ======================= LOBBY & ROOMS ======================= */
static void test_rooms_create_join_leave(void) {
    Srv s = srv_start("");
    Client *a = login_as(&s, "alice"), *b = login_as(&s, "bobby"), *d = login_as(&s, "dora");
    Client *all[3] = { a, b, d };
    CHECK(a->nrooms == 0 && b->nrooms == 0);                                                   /* empty lobby at login */
    unsigned before = b->room_list_updates;
    CHECK(call(a, cl_create_room(a, "Iron Keep")) == CQ_ROOM_STATE && a->in_room && a->room.n == 1);
    CHECK(a->room.host_user == a->user_id && !strcmp(a->room.name, "Iron Keep") && a->room.state == LB_ROOM_WAITING);
    int one = 1;
    CHECK(wait_all(&all[1], 2, p_nrooms, &one, 3000));                                         /* pushed to the others: nobody asked */
    CHECK(b->room_list_updates > before);
    CHECK(b->rooms[0].players == 1 && b->rooms[0].cap == LB_ROOM_CAP && !strcmp(b->rooms[0].host, "alice") && b->rooms[0].state == LB_ROOM_WAITING);
    CHECK(err_is(a, call(a, cl_create_room(a, "Second")), CQ_E_ALREADY_IN_ROOM));
    CHECK(err_is(b, call(b, cl_create_room(b, "   ")), CQ_E_INVALID_INPUT));
    CHECK(err_is(b, call(b, cl_join_room(b, 9999)), CQ_E_ROOM_NOT_FOUND));
    uint32_t id = b->rooms[0].id;
    CHECK(call(b, cl_join_room(b, id)) == CQ_ROOM_STATE && b->room.n == 2);
    int two = 2;
    Client *pair[2] = { a, b };
    CHECK(wait_all(pair, 2, p_members, &two, 3000));                                           /* host sees the new member without asking */
    CHECK(err_is(b, call(b, cl_join_room(b, id)), CQ_E_ALREADY_IN_ROOM));
    CHECK(call(d, cl_create_room(d, "Dora's")) == CQ_ROOM_STATE);
    CHECK(err_is(b, call(b, cl_join_room(b, d->room.id)), CQ_E_ALREADY_IN_ROOM));               /* never two rooms at once */
    CHECK(call(b, cl_leave_room(b)) == CQ_OK && !b->in_room);
    CHECK(err_is(b, call(b, cl_leave_room(b)), CQ_E_NOT_IN_ROOM));
    CHECK(wait_all(&all[0], 1, p_members, &one, 3000));
    CHECK(call(b, cl_join_room(b, d->room.id)) == CQ_ROOM_STATE);
    CHECK(call(b, cl_list_rooms(b)) == CQ_ROOM_LIST && b->nrooms == 2);
    for (int i = 0; i < 3; i++) cfree(all[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_room_full_and_empty_room_removed(void) {
    Srv s = srv_start("");
    Client *cs[LB_ROOM_CAP + 1];
    char n[16];
    for (int i = 0; i <= LB_ROOM_CAP; i++) { snprintf(n, sizeof(n), "user%02d", i); cs[i] = login_as(&s, n); }
    call(cs[0], cl_create_room(cs[0], "Crowd"));
    uint32_t id = cs[0]->room.id;
    for (int i = 1; i < LB_ROOM_CAP; i++) CHECK(call(cs[i], cl_join_room(cs[i], id)) == CQ_ROOM_STATE);
    CHECK(cs[0]->room.n == LB_ROOM_CAP || wait_all(cs, 1, p_members, &(int){ LB_ROOM_CAP }, 3000));
    CHECK(err_is(cs[LB_ROOM_CAP], call(cs[LB_ROOM_CAP], cl_join_room(cs[LB_ROOM_CAP], id)), CQ_E_ROOM_FULL));   /* the tenth player */
    CHECK(call(cs[LB_ROOM_CAP], cl_list_rooms(cs[LB_ROOM_CAP])) == CQ_ROOM_LIST && cs[LB_ROOM_CAP]->rooms[0].players == LB_ROOM_CAP);
    for (int i = 0; i < LB_ROOM_CAP; i++) call(cs[i], cl_leave_room(cs[i]));
    int zero = 0;
    CHECK(wait_all(&cs[LB_ROOM_CAP], 1, p_nrooms, &zero, 3000));                               /* empty room is removed */
    CHECK(call(cs[LB_ROOM_CAP], cl_join_room(cs[LB_ROOM_CAP], id)) == CQ_ERROR && cs[LB_ROOM_CAP]->error_code == CQ_E_ROOM_NOT_FOUND);
    for (int i = 0; i <= LB_ROOM_CAP; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_concurrent_join_never_exceeds_capacity(void) {
    Srv s = srv_start("");
    enum { N = 14 };
    Client *cs[N];
    char n[16];
    for (int i = 0; i < N; i++) { snprintf(n, sizeof(n), "racer%02d", i); cs[i] = login_as(&s, n); }
    call(cs[0], cl_create_room(cs[0], "Race"));
    uint32_t id = cs[0]->room.id, req[N];
    for (int i = 1; i < N; i++) req[i] = cl_join_room(cs[i], id);                              /* all JOINs are in flight together */
    int ok = 0, full = 0;
    for (int i = 1; i < N; i++) {
        int r = cl_wait_reply(cs[i], req[i], 4000);
        if (r == CQ_ROOM_STATE) ok++; else if (err_is(cs[i], r, CQ_E_ROOM_FULL)) full++;
    }
    CHECK(ok == LB_ROOM_CAP - 1 && full == N - LB_ROOM_CAP);
    CHECK(call(cs[0], cl_list_rooms(cs[0])) == CQ_ROOM_LIST && cs[0]->rooms[0].players == LB_ROOM_CAP);
    for (int i = 0; i < N; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_host_leaves_and_disconnects(void) {
    Srv s = srv_start("");
    Client *a = login_as(&s, "alice"), *b = login_as(&s, "bobby"), *c = login_as(&s, "carol"), *w = login_as(&s, "watch");
    call(a, cl_create_room(a, "Handover"));
    uint32_t id = a->room.id;
    call(b, cl_join_room(b, id));
    call(c, cl_join_room(c, id));
    Client *trio[2] = { b, c };
    int three = 3, two = 2;
    CHECK(wait_all(trio, 2, p_members, &three, 3000));
    CHECK(call(a, cl_leave_room(a)) == CQ_OK);                                                  /* host leaves: oldest member inherits */
    CHECK(wait_all(trio, 2, p_members, &two, 3000));
    CHECK(b->room.host_user == b->user_id && c->room.host_user == b->user_id);
    int ev = LB_EVT_HOST_CHANGED;
    CHECK(wait_all(trio, 2, p_event, &ev, 3000) && strstr(b->event_text, "bobby") != NULL);
    cl_close(b, false);                                                                         /* the new host vanishes without a word */
    int one = 1;
    CHECK(wait_all(&c, 1, p_members, &one, 3000) && c->room.host_user == c->user_id);
    cl_close(c, false);                                                                         /* last member gone: room disappears */
    CHECK(wait_all(&w, 1, p_nrooms, &(int){ 0 }, 3000));
    cfree(a); cfree(b); cfree(c); cfree(w);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* ======================= TEAMS, READY ======================= */
static void test_teams_limits_and_ready(void) {
    Srv s = srv_start("");
    enum { N = 5 };
    Client *cs[N];
    char n[16];
    for (int i = 0; i < N; i++) { snprintf(n, sizeof(n), "team%02d", i); cs[i] = login_as(&s, n); }
    call(cs[0], cl_create_room(cs[0], "Teams"));
    for (int i = 1; i < N; i++) call(cs[i], cl_join_room(cs[i], cs[0]->room.id));
    CHECK(err_is(cs[0], call(cs[0], cl_join_team(cs[0], 0)), CQ_E_INVALID_TEAM));
    CHECK(err_is(cs[0], call(cs[0], cl_join_team(cs[0], LB_TEAMS + 1)), CQ_E_INVALID_TEAM));
    CHECK(err_is(cs[0], call(cs[0], cl_ready(cs[0], true)), CQ_E_NEED_TEAM));                   /* Ready requires a team */
    uint32_t r[N];
    for (int i = 0; i < 4; i++) r[i] = cl_join_team(cs[i], 1);                                  /* four players race for Team Red */
    int ok = 0, full = 0;
    for (int i = 0; i < 4; i++) { int t = cl_wait_reply(cs[i], r[i], 4000); if (t == CQ_ROOM_STATE) ok++; else if (err_is(cs[i], t, CQ_E_TEAM_FULL)) full++; }
    CHECK(ok == LB_TEAM_SIZE && full == 1);                                                    /* never above 3 */
    pump(cs, N, 200);
    int in_team = 0;
    for (int i = 0; i < cs[4]->room.n; i++) if (cs[4]->room.m[i].team == 1) in_team++;
    CHECK(in_team == LB_TEAM_SIZE);
    int loser = -1;
    for (int i = 0; i < 4; i++) { int t = 0; for (int k = 0; k < cs[i]->room.n; k++) if (cs[i]->room.m[k].user_id == cs[i]->user_id) t = cs[i]->room.m[k].team; if (t == 0) loser = i; }
    CHECK(loser >= 0);
    int winner = (loser + 1) % 4;
    CHECK(call(cs[winner], cl_ready(cs[winner], true)) == CQ_ROOM_STATE);
    CHECK(call(cs[winner], cl_join_team(cs[winner], 2)) == CQ_ROOM_STATE);                      /* changing team... */
    bool still_ready = false;
    for (int k = 0; k < cs[winner]->room.n; k++) if (cs[winner]->room.m[k].user_id == cs[winner]->user_id) still_ready = cs[winner]->room.m[k].ready;
    CHECK(!still_ready);                                                                        /* ...resets Ready */
    CHECK(call(cs[loser], cl_join_team(cs[loser], 1)) == CQ_ROOM_STATE);                        /* the slot was freed at once */
    CHECK(err_is(cs[4], call(cs[4], cl_join_team(cs[4], 1)), CQ_E_TEAM_FULL));
    CHECK(call(cs[loser], cl_leave_team(cs[loser])) == CQ_ROOM_STATE);
    CHECK(call(cs[4], cl_join_team(cs[4], 1)) == CQ_ROOM_STATE);
    /* every client converges on the same picture of the room */
    pump(cs, N, 300);
    bool same = true;
    for (int i = 1; i < N; i++) {
        if (cs[i]->room.n != cs[0]->room.n) same = false;
        for (int k = 0; same && k < cs[0]->room.n; k++) if (cs[i]->room.m[k].user_id != cs[0]->room.m[k].user_id || cs[i]->room.m[k].team != cs[0]->room.m[k].team || cs[i]->room.m[k].ready != cs[0]->room.m[k].ready) same = false;
    }
    CHECK(same);
    for (int i = 0; i < N; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_start_requires_host_and_conditions(void) {
    Srv s = srv_start("");
    Client *h = login_as(&s, "hosty"), *p = login_as(&s, "playr"), *q = login_as(&s, "third");
    call(h, cl_create_room(h, "Rules"));
    call(p, cl_join_room(p, h->room.id));
    call(q, cl_join_room(q, h->room.id));
    CHECK(err_is(p, call(p, cl_start_match(p)), CQ_E_NOT_HOST));
    CHECK(err_is(h, call(h, cl_start_match(h)), CQ_E_START_CONDITION) && strstr(h->error_text, "team"));   /* nobody picked a team */
    call(h, cl_join_team(h, 1)); call(p, cl_join_team(p, 1));
    CHECK(err_is(h, call(h, cl_start_match(h)), CQ_E_START_CONDITION));                          /* q still has no team */
    call(q, cl_join_team(q, 1));
    CHECK(err_is(h, call(h, cl_start_match(h)), CQ_E_START_CONDITION) && strstr(h->error_text, "two teams"));
    call(q, cl_join_team(q, 2));
    CHECK(err_is(h, call(h, cl_start_match(h)), CQ_E_START_CONDITION) && strstr(h->error_text, "Ready"));
    call(p, cl_ready(p, true)); call(q, cl_ready(q, true));
    CHECK(err_is(h, call(h, cl_start_match(h)), CQ_E_START_CONDITION));                          /* the host must be Ready too */
    call(h, cl_ready(h, true));
    call(p, cl_ready(p, false));
    CHECK(err_is(h, call(h, cl_start_match(h)), CQ_E_START_CONDITION));                          /* Not Ready blocks the start */
    call(p, cl_ready(p, true));
    call(q, cl_join_team(q, 3));                                                                /* changing team resets q's Ready */
    CHECK(err_is(h, call(h, cl_start_match(h)), CQ_E_START_CONDITION));
    cfree(h); cfree(p); cfree(q);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* ======================= MATCH HAND-OFF ======================= */
static int team_of(const Client *c) { for (int k = 0; k < c->room.n; k++) if (c->room.m[k].user_id == c->user_id) return c->room.m[k].team; return -1; }

static void test_start_match_hands_room_to_one_worker(void) {
    Srv s = srv_start("");
    Client *cs[3];
    const int teams[3] = { 1, 1, 2 };
    make_room(&s, cs, 3, "pl", "Battle", teams, true);
    int expect_team[3] = { team_of(cs[0]), team_of(cs[1]), team_of(cs[2]) };
    uint32_t room_id = cs[0]->room.id;
    CHECK(call(cs[0], cl_start_match(cs[0])) == CQ_OK);
    CHECK(wait_all(cs, 3, p_match, NULL, 8000));
    uint32_t match = cs[0]->match.match_id, wpid = cs[0]->match.worker_pid;
    for (int i = 0; i < 3; i++) {
        CHECK(cs[i]->match.match_id == match && cs[i]->match.worker_pid == wpid && cs[i]->match.room_id == room_id);   /* same worker for everyone */
        CHECK(cs[i]->match.user_id == cs[i]->user_id && cs[i]->match.team == expect_team[i] && !strcmp(cs[i]->match.username, cs[i]->username));
        CHECK(cs[i]->boot.match_id == match && cs[i]->boot.n == 3);
        CHECK(cs[i]->boot.p[i].user_id == cs[i]->user_id && cs[i]->boot.p[i].team == expect_team[i] && !strcmp(cs[i]->boot.p[i].name, cs[i]->username));
    }
    CHECK(match > 0 && wpid != (uint32_t)s.pid && wpid != (uint32_t)lobby_pid(&s));              /* a worker of its own */
    pid_t kids[8];
    int nk = children_of(s.pid, kids, 8, NULL), found = 0;
    for (int i = 0; i < nk; i++) if ((uint32_t)kids[i] == wpid) found = 1;
    CHECK(found && nk == 2);                                                                    /* lobby + one match worker */
    CHECK(err_is(cs[0], call(cs[0], cl_start_match(cs[0])), CQ_E_BAD_STATE));                   /* lobby commands do not exist in a match */
    unsigned pongs = cs[1]->pong_n + 1;
    uint8_t tok[8] = { 0, 0, 0, 0, 0, 0, 0, 42 };
    nc_send(&cs[1]->nc, CQ_PING, tok, 8);
    CHECK(wait_all(&cs[1], 1, p_pongs, &pongs, 3000) && cs[1]->pong_log[cs[1]->pong_n - 1] == 42);   /* the worker answers */
    /* the room is listed as IN_GAME and cannot be joined */
    Client *d = login_as(&s, "late01");
    int tries = 0;
    do { call(d, cl_list_rooms(d)); if (d->nrooms == 1 && d->rooms[0].state == LB_ROOM_IN_GAME) break; usleep(50000); } while (++tries < 40);
    CHECK(d->nrooms == 1 && d->rooms[0].state == LB_ROOM_IN_GAME && d->rooms[0].players == 3);
    CHECK(err_is(d, call(d, cl_join_room(d, room_id)), CQ_E_ROOM_IN_GAME));
    /* everybody leaves: the match worker exits, the room and the sessions go away */
    for (int i = 0; i < 3; i++) cl_close(cs[i], true);
    int zero = 0, ok = 0;
    for (int i = 0; i < 60 && !ok; i++) { call(d, cl_list_rooms(d)); ok = d->nrooms == 0; if (!ok) usleep(50000); }
    CHECK(ok); (void)zero;
    Client *again = cnew(&s);
    CHECK(call(again, cl_join_guest(again, "pl0")) == CQ_GUEST_JOINED);                      /* accounts were released */
    for (int tries2 = 0; tries2 < 40; tries2++) { int z; pid_t k2[8]; z = 0; int n2 = children_of(s.pid, k2, 8, &z); if (n2 == 1 && z == 0) break; usleep(50000); }
    int zombies = -1;
    CHECK(children_of(s.pid, kids, 8, &zombies) == 1 && zombies == 0);                           /* only the lobby is left, nothing zombified */
    for (int i = 0; i < 3; i++) cfree(cs[i]);
    cfree(d); cfree(again);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_two_matches_are_independent(void) {
    Srv s = srv_start("");
    Client *a[2], *b[2];
    const int teams[2] = { 1, 2 };
    char pre[8];
    snprintf(pre, sizeof(pre), "aa"); make_room(&s, a, 2, pre, "Match A", teams, true);
    snprintf(pre, sizeof(pre), "bb"); make_room(&s, b, 2, pre, "Match B", teams, true);
    CHECK(call(a[0], cl_start_match(a[0])) == CQ_OK && call(b[0], cl_start_match(b[0])) == CQ_OK);
    Client *all[4] = { a[0], a[1], b[0], b[1] };
    CHECK(wait_all(all, 4, p_match, NULL, 8000));
    CHECK(a[0]->match.match_id == a[1]->match.match_id && b[0]->match.match_id == b[1]->match.match_id);
    CHECK(a[0]->match.match_id != b[0]->match.match_id && a[0]->match.worker_pid != b[0]->match.worker_pid);
    CHECK(a[0]->boot.n == 2 && b[0]->boot.n == 2 && strcmp(a[0]->boot.p[0].name, b[0]->boot.p[0].name) != 0);
    pid_t kids[8]; int z;
    CHECK(children_of(s.pid, kids, 8, &z) == 3);                                                 /* lobby + two matches */
    pid_t lobby = lobby_pid(&s);
    kill((pid_t)a[0]->match.worker_pid, SIGKILL);                                                /* match A crashes */
    Client *dead[2] = { a[0], a[1] };
    CHECK(wait_all(dead, 2, p_closed, NULL, 4000));
    uint8_t tok[8] = { 0, 0, 0, 0, 0, 0, 0, 7 };
    unsigned n0 = b[0]->pong_n + 1;
    nc_send(&b[0]->nc, CQ_PING, tok, 8);
    CHECK(wait_all(&b[0], 1, p_pongs, &n0, 3000));                                               /* match B does not notice */
    CHECK(!b[0]->closed && !b[1]->closed);
    Client *c = login_as(&s, "newbie");
    CHECK(call(c, cl_list_rooms(c)) == CQ_ROOM_LIST);                                            /* the lobby is unharmed */
    int ok = 0;
    for (int i = 0; i < 60 && !ok; i++) { call(c, cl_list_rooms(c)); ok = c->nrooms == 1; if (!ok) usleep(50000); }
    CHECK(ok && c->rooms[0].state == LB_ROOM_IN_GAME);                                           /* A's room was cleaned up, B's remains */
    CHECK(lobby_pid(&s) == lobby);
    int tries = 0, zz = 0;
    do { usleep(50000); children_of(s.pid, kids, 8, &zz); } while (zz && ++tries < 40);
    CHECK(zz == 0);
    Client *x = login_as(&s, "ccc0"), *y = login_as(&s, "ccc1");
    Client *pair[2] = { x, y };
    call(x, cl_create_room(x, "Match C")); call(y, cl_join_room(y, x->room.id));
    call(x, cl_join_team(x, 1)); call(y, cl_join_team(y, 2)); call(x, cl_ready(x, true)); call(y, cl_ready(y, true));
    CHECK(call(x, cl_start_match(x)) == CQ_OK && wait_all(pair, 2, p_match, NULL, 8000));        /* a third match starts fine */
    CHECK(x->match.match_id > b[0]->match.match_id);
    for (int i = 0; i < 2; i++) { cfree(a[i]); cfree(b[i]); }
    cfree(c); cfree(x); cfree(y);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* Requests that are in flight while the sockets move between processes must neither vanish nor repeat. */
static void test_handoff_loses_and_duplicates_nothing(void) {
    Srv s = srv_start("");
    Client *cs[3];
    const int teams[3] = { 1, 2, 2 };
    make_room(&s, cs, 3, "hf", "Stream", teams, true);
    enum { N = 400 };
    uint32_t start_req = 0;
    for (int i = 1; i <= N; i++) {
        if (i == N / 4) start_req = cl_start_match(cs[0]);                                         /* START in the middle of the stream */
        uint8_t tok[8] = { 0, 0, 0, 0, 0, 0, (uint8_t)(i >> 8), (uint8_t)i };
        nc_send(&cs[1]->nc, CQ_PING, tok, 8);
        nc_send(&cs[2]->nc, CQ_PING, tok, 8);
        pump(cs, 3, 1);
    }
    (void)start_req;
    unsigned want = N;
    CHECK(wait_all(&cs[1], 2, p_pongs, &want, 8000));
    CHECK(wait_all(cs, 3, p_match, NULL, 8000));
    pump(cs, 3, 300);
    for (int w = 1; w <= 2; w++) {
        CHECK(cs[w]->pong_n == N);                                                                 /* exactly one PONG per PING */
        bool in_order = cs[w]->pong_n == N;
        for (unsigned i = 0; in_order && i < N; i++) if (cs[w]->pong_log[i] != i + 1) in_order = false;
        CHECK(in_order);                                                                           /* none lost, none repeated, same order */
    }
    /* a frame cut in half by the move: its first bytes sit in the lobby's receive buffer and travel with the socket */
    Srv s2 = srv_start("");
    Client *ds[2];
    const int t2[2] = { 1, 2 };
    make_room(&s2, ds, 2, "sp", "Split", t2, true);
    uint8_t frame[CQ_HDR_LEN + 8];
    uint8_t tok[8] = { 0xde, 0xad, 0xbe, 0xef, 0, 0, 0, 77 };
    size_t fl = cq_encode_frame(frame, sizeof(frame), CQ_PING, 77, tok, 8);
    CHECK(send(cl_fd(ds[1]), frame, 5, MSG_NOSIGNAL) == 5);                                       /* 5 bytes of a 20 byte frame */
    pump(ds, 2, 150);                                                                              /* ...which the lobby has now read */
    CHECK(call(ds[0], cl_start_match(ds[0])) == CQ_OK && wait_all(ds, 2, p_match, NULL, 8000));
    CHECK(send(cl_fd(ds[1]), frame + 5, fl - 5, MSG_NOSIGNAL) == (ssize_t)(fl - 5));              /* the rest reaches the match worker */
    unsigned one = 1;
    CHECK(wait_all(&ds[1], 1, p_pongs, &one, 3000) && ds[1]->pong_log[0] == 0xdeadbeef0000004dULL && ds[1]->pong_req_last == 77);
    for (int i = 0; i < 3; i++) cfree(cs[i]);
    for (int i = 0; i < 2; i++) cfree(ds[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
    CHECK(srv_stop(&s2, SIGTERM, 5000) == 0);
}

static void test_start_failure_rolls_the_room_back(void) {
    Srv s = srv_start("--max-workers 1");                                                         /* the lobby uses the only slot */
    Client *cs[2];
    const int teams[2] = { 1, 2 };
    make_room(&s, cs, 2, "rb", "Doomed", teams, true);
    CHECK(call(cs[0], cl_start_match(cs[0])) == CQ_OK);
    int ev = LB_EVT_START_FAILED;
    CHECK(wait_all(cs, 2, p_event, &ev, 5000));
    CHECK(strstr(cs[1]->event_text, "busy") != NULL);
    CHECK(wait_all(cs, 2, p_waiting_unready, NULL, 3000));                                        /* back to WAITING, everybody Not Ready */
    CHECK(!cs[0]->match_started && !cs[1]->match_started && !cs[0]->closed && !cs[1]->closed);
    CHECK(call(cs[1], cl_join_team(cs[1], 3)) == CQ_ROOM_STATE);                                  /* the room is fully usable again */
    CHECK(call(cs[1], cl_leave_room(cs[1])) == CQ_OK);
    CHECK(call(cs[0], cl_list_rooms(cs[0])) == CQ_ROOM_LIST && cs[0]->nrooms == 1 && cs[0]->rooms[0].state == LB_ROOM_WAITING);
    pid_t kids[8]; int z;
    CHECK(children_of(s.pid, kids, 8, &z) == 1 && z == 0);
    for (int i = 0; i < 2; i++) cfree(cs[i]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_member_disconnects_during_start(void) {
    Srv s = srv_start("");
    { Client *warm = login_as(&s, "warmup"); cfree(warm); usleep(300000); }                         /* one-time lazy opens (db, RNG) happen here */
    pid_t base_lobby_fds_pid = lobby_pid(&s);
    int fds_before = fd_count(base_lobby_fds_pid), sup_before = fd_count(s.pid);
    Client *cs[3];
    const int teams[3] = { 1, 2, 2 };
    make_room(&s, cs, 3, "dc", "Flaky", teams, true);
    cl_start_match(cs[0]);
    cl_close(cs[2], false);                                                                        /* leaves right as the match starts */
    Client *two[2] = { cs[0], cs[1] };
    CHECK(wait_all(two, 2, p_match, NULL, 8000));
    CHECK(cs[0]->match.match_id == cs[1]->match.match_id);
    CHECK(cs[0]->boot.n == 2 || cs[0]->boot.n == 3);                                               /* he was either already gone or still handed over */
    Client *again = NULL;
    int ok = 0;
    for (int i = 0; i < 60 && !ok; i++) { cfree(again); again = cnew(&s); ok = call(again, cl_join_guest(again, "dc2")) == CQ_GUEST_JOINED; if (!ok) usleep(50000); }
    CHECK(ok);                                                                                      /* the dropped player's account is free (no ghost) */
    cl_close(cs[0], true); cl_close(cs[1], true);
    for (int i = 0; i < 80; i++) { pid_t k[8]; int z; if (children_of(s.pid, k, 8, &z) == 1) break; usleep(50000); }
    cl_close(again, true);
    usleep(300000);
    printf("    fds lobby %d->%d supervisor %d->%d\n", fds_before, fd_count(base_lobby_fds_pid), sup_before, fd_count(s.pid));
    CHECK(fd_count(base_lobby_fds_pid) == fds_before && fd_count(s.pid) == sup_before);            /* no descriptor leaked on any path */
    for (int i = 0; i < 3; i++) cfree(cs[i]);
    cfree(again);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_many_matches_do_not_leak_descriptors(void) {
    Srv s = srv_start("");
    pid_t lob = lobby_pid(&s);
    int lob0 = -1, sup0 = -1;
    for (int round = 0; round < 6; round++) {
        Client *cs[2];
        const int teams[2] = { 1, 2 };
        char pre[8];
        snprintf(pre, sizeof(pre), "r%d", round);
        make_room(&s, cs, 2, pre, "Loop", teams, true);
        CHECK(call(cs[0], cl_start_match(cs[0])) == CQ_OK && wait_all(cs, 2, p_match, NULL, 8000));
        cl_close(cs[0], true); cl_close(cs[1], true);
        for (int i = 0; i < 80; i++) { pid_t k[8]; int z; if (children_of(s.pid, k, 8, &z) == 1) break; usleep(50000); }
        cfree(cs[0]); cfree(cs[1]);
        usleep(100000);
        if (round == 0) { lob0 = fd_count(lob); sup0 = fd_count(s.pid); }
    }
    CHECK(lob0 > 0 && fd_count(lob) == lob0 && fd_count(s.pid) == sup0);                           /* constant after the first round */
    pid_t kids[8]; int z;
    CHECK(children_of(s.pid, kids, 8, &z) == 1 && z == 0);
    printf("    (fds after round 1 / after round 6: lobby %d/%d, supervisor %d/%d)\n", lob0, fd_count(lob), sup0, fd_count(s.pid));
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

/* ======================= NICKNAME ACROSS PROCESSES ======================= */
static pid_t match_worker_pid(Srv *s) {
    pid_t kids[16], lob = lobby_pid(s);
    int n = children_of(s->pid, kids, 16, NULL);
    for (int i = 0; i < n && i < 16; i++) if (kids[i] != lob) return kids[i];
    return 0;
}
/* A fresh connection tries `name` until the result is decisive (the lobby may still be restarting). */
static int try_name(Srv *s, const char *name, int tries) {
    int res = 0;
    for (int i = 0; i < tries; i++) {
        Client *c = cnew(s);
        if (c->connected) {
            int r = call(c, cl_join_guest(c, name));
            if (r == CQ_GUEST_JOINED) res = 1;
            else if (r == CQ_ERROR && c->error_code == CQ_E_NAME_ALREADY_IN_USE) res = -1;
        }
        cfree(c);
        if (res) return res;
        usleep(50000);
    }
    return 0;
}

/* Waits until `name` can be taken (released by disconnect / match end): 1 = joined, 0 = still unavailable. */
static int wait_name_free(Srv *s, const char *name, int tries) {
    for (int i = 0; i < tries; i++) {
        if (try_name(s, name, 1) == 1) return 1;
        usleep(50000);
    }
    return 0;
}

static void test_name_reserved_during_match(void) {
    Srv s = srv_start("--join-limit 100000");
    Client *cs[2];
    const int teams[2] = { 1, 2 };
    make_room(&s, cs, 2, "mn", "Held", teams, true);
    CHECK(call(cs[0], cl_start_match(cs[0])) == CQ_OK && wait_all(cs, 2, p_match, NULL, 8000));
    CHECK(try_name(&s, "mn0", 3) == -1);                                                           /* still reserved inside the match worker */
    CHECK(try_name(&s, "MN1", 3) == -1);
    cl_close(cs[0], true); cl_close(cs[1], true);
    CHECK(wait_name_free(&s, "mn0", 80) == 1);                                                           /* released after the match emptied */
    CHECK(wait_name_free(&s, "mn1", 20) == 1);
    cfree(cs[0]); cfree(cs[1]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_name_survives_lobby_restart(void) {
    Srv s = srv_start("--join-limit 100000");
    Client *cs[2];
    const int teams[2] = { 1, 2 };
    make_room(&s, cs, 2, "lr", "Kept", teams, true);
    CHECK(call(cs[0], cl_start_match(cs[0])) == CQ_OK && wait_all(cs, 2, p_match, NULL, 8000));
    pid_t lob = lobby_pid(&s);
    CHECK(lob > 0);
    kill(lob, SIGKILL);
    int64_t end = cq_now_ms() + 4000;
    while (cq_now_ms() < end && lobby_pid(&s) == lob) usleep(20000);
    CHECK(try_name(&s, "lr0", 80) == -1);                                                          /* new lobby learned of the running match */
    CHECK(try_name(&s, "LR1", 5) == -1);
    CHECK(try_name(&s, "free-name", 20) == 1);                                                     /* unrelated names are unaffected */
    CHECK(!cs[0]->closed && !cs[1]->closed);                                                       /* the match itself kept running */
    cl_close(cs[0], true); cl_close(cs[1], true);
    CHECK(wait_name_free(&s, "lr0", 80) == 1);                                                           /* ghost entries cleared at match end */
    cfree(cs[0]); cfree(cs[1]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_name_released_on_match_worker_crash(void) {
    Srv s = srv_start("--join-limit 100000");
    Client *cs[2];
    const int teams[2] = { 1, 2 };
    make_room(&s, cs, 2, "mc", "Crash", teams, true);
    CHECK(call(cs[0], cl_start_match(cs[0])) == CQ_OK && wait_all(cs, 2, p_match, NULL, 8000));
    pid_t mw = match_worker_pid(&s);
    CHECK(mw > 0);
    CHECK(try_name(&s, "mc0", 3) == -1);
    kill(mw, SIGKILL);
    CHECK(wait_all(cs, 2, p_closed, NULL, 4000));                                                  /* players are cut off with the worker */
    CHECK(wait_name_free(&s, "mc0", 80) == 1);                                                           /* registry entries released, no leak */
    CHECK(wait_name_free(&s, "mc1", 20) == 1);
    int z = 0, n = 0;
    for (int i = 0; i < 40; i++) { pid_t k[16]; n = children_of(s.pid, k, 16, &z); if (z == 0) break; usleep(50000); }
    CHECK(z == 0 && n >= 1);                                                                       /* crashed worker reaped */
    cfree(cs[0]); cfree(cs[1]);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_lobby_crash_is_recoverable(void) {
    Srv s = srv_start("");
    Client *a = login_as(&s, "alice"), *b = login_as(&s, "bobby");
    call(a, cl_create_room(a, "Doomed Hall"));
    pid_t lob = lobby_pid(&s);
    CHECK(lob > 0);
    kill(lob, SIGKILL);
    Client *both[2] = { a, b };
    CHECK(wait_all(both, 2, p_closed, NULL, 4000));                                                 /* every lobby client is cut off */
    int ok = 0;
    Client *c = NULL;
    for (int i = 0; i < 60 && !ok; i++) {
        cfree(c);
        c = cnew(&s);
        ok = c->connected && call(c, cl_join_guest(c, "alice")) == CQ_GUEST_JOINED;               /* accounts live in the database */
        if (!ok) usleep(50000);
    }
    CHECK(ok);
    CHECK(call(c, cl_list_rooms(c)) == CQ_ROOM_LIST && c->nrooms == 0);                             /* rooms were memory only: gone, consistently */
    CHECK(lobby_pid(&s) != lob && waitpid(-1, NULL, WNOHANG) <= 0);
    cfree(a); cfree(b); cfree(c);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_shutdown_with_running_match(void) {
    Srv s = srv_start("");
    Client *cs[2];
    const int teams[2] = { 1, 2 };
    make_room(&s, cs, 2, "sd", "Last Stand", teams, true);
    CHECK(call(cs[0], cl_start_match(cs[0])) == CQ_OK && wait_all(cs, 2, p_match, NULL, 8000));
    CHECK(srv_stop(&s, SIGTERM, 6000) == 0);                                                        /* clean exit code */
    CHECK(wait_all(cs, 2, p_closed, NULL, 3000));
    CHECK(strstr(cs[0]->event_text, "shutdown") != NULL);                                           /* the worker said goodbye */
    for (int i = 0; i < 2; i++) cfree(cs[i]);
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    signal(SIGPIPE, SIG_IGN);
    RUN(test_guest_join_leave);
    RUN(test_guest_invalid_names);
    RUN(test_lobby_requires_session);
    RUN(test_concurrent_same_name);
    RUN(test_join_rate_limit);
    RUN(test_malformed_requests);
    RUN(test_rooms_create_join_leave);
    RUN(test_room_full_and_empty_room_removed);
    RUN(test_concurrent_join_never_exceeds_capacity);
    RUN(test_host_leaves_and_disconnects);
    RUN(test_teams_limits_and_ready);
    RUN(test_start_requires_host_and_conditions);
    RUN(test_start_match_hands_room_to_one_worker);
    RUN(test_two_matches_are_independent);
    RUN(test_handoff_loses_and_duplicates_nothing);
    RUN(test_start_failure_rolls_the_room_back);
    RUN(test_member_disconnects_during_start);
    RUN(test_many_matches_do_not_leak_descriptors);
    RUN(test_lobby_crash_is_recoverable);
    RUN(test_name_reserved_during_match);
    RUN(test_name_survives_lobby_restart);
    RUN(test_name_released_on_match_worker_crash);
    RUN(test_shutdown_with_running_match);
    TEST_END();
}
