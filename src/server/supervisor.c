/* Main server: accepts TCP connections, forks workers and hands each client socket to a worker over a
 * Unix-domain socket (SCM_RIGHTS). It never reads from a client socket, so parent and child can never both
 * read one. The supervisor is single-threaded; that is what makes fork() safe here.
 *
 * MODE_ECHO  (Phase 2): mock match workers are forked on demand and filled first-fit.
 * MODE_LOBBY (Phase 3): one Lobby Worker gets every new client; when a lobby room starts a match the supervisor
 *            forks a Match Worker for it and relays the hand-off messages (descriptors included) from the lobby
 *            to that worker, then reports the outcome back to the lobby. */
#include "conquest/server.h"
#include "conquest/game_config.h"
#include "conquest/ipc.h"
#include "conquest/netutil.h"
#include "conquest/protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef enum { W_FREE = 0, W_RUNNING, W_STOPPING } WState;
typedef struct {
    pid_t pid; int ctl; uint32_t match_id; int clients; WState state; int64_t empty_since;
    WorkerRole role;
    uint32_t room_id;            /* WR_MATCH: lobby room this match belongs to */
    bool ready, acked, killed;   /* WR_MATCH: reported READY / adopted its players / killed for not starting in time */
    int64_t spawn_ms;
} WorkerSlot;

/* Players that were handed to a match worker. The lobby forgets nothing it needs while it lives (its sessions stay "in match"),
 * but if the lobby is restarted the supervisor re-announces these (IPC_MEMBER_SYNC) so nicknames/ids stay reserved. */
typedef struct { bool used; uint32_t session, user_id, match_id; char name[LB_USER_MAX + 1]; } MemberRec;

typedef struct {
    const ServerConfig *cfg;
    MemberRec *members;                  /* cfg->max_clients entries */
    uint32_t lobby_gen;                  /* number of lobby workers started so far */
    WorkerSlot *slots;
    int listen_fd, spare_fd, sp[2];
    int total_clients;
    uint32_t next_session, next_match;
    bool shutting;
    int64_t kill_deadline;
    struct pollfd *pfds;                 /* poll set, owned by the supervisor; kept here so a forked child can free its copy */
    WorkerSlot **who;
} Sup;

static int g_sig_wr = -1;
static void on_signal(int sig) {
    int saved = errno;
    uint8_t b = (uint8_t)sig;
    if (g_sig_wr >= 0) { ssize_t r = write(g_sig_wr, &b, 1); (void)r; }
    errno = saved;
}

