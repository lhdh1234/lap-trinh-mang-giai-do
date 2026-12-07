/* Worker core: one process = one role (echo match, lobby or real match). A single poll() loop serves every
 * client socket, so all connection state is owned by this thread. The logger thread only receives text.
 * Roles (lobby.c, match.c) plug in through WorkerOps; the Phase 2 echo behaviour is the role with no hooks. */
#include "worker_core.h"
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

/* ---------- signals: handler only writes to the self-pipe ---------- */
static int g_sig_wr = -1;
static void on_signal(int sig) {
    int saved = errno;
    uint8_t b = (uint8_t)sig;
    if (g_sig_wr >= 0) { ssize_t r = write(g_sig_wr, &b, 1); (void)r; }
    errno = saved;
}

/* ---------- sending ---------- */
bool conn_send(Conn *c, uint8_t type, uint32_t req, const uint8_t *p, size_t n) {
    if (c->out.count == 0) c->last_progress_ms = cq_now_ms();   /* stall timer starts when data first waits */
    return outq_push(&c->out, type, req, p, n);
}

void conn_kill(Conn *c, const char *why) { if (!c->dead) { c->dead = true; c->why = why; } }

/* Protocol failure: tell the peer why (best effort), then close once the ERROR left the queue. */
void conn_fail(Worker *w, Conn *c, CqErrorCode code, const char *text) {
    uint8_t p[2 + CQ_ERROR_TEXT_MAX];
    size_t n = cq_error_pack(p, sizeof(p), (uint16_t)code, text);
    conn_send(c, CQ_ERROR, 0, p, n);
    c->closing = true;
    logger_log(w->lg, LOG_WARN, "session %u (%s): protocol error %d: %s", c->session, c->peer, (int)code, text);
}

void conn_reply_error(Worker *w, Conn *c, uint32_t req, CqErrorCode code, const char *text) {
    uint8_t p[2 + CQ_ERROR_TEXT_MAX];
    size_t n = cq_error_pack(p, sizeof(p), (uint16_t)code, text);
    if (!conn_send(c, CQ_ERROR, req, p, n)) conn_kill(c, "send queue overflow");
    logger_log(w->lg, LOG_DEBUG, "session %u: request %u refused (%d): %s", c->session, req, (int)code, text);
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
        cq_welcome_pack(wp, c->session, w->spec.id, (uint32_t)getpid());
        ok = conn_send(c, CQ_WELCOME, h->request_id, wp, sizeof(wp));
        logger_log(w->lg, LOG_INFO, "session %u (%s): HELLO name='%s'", c->session, c->peer, c->name);
        break;
    }
    case CQ_PING: ok = conn_send(c, CQ_PONG, h->request_id, pl, h->payload_len); break;
    case CQ_ECHO: ok = conn_send(c, CQ_ECHO, h->request_id, pl, h->payload_len); break;
    default:
        if (w->ops && w->ops->on_frame) { w->ops->on_frame(w, c, h, pl); return; }
        conn_fail(w, c, CQ_E_BAD_STATE, "message type not accepted from clients");
        return;
    }
    if (!ok) conn_kill(c, "send queue overflow");
    else w->frames_out++;
}

