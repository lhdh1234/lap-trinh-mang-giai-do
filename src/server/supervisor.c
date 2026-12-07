/* Main server: accepts TCP connections, forks match workers on demand and hands each client socket to a
 * worker over a Unix-domain socket (SCM_RIGHTS). It never reads from a client socket, so parent and child
 * can never both read one. The supervisor is single-threaded; that is what makes fork() safe here. */
#include "conquest/server.h"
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
typedef struct { pid_t pid; int ctl; uint32_t match_id; int clients; WState state; int64_t empty_since; } WorkerSlot;

typedef struct {
    const ServerConfig *cfg;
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
}

/* ---------- workers ---------- */
static WorkerSlot *spawn_worker(Sup *s, int pending_client_fd) {
    WorkerSlot *slot = NULL;
    for (int i = 0; i < s->cfg->max_workers; i++) if (s->slots[i].state == W_FREE) { slot = &s->slots[i]; break; }
    if (!slot) return NULL;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) < 0) { slog("socketpair: %s", strerror(errno)); return NULL; }
    uint32_t match_id = s->next_match++;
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
        free(s->pfds); free(s->who); free(s->slots);            /* the child's copies of the supervisor's heap: it never returns there */
#ifdef __SANITIZE_ADDRESS__
        exit(worker_run(s->cfg, match_id, sv[1]));              /* sanitizer builds: run atexit so LeakSanitizer also checks the worker */
#else
        _exit(worker_run(s->cfg, match_id, sv[1]));
#endif
    }
    close(sv[1]);
    cq_set_nonblock(sv[0]);
    slot->pid = pid; slot->ctl = sv[0]; slot->match_id = match_id; slot->clients = 0;
    slot->state = W_RUNNING; slot->empty_since = cq_now_ms();
    slog("forked match worker %u (pid %d)", match_id, (int)pid);
    return slot;
}

static void slot_release(Sup *s, WorkerSlot *w) {
    s->total_clients -= w->clients;
    if (w->ctl >= 0) close(w->ctl);
    memset(w, 0, sizeof(*w));
    w->ctl = -1;
}

/* SIGCHLD arrives through the self-pipe; waitpid(WNOHANG) in a loop reaps every exited child (no zombies). */
static void reap_children(Sup *s) {
    int st;
    pid_t pid;
    while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
        for (int i = 0; i < s->cfg->max_workers; i++) {
            WorkerSlot *w = &s->slots[i];
            if (w->state != W_FREE && w->pid == pid) {
                if (WIFEXITED(st)) slog("match worker %u (pid %d) exited with status %d, %d client(s) were attached", w->match_id, (int)pid, WEXITSTATUS(st), w->clients);
                else slog("match worker %u (pid %d) killed by signal %d, %d client(s) lost", w->match_id, (int)pid, WTERMSIG(st), w->clients);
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
        for (int i = 0; i < s->cfg->max_workers; i++)         /* fill the first worker that has room */
            if (s->slots[i].state == W_RUNNING && s->slots[i].clients < s->cfg->per_worker) { w = &s->slots[i]; break; }
        if (!w) w = spawn_worker(s, cfd);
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

static void handle_ctl(Sup *s, WorkerSlot *w) {
    for (;;) {
        IpcMsg m; int fd;
        int r = ipc_recv(w->ctl, &m, &fd);
        if (r < 0) return;
        if (fd >= 0) close(fd);
        if (r == 0) { close(w->ctl); w->ctl = -1; return; }   /* worker closed its end; SIGCHLD follows */
        if (m.type == IPC_CLIENT_LEFT && w->clients > 0) {
            w->clients--; s->total_clients--;
            if (w->clients == 0) w->empty_since = cq_now_ms();
        }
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
    if (!s.slots) return 1;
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
            if (!s.shutting && w->state == W_RUNNING && w->clients == 0 && now - w->empty_since > cfg->worker_idle_ms) {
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
    free(s.pfds); free(s.who); free(s.slots);
    slog("stopped cleanly");
    return 0;
}