static void slog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void slog(const char *fmt, ...) {
    char ts[16];
    time_t t = time(NULL);
    struct tm tmv;
    localtime_r(&t, &tmv);
    strftime(ts, sizeof(ts), "%H:%M:%S", &tmv);
    fprintf(stderr, "%s [main %d] ", ts, (int)getpid());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

void server_config_defaults(ServerConfig *c) {
    memset(c, 0, sizeof(*c));
    snprintf(c->bind_ip, sizeof(c->bind_ip), "%s", CQ_DEFAULT_BIND);
    c->port = CQ_DEFAULT_PORT;
    c->backlog = CQ_LISTEN_BACKLOG;
    c->max_clients = CQ_DEFAULT_MAX_CLIENTS;
    c->max_workers = CQ_DEFAULT_MAX_WORKERS;
    c->per_worker = CQ_DEFAULT_PER_WORKER;
    c->handshake_ms = CQ_HANDSHAKE_TIMEOUT_MS;
    c->idle_ms = CQ_IDLE_TIMEOUT_MS;
    c->stall_ms = CQ_STALL_TIMEOUT_MS;
    c->worker_idle_ms = CQ_WORKER_IDLE_MS;
    c->shutdown_ms = CQ_SHUTDOWN_GRACE_MS;
    c->mode = MODE_LOBBY;
    c->join_limit = LB_JOIN_LIMIT;
    c->join_window_ms = LB_JOIN_WINDOW_MS;
    c->match_init_ms = LB_MATCH_INIT_MS;
    snprintf(c->qbank_path, sizeof(c->qbank_path), "%s", GE_QBANK_PATH);
    c->tick_ms = c->match_ms = c->move_cooldown_ms = -1;      /* -1 = dùng mặc định trong game_config.h (0 là giá trị hợp lệ cho cooldown) */
}

/* ---------- workers ---------- */
static WorkerSlot *free_slot(Sup *s) {
    for (int i = 0; i < s->cfg->max_workers; i++) if (s->slots[i].state == W_FREE) return &s->slots[i];
    return NULL;
}

static WorkerSlot *find_role(Sup *s, WorkerRole role) {
    for (int i = 0; i < s->cfg->max_workers; i++) if (s->slots[i].state == W_RUNNING && s->slots[i].role == role) return &s->slots[i];
    return NULL;
}

static WorkerSlot *find_match(Sup *s, uint32_t match_id) {
    for (int i = 0; i < s->cfg->max_workers; i++)
        if (s->slots[i].state == W_RUNNING && s->slots[i].role == WR_MATCH && s->slots[i].match_id == match_id) return &s->slots[i];
    return NULL;
}

static WorkerSlot *spawn_worker(Sup *s, WorkerRole role, uint32_t room_id, int pending_client_fd) {
    WorkerSlot *slot = free_slot(s);
    if (!slot) return NULL;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) < 0) { slog("socketpair: %s", strerror(errno)); return NULL; }
    uint32_t match_id = role == WR_LOBBY ? 0 : s->next_match++;
    WorkerSpec spec = { role, role == WR_LOBBY ? s->lobby_gen + 1 : match_id, room_id, role == WR_LOBBY ? s->cfg->max_clients : role == WR_MATCH ? LB_ROOM_CAP : s->cfg->per_worker };
    fflush(NULL);                                            /* no duplicated stdio buffers in the child */
    pid_t pid = fork();
    if (pid < 0) { slog("fork: %s", strerror(errno)); close(sv[0]); close(sv[1]); return NULL; }
    if (pid == 0) {
        /* Child: keep only its own control socket. Listener, self-pipe and other workers' sockets are closed
         * so a client or the listener can only ever be read by exactly one process. */
        g_sig_wr = -1;                                          /* the inherited handler must not write to an fd number the child is about to close/reuse */
        close(s->listen_fd); close(s->spare_fd); close(s->sp[0]); close(s->sp[1]); close(sv[0]);
        if (pending_client_fd >= 0) close(pending_client_fd);   /* the client being handed over was accepted before fork(): the child inherited it */
        for (int i = 0; i < s->cfg->max_workers; i++) if (s->slots[i].ctl >= 0) close(s->slots[i].ctl);
        free(s->pfds); free(s->who); free(s->slots); free(s->members);   /* the child's copies of the supervisor's heap: it never returns there */
#ifdef __SANITIZE_ADDRESS__
        exit(worker_run(s->cfg, &spec, sv[1]));              /* sanitizer builds: run atexit so LeakSanitizer also checks the worker */
#else
        _exit(worker_run(s->cfg, &spec, sv[1]));
#endif
    }
    close(sv[1]);
    cq_set_nonblock(sv[0]);
    slot->pid = pid; slot->ctl = sv[0]; slot->match_id = match_id; slot->clients = 0;
    slot->state = W_RUNNING; slot->empty_since = slot->spawn_ms = cq_now_ms();
    slot->role = role; slot->room_id = room_id; slot->ready = slot->acked = slot->killed = false;
    static const char *const rn[] = { "match worker", "lobby worker", "match worker" };
    slog("forked %s %u (pid %d)%s", rn[role], match_id, (int)pid, role == WR_MATCH ? " for a lobby room" : "");
    if (role == WR_LOBBY) {
        s->lobby_gen++;
        int restored = 0;                                        /* re-announce the players of running matches to the new lobby */
        for (int i = 0; i < s->cfg->max_clients; i++) {
            const MemberRec *r = &s->members[i];
            if (!r->used) continue;
            IpcMember im = { r->user_id, r->match_id, "" };
            snprintf(im.name, sizeof(im.name), "%s", r->name);
            if (ipc_send_data(slot->ctl, IPC_MEMBER_SYNC, r->session, -1, &im, sizeof(im)) == 0) restored++;
        }
        if (restored) slog("lobby restarted: %d player(s) of running matches restored", restored);
    }
    return slot;
}