/* Cuts complete frames out of the receive buffer. Stops early when the output queue is high (backpressure). */
static void process_frames(Worker *w, Conn *c) {
    while (!c->closing && !c->dead && !c->frozen) {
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

void conn_unfreeze(Worker *w, Conn *c) {
    c->frozen = false;
    process_frames(w, c);                                     /* requests buffered while frozen */
    if (!c->dead) conn_flush(w, c);
}

void conn_flush(Worker *w, Conn *c) {
    size_t wrote = 0;
    IoStatus st = outq_flush(&c->out, c->fd, &wrote);
    if (wrote) c->last_progress_ms = cq_now_ms();
    if (st == IO_ERROR) { conn_kill(c, "write error"); return; }
    if (st == IO_OK) c->last_progress_ms = cq_now_ms();
    if (c->closing && c->out.count == 0) { conn_kill(c, "closed after error"); return; }
    /* drained: resume reading and handle buffered requests. A loop, because handling them may fill the queue again
     * and a flush may then empty it at once, leaving no poll event to resume from. */
    while (c->paused && !c->dead && !c->frozen && c->out.bytes <= CQ_SENDQ_LOW) {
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

int worker_ctl_send(Worker *w, IpcType type, uint32_t session, const void *data, size_t len) {
    return ipc_send_data(w->ctl, type, session, -1, data, len);
}

Conn *worker_add_conn(Worker *w, int fd, uint32_t session, bool ready) {
    Conn *c = calloc(1, sizeof(*c));
    if (!c || w->stopping || w->nconns >= w->capacity || !inbuf_init(&c->in)) {
        if (c && c->in.buf) inbuf_free(&c->in);
        free(c);
        close(fd);
        worker_notify_left(w, session);
        logger_log(w->lg, LOG_WARN, "session %u refused (worker full or stopping)", session);
        return NULL;
    }
    cq_set_nonblock(fd);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    c->fd = fd; c->session = session; c->state = ready ? CS_READY : CS_HANDSHAKE;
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
    if (w->ops && w->ops->on_open) w->ops->on_open(w, c);
    return c;
}

static void conn_free(Worker *w, Conn *c) {
    logger_log(w->lg, LOG_INFO, "session %u (%s) closed: %s", c->session, c->name[0] ? c->name : "-", c->why ? c->why : "?");
    if (w->ops && w->ops->on_close) w->ops->on_close(w, c);
    close(c->fd);
    inbuf_free(&c->in);
    outq_free(&c->out);
    if (!c->handed) worker_notify_left(w, c->session);        /* handed-off clients still count: the match worker reports them */
    free(c);
}

void worker_begin_shutdown(Worker *w, const char *reason) {
    if (w->stopping) return;
    w->stopping = true;
    w->stop_deadline = cq_now_ms() + w->cfg->shutdown_ms;
    logger_log(w->lg, LOG_INFO, "shutting down (%s), %d client(s) to disconnect", reason, w->nconns);
    for (int i = 0; i < w->nconns; i++) {
        Conn *c = w->conns[i];
        if (c->handed) { conn_kill(c, "worker stopping"); continue; }   /* the stream now belongs to the match worker */
        uint8_t p[CQ_DISCONNECT_MAX];
        size_t n = strlen("server shutdown");
        memcpy(p, "server shutdown", n);
        conn_send(c, CQ_DISCONNECT, 0, p, n);
        c->closing = true;
        c->frozen = false;
        conn_flush(w, c);
    }
}

static void handle_ctl(Worker *w) {
    for (;;) {
        static IpcMsg m;                                      /* large; the loop is single-threaded */
        int fd;
        int r = ipc_recv(w->ctl, &m, &fd);
        if (r < 0) return;                                    /* EAGAIN: drained */
        if (r == 0) { worker_begin_shutdown(w, "supervisor gone"); return; }
        if (m.type == IPC_ASSIGN && fd >= 0) worker_add_conn(w, fd, m.session, false);
        else if (m.type == IPC_STOP) { if (fd >= 0) close(fd); worker_begin_shutdown(w, "stop requested"); }
        else if (w->ops && w->ops->on_ctl) w->ops->on_ctl(w, &m, fd);
        else if (fd >= 0) close(fd);
    }
}

static void check_timeouts(Worker *w) {
    int64_t now = cq_now_ms();
    for (int i = 0; i < w->nconns; i++) {
        Conn *c = w->conns[i];
        if (c->dead || c->handed) continue;
        if (c->out.count && now - c->last_progress_ms > w->cfg->stall_ms) {
            logger_log(w->lg, LOG_WARN, "session %u (%s): slow client, no write progress for %d ms", c->session, c->peer, w->cfg->stall_ms);
            conn_kill(c, "slow client dropped");
        } else if (!c->closing && c->state == CS_HANDSHAKE && now - c->accepted_ms > w->cfg->handshake_ms) {
            conn_fail(w, c, CQ_E_TIMEOUT, "handshake timeout"); conn_flush(w, c);
        } else if (!c->closing && !c->frozen && now - c->last_rx_ms > w->cfg->idle_ms) {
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

int worker_run(const ServerConfig *cfg, const WorkerSpec *spec, int ctl_fd) {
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
        if (spec->role == WR_LOBBY) snprintf(path, sizeof(path), "%s/lobby.log", cfg->log_dir);
        else snprintf(path, sizeof(path), "%s/match-%u.log", cfg->log_dir, spec->id);
        FILE *f = fopen(path, "a");
        if (f) out = f;
    }
    Logger *lg = logger_start(out, CQ_LOG_QUEUE_LEN);
    Worker w;
    memset(&w, 0, sizeof(w));
    w.cfg = cfg; w.spec = *spec; w.ctl = ctl_fd; w.lg = lg; w.capacity = spec->capacity;
    w.ops = spec->role == WR_LOBBY ? &lobby_ops : spec->role == WR_MATCH ? &match_ops : NULL;
    w.conns = calloc((size_t)w.capacity, sizeof(Conn *));
    struct pollfd *pfds = calloc((size_t)w.capacity + 2, sizeof(*pfds));
    if (!w.conns || !pfds) return 1;
    int rc = 0;
    static const char *const role_name[] = { "echo match", "lobby", "match" };
    logger_log(lg, LOG_INFO, "%s %u worker started, pid %d, capacity %d", role_name[spec->role], spec->id, (int)getpid(), w.capacity);
    if (w.ops && w.ops->init && w.ops->init(&w) != 0) { logger_log(lg, LOG_ERROR, "role initialisation failed"); w.stopping = true; rc = 1; }

    while (!w.stopping || w.nconns > 0) {
        left_flush(&w);
        pfds[0] = (struct pollfd){ sp[0], POLLIN, 0 };
        pfds[1] = (struct pollfd){ ctl_fd, (short)(POLLIN | (w.left_n ? POLLOUT : 0)), 0 };
        int npolled = w.nconns;
        for (int i = 0; i < npolled; i++) {
            Conn *c = w.conns[i];
            short ev = 0;
            if (!c->handed) {
                if (!c->paused && !c->closing && !c->frozen) ev |= POLLIN;
                if (c->out.count) ev |= POLLOUT;               /* only while data waits */
            }
            pfds[2 + i] = (struct pollfd){ c->fd, ev, 0 };
        }
        int poll_ms = 500;
        if (w.ops && w.ops->next_deadline) {                       /* timer của role nằm trong poll timeout: không sleep, không busy-wait */
            int64_t dl = w.ops->next_deadline(&w);
            if (dl > 0) { int64_t left = dl - cq_now_ms(); poll_ms = left <= 0 ? 0 : left < poll_ms ? (int)left : poll_ms; }
        }
        int prc = poll(pfds, (nfds_t)(npolled + 2), poll_ms);
        if (prc < 0) { if (errno == EINTR) continue; logger_log(lg, LOG_ERROR, "poll: %s", strerror(errno)); break; }

        if (pfds[0].revents & POLLIN) {
            uint8_t buf[16];
            ssize_t n = read(sp[0], buf, sizeof(buf));
            for (ssize_t i = 0; i < n; i++) if (buf[i] == SIGINT || buf[i] == SIGTERM) worker_begin_shutdown(&w, "signal");
        }
        if (pfds[1].revents & (POLLIN | POLLHUP)) handle_ctl(&w);

        /* handle_ctl may append connections; only the first `npolled` have revents. Removal happens later. */
        for (int i = 0; i < npolled; i++) {
            Conn *c = w.conns[i];
            short re = pfds[2 + i].revents;
            if (c->fd != pfds[2 + i].fd || !re || c->dead || c->handed) continue;
            if (re & (POLLERR | POLLNVAL)) { conn_kill(c, "socket error"); continue; }
            if (re & POLLIN) conn_read(&w, c);
            if (!c->dead && (re & POLLOUT)) conn_flush(&w, c);
            if (!c->dead && (re & POLLHUP) && !(re & POLLIN)) conn_kill(c, "hangup");
        }
        if (w.ops && w.ops->on_tick) w.ops->on_tick(&w);
        check_timeouts(&w);
        remove_dead(&w);
        if (w.stopping && w.nconns > 0 && cq_now_ms() > w.stop_deadline) {
            for (int i = 0; i < w.nconns; i++) conn_kill(w.conns[i], "shutdown grace expired");
            remove_dead(&w);
        }
    }
    left_flush(&w);
    logger_log(lg, LOG_INFO, "%s %u worker exiting: %lu frames in, %lu out", role_name[spec->role], spec->id, w.frames_in, w.frames_out);
    if (w.ops && w.ops->fini) w.ops->fini(&w);
    logger_stop(lg);
    close(sp[0]); close(sp[1]); close(ctl_fd);
    free(w.conns); free(pfds); free(w.left_q);
    return rc;
}
