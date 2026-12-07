/* Match worker: one process = one (mock) match. A single poll() loop serves every client socket, so all
 * connection state is owned by this thread. The logger thread only receives text. */
#include "conquest/server.h"
#include "conquest/ipc.h"
#include "conquest/logger.h"
#include "conquest/netbuf.h"
#include "conquest/netutil.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef enum { CS_HANDSHAKE, CS_READY } ConnState;

typedef struct {
    int fd;
    ConnState state;
    uint32_t session;
    char name[CQ_NAME_MAX + 1];
    char peer[32];
    InBuf in;
    OutQ out;
    int64_t accepted_ms, last_rx_ms, last_progress_ms;
    bool paused;     /* backpressure: output queue is high, stop reading requests from this client */
    bool closing;    /* an ERROR/DISCONNECT is queued; close after it is flushed */
    bool dead;       /* remove at the end of this loop pass */
    const char *why; /* log text for the close */
} Conn;

typedef struct {
    const ServerConfig *cfg;
    uint32_t match_id;
    int ctl;
    Logger *lg;
    Conn **conns;
    int nconns;
    bool stopping;
    int64_t stop_deadline;
    uint32_t *left_q;                 /* CLIENT_LEFT notices not yet delivered to the supervisor */
    size_t left_n, left_cap;
    unsigned long frames_in, frames_out;
} Worker;

/* ---------- signals: handler only writes to the self-pipe ---------- */
static int g_sig_wr = -1;
static void on_signal(int sig) {
    int saved = errno;
    uint8_t b = (uint8_t)sig;
    if (g_sig_wr >= 0) { ssize_t r = write(g_sig_wr, &b, 1); (void)r; }
    errno = saved;
}

/* ---------- sending ---------- */
static bool conn_send(Conn *c, uint8_t type, uint32_t req, const uint8_t *p, size_t n) {
    if (c->out.count == 0) c->last_progress_ms = cq_now_ms();   /* stall timer starts when data first waits */
    return outq_push(&c->out, type, req, p, n);
}

static void conn_kill(Conn *c, const char *why) { if (!c->dead) { c->dead = true; c->why = why; } }

/* Protocol failure: tell the peer why (best effort), then close once the ERROR left the queue. */
static void conn_fail(Worker *w, Conn *c, CqErrorCode code, const char *text) {
    uint8_t p[2 + CQ_ERROR_TEXT_MAX];
    size_t n = cq_error_pack(p, sizeof(p), (uint16_t)code, text);
    conn_send(c, CQ_ERROR, 0, p, n);
    c->closing = true;
    logger_log(w->lg, LOG_WARN, "session %u (%s): protocol error %d: %s", c->session, c->peer, (int)code, text);
}

/* ---------- request handling ---------- */
static void dispatch(Worker *w, Conn *c, const CqHeader *h, const uint8_t *pl) {
    w->frames_in++;
    if (h->type == CQ_DISCONNECT) { logger_log(w->lg, LOG_INFO, "session %u: client says bye", c->session); conn_kill(c, "client disconnect"); return; }
    if (c->state == CS_HANDSHAKE && h->type != CQ_HELLO) { conn_fail(w, c, CQ_E_BAD_STATE, "HELLO expected first"); return; }
    bool ok = true;
    switch (h->type) {
    case CQ_HELLO: {
        if (c->state != CS_HANDSHAKE) { conn_fail(w, c, CQ_E_BAD_STATE, "duplicate HELLO"); return; }
        memcpy(c->name, pl, h->payload_len);
        c->name[h->payload_len] = '\0';
        c->state = CS_READY;
        uint8_t wp[CQ_WELCOME_LEN];
        cq_welcome_pack(wp, c->session, w->match_id, (uint32_t)getpid());
        ok = conn_send(c, CQ_WELCOME, h->request_id, wp, sizeof(wp));
        logger_log(w->lg, LOG_INFO, "session %u (%s): HELLO name='%s'", c->session, c->peer, c->name);
        break;
    }
    case CQ_PING: ok = conn_send(c, CQ_PONG, h->request_id, pl, h->payload_len); break;
    case CQ_ECHO: ok = conn_send(c, CQ_ECHO, h->request_id, pl, h->payload_len); break;
    default: conn_fail(w, c, CQ_E_BAD_STATE, "message type not accepted from clients"); return;
    }
    if (!ok) conn_kill(c, "send queue overflow");
    else w->frames_out++;
}