/* A match worker is gone: drop its players. If it had adopted them, the lobby must release their nicknames (MEMBER_LEFT). */
static void notify_lobby(Sup *s, IpcType type, uint32_t session, const void *data, size_t len);
static void members_sweep(Sup *s, const WorkerSlot *w) {
    for (int i = 0; i < s->cfg->max_clients; i++) {
        MemberRec *r = &s->members[i];
        if (!r->used || r->match_id != w->match_id) continue;
        if (w->acked && !s->shutting) notify_lobby(s, IPC_MEMBER_LEFT, r->session, NULL, 0);
        r->used = false;
    }
}

static void slot_release(Sup *s, WorkerSlot *w) {
    s->total_clients -= w->clients;
    if (w->ctl >= 0) close(w->ctl);
    memset(w, 0, sizeof(*w));
    w->ctl = -1;
}

/* SIGCHLD arrives through the self-pipe; waitpid(WNOHANG) in a loop reaps every exited child (no zombies). */
static void notify_lobby(Sup *s, IpcType type, uint32_t session, const void *data, size_t len) {
    WorkerSlot *l = find_role(s, WR_LOBBY);
    if (l && l->ctl >= 0 && ipc_send_data(l->ctl, type, session, -1, data, len) != 0) slog("could not notify the lobby (%s)", strerror(errno));
}

static void reap_children(Sup *s) {
    int st;
    pid_t pid;
    while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
        for (int i = 0; i < s->cfg->max_workers; i++) {
            WorkerSlot *w = &s->slots[i];
            if (w->state != W_FREE && w->pid == pid) {
                if (WIFEXITED(st)) slog("match worker %u (pid %d) exited with status %d, %d client(s) were attached", w->match_id, (int)pid, WEXITSTATUS(st), w->clients);
                else slog("match worker %u (pid %d) killed by signal %d, %d client(s) lost", w->match_id, (int)pid, WTERMSIG(st), w->clients);
                if (w->role == WR_MATCH && s->cfg->mode == MODE_LOBBY && !s->shutting) {
                    IpcMatchInfo mi = { w->room_id, w->match_id, (uint32_t)pid, w->acked ? 0u : (w->ready ? IPC_FAIL_DIED : IPC_FAIL_INIT) };
                    notify_lobby(s, w->acked ? IPC_MATCH_ENDED : IPC_MATCH_FAIL, 0, &mi, sizeof(mi));
                } else if (w->role == WR_LOBBY && !s->shutting) slog("the lobby worker is gone: it will be restarted for the next client (rooms and guest sessions of the lobby are lost; players inside matches are kept)");
                if (w->role == WR_MATCH) members_sweep(s, w);
                slot_release(s, w);
                break;
            }
        }
    }
}

static void send_error_and_close(int fd, CqErrorCode code, const char *text) {
    uint8_t p[2 + CQ_ERROR_TEXT_MAX], frame[CQ_HDR_LEN + sizeof(p)];
    size_t n = cq_error_pack(p, sizeof(p), (uint16_t)code, text);
    size_t f = cq_encode_frame(frame, sizeof(frame), CQ_ERROR, 0, p, n);
    ssize_t r = write(fd, frame, f);                          /* non-blocking, tiny: either fits the socket buffer or is dropped */
    (void)r;
    close(fd);
}

static int pick_and_send(Sup *s, int cfd, uint32_t session) {
    for (int attempt = 0; attempt < 2; attempt++) {
        WorkerSlot *w = NULL;
        if (s->cfg->mode == MODE_LOBBY) {
            w = find_role(s, WR_LOBBY);                       /* every client starts in the lobby */
            if (!w) w = spawn_worker(s, WR_LOBBY, 0, cfd);
        } else {
            for (int i = 0; i < s->cfg->max_workers; i++)     /* fill the first worker that has room */
                if (s->slots[i].state == W_RUNNING && s->slots[i].role == WR_ECHO && s->slots[i].clients < s->cfg->per_worker) { w = &s->slots[i]; break; }
            if (!w) w = spawn_worker(s, WR_ECHO, 0, cfd);
        }
        if (!w) return -1;
        if (ipc_send(w->ctl, IPC_ASSIGN, session, cfd) == 0) {
            w->clients++; s->total_clients++;
            return 0;                                         /* caller closes its copy of cfd */
        }
        slog("hand-off to worker %u failed: %s", w->match_id, strerror(errno));
        if (errno != EAGAIN) { close(w->ctl); w->ctl = -1; w->state = W_STOPPING; }   /* dead worker: SIGCHLD will release it */
        else return -1;
    }
    return -1;
}

static void accept_clients(Sup *s) {
    for (;;) {
        int cfd = accept4(s->listen_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) return;
            if (errno == EMFILE || errno == ENFILE) {         /* out of descriptors: free the spare one to drain the backlog */
                close(s->spare_fd);
                int bad = accept4(s->listen_fd, NULL, NULL, SOCK_CLOEXEC);
                if (bad >= 0) close(bad);
                s->spare_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
                slog("accept: out of file descriptors, connection dropped");
                return;
            }
            slog("accept: %s", strerror(errno));
            return;
        }
        if (s->total_clients >= s->cfg->max_clients) { send_error_and_close(cfd, CQ_E_SERVER_FULL, "server full"); continue; }
        uint32_t session = ++s->next_session;
        if (pick_and_send(s, cfd, session) == 0) close(cfd);
        else send_error_and_close(cfd, CQ_E_SERVER_FULL, "no match worker available");
    }
}

/* Lobby asked for a match: fork its worker (it reports READY itself). */
static void handle_match_req(Sup *s, const IpcMatchInfo *req) {
    WorkerSlot *m = NULL;
    uint32_t fail = 0;
    if (s->shutting) fail = IPC_FAIL_BUSY;
    else if (!free_slot(s)) fail = IPC_FAIL_BUSY;
    else if (!(m = spawn_worker(s, WR_MATCH, req->room_id, -1))) fail = IPC_FAIL_FORK;
    if (fail) {
        IpcMatchInfo mi = { req->room_id, 0, 0, fail };
        notify_lobby(s, IPC_MATCH_FAIL, 0, &mi, sizeof(mi));
    }
}

/* One control message from a worker. `fd` (if any) is owned here and must be closed or forwarded. */
static void sup_on_msg(Sup *s, WorkerSlot *w, IpcMsg *m, int fd) {
    IpcMatchInfo mi;
    bool has_mi = m->len >= sizeof(mi);
    if (has_mi) memcpy(&mi, m->data, sizeof(mi));
    switch (m->type) {
    case IPC_CLIENT_LEFT:
        if (w->clients > 0) {
            w->clients--; s->total_clients--;
            if (w->clients == 0) w->empty_since = cq_now_ms();
        }
        if (w->role == WR_MATCH) {
            for (int i = 0; i < s->cfg->max_clients; i++)
                if (s->members[i].used && s->members[i].session == m->session && s->members[i].match_id == w->match_id) s->members[i].used = false;
            notify_lobby(s, IPC_MEMBER_LEFT, m->session, NULL, 0);
        }
        break;
    case IPC_MATCH_REQ:
        if (w->role == WR_LOBBY && has_mi) handle_match_req(s, &mi);
        break;
    case IPC_WORKER_READY:
        if (w->role == WR_MATCH) {
            w->ready = true;
            IpcMatchInfo out = { w->room_id, w->match_id, (uint32_t)w->pid, 0 };
            notify_lobby(s, IPC_MATCH_READY, 0, &out, sizeof(out));
        }
        break;
    case IPC_HANDOFF: case IPC_HANDOFF_DONE: {
        /* The first field of both payloads is the match id. The descriptor only passes through here. */
        uint32_t match_id = 0;
        if (m->len >= 4) memcpy(&match_id, m->data, 4);
        if (m->type == IPC_HANDOFF_DONE && has_mi) match_id = mi.match_id;
        WorkerSlot *t = w->role == WR_LOBBY ? find_match(s, match_id) : NULL;
        if (t && ipc_send_data(t->ctl, (IpcType)m->type, m->session, fd, m->data, m->len) == 0) {
            if (m->type == IPC_HANDOFF) {
                if (w->clients > 0) w->clients--;
                t->clients++;
                IpcHandoff hd;
                if (m->len >= sizeof(hd)) {                      /* remember who is inside which match (see MemberRec) */
                    memcpy(&hd, m->data, sizeof(hd));
                    for (int i = 0; i < s->cfg->max_clients; i++) if (!s->members[i].used) {
                        MemberRec *r = &s->members[i];
                        r->used = true; r->session = m->session; r->user_id = hd.user_id; r->match_id = t->match_id;
                        hd.name[LB_USER_MAX] = 0;
                        snprintf(r->name, sizeof(r->name), "%s", hd.name);
                        break;
                    }
                }
            }
        } else slog("hand-off message %d for match %u could not be forwarded (%s)", m->type, match_id, t ? strerror(errno) : "no such worker");
        break;
    }
    case IPC_HANDOFF_ACK:
        if (w->role == WR_MATCH) {
            w->acked = true;
            IpcMatchInfo out = { w->room_id, w->match_id, (uint32_t)w->pid, 0 };
            notify_lobby(s, IPC_HANDOFF_ACK, 0, &out, sizeof(out));
        }
        break;
    default: break;
    }
    if (fd >= 0) close(fd);                                   /* forwarded copies live on in the receiver */
}