/* Cuts complete frames out of the receive buffer. Stops early when the output queue is high (backpressure). */
static void process_frames(Worker *w, Conn *c) {
    while (!c->closing && !c->dead) {
        if (c->out.bytes >= CQ_SENDQ_HIGH) { c->paused = true; return; }
        CqHeader h;
        const uint8_t *pl = NULL;
        CqParse p = inbuf_next(&c->in, &h, &pl);
        if (p == CQ_PARSE_NEED_MORE) return;
        if (p != CQ_PARSE_OK) {
            static const char *const msg[] = { "", "", "bad magic", "unsupported version", "unknown message type", "payload too large" };
            conn_fail(w, c, cq_error_for_parse(p), msg[p]);
            return;
        }
        if (!cq_payload_valid(h.type, pl, h.payload_len)) { conn_fail(w, c, CQ_E_BAD_PAYLOAD, "invalid payload for message type"); return; }
        dispatch(w, c, &h, pl);
        inbuf_pop(&c->in, &h);
    }
}

static void conn_flush(Worker *w, Conn *c) {
    size_t wrote = 0;
    IoStatus st = outq_flush(&c->out, c->fd, &wrote);
    if (wrote) c->last_progress_ms = cq_now_ms();
    if (st == IO_ERROR) { conn_kill(c, "write error"); return; }
    if (st == IO_OK) c->last_progress_ms = cq_now_ms();
    if (c->closing && c->out.count == 0) { conn_kill(c, "closed after error"); return; }
    /* drained: resume reading and handle buffered requests. A loop, because handling them may fill the queue again
     * and a flush may then empty it at once, leaving no poll event to resume from. */
    while (c->paused && !c->dead && c->out.bytes <= CQ_SENDQ_LOW) {
        c->paused = false;
        process_frames(w, c);
        if (c->out.count) { size_t more; IoStatus s2 = outq_flush(&c->out, c->fd, &more); if (s2 == IO_ERROR) { conn_kill(c, "write error"); break; } }
        if (c->closing && c->out.count == 0) conn_kill(c, "closed after error");
    }
}

static void conn_read(Worker *w, Conn *c) {
    size_t added;
    IoStatus st = inbuf_fill(&c->in, c->fd, &added);
    switch (st) {
    case IO_OK:
        c->last_rx_ms = cq_now_ms();
        process_frames(w, c);
        if (!c->dead) conn_flush(w, c);                       /* optimistic write: usually completes without POLLOUT */
        break;
    case IO_EOF:
        conn_kill(c, inbuf_len(&c->in) ? "peer closed in the middle of a frame" : "peer closed");
        break;
    case IO_ERROR: conn_kill(c, "read error"); break;
    default: break;
    }
}

/* ---------- connections ---------- */
static void worker_notify_left(Worker *w, uint32_t session) {
    if (w->left_n == w->left_cap) {
        size_t cap = w->left_cap ? w->left_cap * 2 : 16;
        uint32_t *q = realloc(w->left_q, cap * sizeof(*q));
        if (!q) return;
        w->left_q = q; w->left_cap = cap;
    }
    w->left_q[w->left_n++] = session;
}

static void left_flush(Worker *w) {
    size_t i = 0;
    while (i < w->left_n && ipc_send(w->ctl, IPC_CLIENT_LEFT, w->left_q[i], -1) == 0) i++;
    if (i) { memmove(w->left_q, w->left_q + i, (w->left_n - i) * sizeof(uint32_t)); w->left_n -= i; }
}