static void handle_ctl(Sup *s, WorkerSlot *w) {
    for (;;) {
        static IpcMsg m;
        int fd;
        int r = ipc_recv(w->ctl, &m, &fd);
        if (r < 0) return;
        if (r == 0) { close(w->ctl); w->ctl = -1; return; }   /* worker closed its end; SIGCHLD follows */
        sup_on_msg(s, w, &m, fd);
        if (w->ctl < 0) return;
    }
}

static void begin_shutdown(Sup *s) {
    if (s->shutting) return;
    s->shutting = true;
    s->kill_deadline = cq_now_ms() + s->cfg->shutdown_ms;
    slog("shutdown requested: stopping listener and workers");
    close(s->listen_fd); s->listen_fd = -1;
    for (int i = 0; i < s->cfg->max_workers; i++) {
        WorkerSlot *w = &s->slots[i];
        if (w->state == W_FREE) continue;
        if (w->ctl >= 0) ipc_send(w->ctl, IPC_STOP, 0, -1);
        w->state = W_STOPPING;
        if (w->pid > 0) kill(w->pid, SIGTERM);                /* in case the control message cannot be delivered */
    }
}

int supervisor_run(const ServerConfig *cfg) {
    Sup s;
    memset(&s, 0, sizeof(s));
    s.cfg = cfg;
    s.next_match = 1;                                         /* match ids start at 1; 0 means "none" */
    s.slots = calloc((size_t)cfg->max_workers, sizeof(WorkerSlot));
    s.members = calloc((size_t)cfg->max_clients, sizeof(MemberRec));
    if (!s.slots || !s.members) return 1;
    for (int i = 0; i < cfg->max_workers; i++) s.slots[i].ctl = -1;
    cq_ignore_sigpipe();
    if (cq_selfpipe_create(s.sp) < 0) { slog("pipe: %s", strerror(errno)); return 1; }
    g_sig_wr = s.sp[1];
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_NOCLDSTOP;
    sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL); sigaction(SIGCHLD, &sa, NULL);

    uint16_t port = 0;
    s.listen_fd = cq_listen_tcp(cfg->bind_ip, cfg->port, cfg->backlog, &port);
    if (s.listen_fd < 0) { slog("cannot listen on %s:%u: %s", cfg->bind_ip, cfg->port, strerror(errno)); return 1; }
    s.spare_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (cfg->mode == MODE_LOBBY && !spawn_worker(&s, WR_LOBBY, 0, -1)) { slog("cannot start the lobby worker"); return 1; }
    printf("LISTENING %u\n", port);                           /* machine-readable: tests and scripts read the port here */
    fflush(stdout);
    slog("listening on %s:%u (max %d workers x %d clients, %d clients total)", cfg->bind_ip, port, cfg->max_workers, cfg->per_worker, cfg->max_clients);

    s.pfds = calloc((size_t)cfg->max_workers + 2, sizeof(*s.pfds));
    s.who = calloc((size_t)cfg->max_workers + 2, sizeof(*s.who));
    if (!s.pfds || !s.who) return 1;
    for (;;) {
        int n = 0;
        s.pfds[n] = (struct pollfd){ s.sp[0], POLLIN, 0 }; s.who[n++] = NULL;
        if (s.listen_fd >= 0) { s.pfds[n] = (struct pollfd){ s.listen_fd, POLLIN, 0 }; s.who[n++] = NULL; }
        for (int i = 0; i < cfg->max_workers; i++)
            if (s.slots[i].state != W_FREE && s.slots[i].ctl >= 0) { s.pfds[n] = (struct pollfd){ s.slots[i].ctl, POLLIN, 0 }; s.who[n++] = &s.slots[i]; }
        int rc = poll(s.pfds, (nfds_t)n, 500);
        if (rc < 0 && errno != EINTR) { slog("poll: %s", strerror(errno)); break; }
        if (rc > 0) {
            for (int i = 0; i < n; i++) {
                if (!s.pfds[i].revents) continue;
                if (s.who[i]) { if (s.who[i]->ctl == s.pfds[i].fd) handle_ctl(&s, s.who[i]); }
                else if (s.pfds[i].fd == s.sp[0]) {
                    uint8_t b[32];
                    ssize_t r = read(s.sp[0], b, sizeof(b));
                    for (ssize_t k = 0; k < r; k++) if (b[k] == SIGINT || b[k] == SIGTERM) begin_shutdown(&s);
                    reap_children(&s);
                } else if (!s.shutting) accept_clients(&s);
            }
        }
        reap_children(&s);                                    /* cheap, and covers a SIGCHLD that raced with the poll set */
        int64_t now = cq_now_ms();
        int alive = 0;
        for (int i = 0; i < cfg->max_workers; i++) {
            WorkerSlot *w = &s.slots[i];
            if (w->state == W_FREE) continue;
            alive++;
            if (!s.shutting && w->role == WR_MATCH && !w->ready && !w->killed && now - w->spawn_ms > cfg->match_init_ms) {
                slog("match worker %u did not report READY in %d ms: killing it", w->match_id, cfg->match_init_ms);
                w->killed = true;
                kill(w->pid, SIGKILL);                        /* reaped next pass; the lobby is told MATCH_FAIL and rolls the room back */
            }
            bool idle_stoppable = w->role == WR_ECHO || (w->role == WR_MATCH && w->acked);   /* the lobby never idles out */
            if (!s.shutting && idle_stoppable && w->state == W_RUNNING && w->clients == 0 && now - w->empty_since > cfg->worker_idle_ms) {
                slog("worker %u idle for %d ms: stopping it", w->match_id, cfg->worker_idle_ms);
                w->state = W_STOPPING;                        /* no new clients from now on, so the STOP cannot race with an ASSIGN */
                if (w->ctl < 0 || ipc_send(w->ctl, IPC_STOP, 0, -1) != 0) kill(w->pid, SIGTERM);
            }
            if (s.shutting && now > s.kill_deadline) { slog("worker %u ignored shutdown, SIGKILL", w->match_id); kill(w->pid, SIGKILL); }
        }
        if (s.shutting && alive == 0) break;
    }
    for (int i = 0; i < cfg->max_workers; i++) if (s.slots[i].state != W_FREE) { kill(s.slots[i].pid, SIGKILL); waitpid(s.slots[i].pid, NULL, 0); slot_release(&s, &s.slots[i]); }
    if (s.listen_fd >= 0) close(s.listen_fd);
    close(s.spare_fd); close(s.sp[0]); close(s.sp[1]);
    free(s.pfds); free(s.who); free(s.slots); free(s.members);
    slog("stopped cleanly");
    return 0;
}