static void conn_add(Worker *w, int fd, uint32_t session) {
    Conn *c = calloc(1, sizeof(*c));
    if (!c || w->stopping || w->nconns >= w->cfg->per_worker || !inbuf_init(&c->in)) {
        if (c && c->in.buf) inbuf_free(&c->in);
        free(c);
        close(fd);
        worker_notify_left(w, session);
        logger_log(w->lg, LOG_WARN, "session %u refused (worker full or stopping)", session);
        return;
    }
    cq_set_nonblock(fd);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    c->fd = fd; c->session = session; c->state = CS_HANDSHAKE;
    c->accepted_ms = c->last_rx_ms = c->last_progress_ms = cq_now_ms();
    outq_init(&c->out);
    struct sockaddr_in sa; socklen_t sl = sizeof(sa);
    if (getpeername(fd, (struct sockaddr *)&sa, &sl) == 0) {
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &sa.sin_addr, ip, sizeof(ip));
        snprintf(c->peer, sizeof(c->peer), "%s:%u", ip, ntohs(sa.sin_port));
    } else snprintf(c->peer, sizeof(c->peer), "?");
    w->conns[w->nconns++] = c;
    logger_log(w->lg, LOG_INFO, "session %u accepted from %s (%d client(s))", session, c->peer, w->nconns);
}

static void conn_free(Worker *w, Conn *c) {
    logger_log(w->lg, LOG_INFO, "session %u (%s) closed: %s", c->session, c->name[0] ? c->name : "-", c->why ? c->why : "?");
    close(c->fd);
    inbuf_free(&c->in);
    outq_free(&c->out);
    worker_notify_left(w, c->session);
    free(c);
}

static void begin_shutdown(Worker *w, const char *reason) {
    if (w->stopping) return;
    w->stopping = true;
    w->stop_deadline = cq_now_ms() + w->cfg->shutdown_ms;
    logger_log(w->lg, LOG_INFO, "shutting down (%s), %d client(s) to disconnect", reason, w->nconns);
    for (int i = 0; i < w->nconns; i++) {
        Conn *c = w->conns[i];
        uint8_t p[CQ_DISCONNECT_MAX];
        size_t n = strlen("server shutdown");
        memcpy(p, "server shutdown", n);
        conn_send(c, CQ_DISCONNECT, 0, p, n);
        c->closing = true;
        conn_flush(w, c);
    }
}

static void handle_ctl(Worker *w) {
    for (;;) {
        IpcMsg m; int fd;
        int r = ipc_recv(w->ctl, &m, &fd);
        if (r < 0) return;                                    /* EAGAIN: drained */
        if (r == 0) { begin_shutdown(w, "supervisor gone"); return; }
        if (m.type == IPC_ASSIGN && fd >= 0) conn_add(w, fd, m.session);
        else if (m.type == IPC_STOP) begin_shutdown(w, "stop requested");
        else if (fd >= 0) close(fd);
    }
}

static void check_timeouts(Worker *w) {
    int64_t now = cq_now_ms();
    for (int i = 0; i < w->nconns; i++) {
        Conn *c = w->conns[i];
        if (c->dead) continue;
        if (c->out.count && now - c->last_progress_ms > w->cfg->stall_ms) {
            logger_log(w->lg, LOG_WARN, "session %u (%s): slow client, no write progress for %d ms", c->session, c->peer, w->cfg->stall_ms);
            conn_kill(c, "slow client dropped");
        } else if (!c->closing && c->state == CS_HANDSHAKE && now - c->accepted_ms > w->cfg->handshake_ms) {
            conn_fail(w, c, CQ_E_TIMEOUT, "handshake timeout"); conn_flush(w, c);
        } else if (!c->closing && now - c->last_rx_ms > w->cfg->idle_ms) {
            conn_fail(w, c, CQ_E_TIMEOUT, "idle timeout"); conn_flush(w, c);
        }
    }
}

static void remove_dead(Worker *w) {
    for (int i = 0; i < w->nconns;) {
        if (w->conns[i]->dead) { conn_free(w, w->conns[i]); w->conns[i] = w->conns[--w->nconns]; }
        else i++;
    }
}

int worker_run(const ServerConfig *cfg, uint32_t match_id, int ctl_fd) {
    int sp[2];
    if (cq_selfpipe_create(sp) < 0) return 1;
    g_sig_wr = sp[1];
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sa.sa_handler = SIG_DFL;
    sigaction(SIGCHLD, &sa, NULL);                            /* inherited from the supervisor; a worker has no children */
    cq_ignore_sigpipe();
    cq_set_nonblock(ctl_fd);

    /* Threads are created only here, after fork(): the supervisor itself stays single-threaded. */
    FILE *out = stderr;
    if (cfg->log_dir[0]) {
        char path[320];
        snprintf(path, sizeof(path), "%s/match-%u.log", cfg->log_dir, match_id);
        FILE *f = fopen(path, "a");
        if (f) out = f;
    }
    Logger *lg = logger_start(out, CQ_LOG_QUEUE_LEN);
    Worker w;
    memset(&w, 0, sizeof(w));
    w.cfg = cfg; w.match_id = match_id; w.ctl = ctl_fd; w.lg = lg;
    w.conns = calloc((size_t)cfg->per_worker, sizeof(Conn *));
    struct pollfd *pfds = calloc((size_t)cfg->per_worker + 2, sizeof(*pfds));
    if (!w.conns || !pfds) return 1;
    logger_log(lg, LOG_INFO, "match %u worker started, pid %d, capacity %d", match_id, (int)getpid(), cfg->per_worker);

    while (!w.stopping || w.nconns > 0) {
        left_flush(&w);
        pfds[0] = (struct pollfd){ sp[0], POLLIN, 0 };
        pfds[1] = (struct pollfd){ ctl_fd, (short)(POLLIN | (w.left_n ? POLLOUT : 0)), 0 };
        int npolled = w.nconns;
        for (int i = 0; i < npolled; i++) {
            Conn *c = w.conns[i];
            short ev = 0;
            if (!c->paused && !c->closing) ev |= POLLIN;
            if (c->out.count) ev |= POLLOUT;                   /* only while data waits */
            pfds[2 + i] = (struct pollfd){ c->fd, ev, 0 };
        }
        int rc = poll(pfds, (nfds_t)(npolled + 2), 500);
        if (rc < 0) { if (errno == EINTR) continue; logger_log(lg, LOG_ERROR, "poll: %s", strerror(errno)); break; }

        if (pfds[0].revents & POLLIN) {
            uint8_t buf[16];
            ssize_t n = read(sp[0], buf, sizeof(buf));
            for (ssize_t i = 0; i < n; i++) if (buf[i] == SIGINT || buf[i] == SIGTERM) begin_shutdown(&w, "signal");
        }
        if (pfds[1].revents & (POLLIN | POLLHUP)) handle_ctl(&w);

        /* handle_ctl may append connections; only the first `npolled` have revents. Removal happens later. */
        for (int i = 0; i < npolled; i++) {
            Conn *c = w.conns[i];
            short re = pfds[2 + i].revents;
            if (c->fd != pfds[2 + i].fd || !re || c->dead) continue;
            if (re & (POLLERR | POLLNVAL)) { conn_kill(c, "socket error"); continue; }
            if (re & POLLIN) conn_read(&w, c);
            if (!c->dead && (re & POLLOUT)) conn_flush(&w, c);
            if (!c->dead && (re & POLLHUP) && !(re & POLLIN)) conn_kill(c, "hangup");
        }
        check_timeouts(&w);
        remove_dead(&w);
        if (w.stopping && w.nconns > 0 && cq_now_ms() > w.stop_deadline) {
            for (int i = 0; i < w.nconns; i++) conn_kill(w.conns[i], "shutdown grace expired");
            remove_dead(&w);
        }
    }
    left_flush(&w);
    logger_log(lg, LOG_INFO, "match %u worker exiting: %lu frames in, %lu out", match_id, w.frames_in, w.frames_out);
    logger_stop(lg);
    close(sp[0]); close(sp[1]); close(ctl_fd);
    free(w.conns); free(pfds); free(w.left_q);
    return 0;
}
