#include "conquest/netclient.h"
#include "conquest/netutil.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void fail(NetClient *c, const char *msg) {
    if (c->state == NC_CLOSED) return;
    snprintf(c->error, sizeof(c->error), "%s", msg);
    c->state = NC_CLOSED;
    if (c->fd >= 0) { close(c->fd); c->fd = -1; }
}

int nc_connect(NetClient *c, const char *ip, uint16_t port, const char *name, int timeout_ms) {
    memset(c, 0, sizeof(*c));
    c->fd = -1;
    c->next_request_id = 1;
    if (!inbuf_init(&c->in)) return -1;
    outq_init(&c->out);
    snprintf(c->name, sizeof(c->name), "%s", name && *name ? name : "player");
    c->fd = cq_connect_start(ip, port);
    if (c->fd < 0) { int e = errno; inbuf_free(&c->in); c->state = NC_CLOSED; errno = e; return -1; }
    c->state = NC_CONNECTING;
    outq_push(&c->out, CQ_HELLO, c->next_request_id++, (const uint8_t *)c->name, strlen(c->name));   /* sent as soon as connected */
    c->connect_deadline = cq_now_ms() + timeout_ms;
    cq_ignore_sigpipe();
    return 0;
}

int nc_fd(const NetClient *c) { return c->fd; }

short nc_events(const NetClient *c) {
    if (c->fd < 0) return 0;
    if (c->state == NC_CONNECTING) return POLLOUT;
    short ev = 0;
    if (c->ev_count < CQ_CLIENT_EVENTS_MAX) ev |= POLLIN;      /* UI not draining events: stop reading (TCP backpressure) */
    if (c->out.count) ev |= POLLOUT;
    return ev;
}

static void push_event(NetClient *c, const CqHeader *h, const uint8_t *pl) {
    NcEvent *e = calloc(1, sizeof(*e));
    if (!e) { fail(c, "out of memory"); return; }
    if (h->payload_len) {
        e->payload = malloc(h->payload_len);
        if (!e->payload) { free(e); fail(c, "out of memory"); return; }
        memcpy(e->payload, pl, h->payload_len);
    }
    e->type = h->type; e->request_id = h->request_id; e->plen = h->payload_len;
    if (c->ev_tail) c->ev_tail->next = e; else c->ev_head = e;
    c->ev_tail = e;
    c->ev_count++;
}

static void parse_frames(NetClient *c) {
    while (c->state != NC_CLOSED && c->ev_count < CQ_CLIENT_EVENTS_MAX) {
        CqHeader h; const uint8_t *pl = NULL;
        CqParse p = inbuf_next(&c->in, &h, &pl);
        if (p == CQ_PARSE_NEED_MORE) return;
        if (p != CQ_PARSE_OK) { fail(c, "invalid frame from server"); return; }
        if (!cq_payload_valid(h.type, pl, h.payload_len)) { fail(c, "invalid payload from server"); return; }
        switch (h.type) {
        case CQ_WELCOME:
            cq_welcome_unpack(pl, &c->session, &c->match_id, &c->worker_pid);
            if (c->state == NC_HANDSHAKE) c->state = NC_READY;
            break;
        case CQ_PONG: case CQ_ECHO: case CQ_ERROR: case CQ_DISCONNECT:
        case CQ_GUEST_JOINED: case CQ_OK: case CQ_ROOM_LIST: case CQ_ROOM_STATE:
        case CQ_MATCH_STARTED: case CQ_MATCH_BOOTSTRAP: case CQ_SERVER_EVENT:
        case CQ_GAME_SNAPSHOT: case CQ_MOVE_RESULT: case CQ_PLAYER_MOVED: case CQ_QUIZ_DATA: case CQ_QUIZ_RESULT:
        case CQ_MINING_RIGHT_UPDATED: case CQ_RESOURCE_UPDATED: case CQ_MATCH_TIME_SYNC: case CQ_MATCH_FINISHED:
        case CQ_ITEM_CATALOG: case CQ_SHOP_BUY_RESULT: case CQ_INVENTORY_STATE: case CQ_DEFENSE_BUILD_RESULT: case CQ_ATTACK_RESULT: case CQ_CASTLE_STATE_UPDATED: case CQ_CHAT_MESSAGE: break;
        default: fail(c, "unexpected message type from server"); return;
        }
        push_event(c, &h, pl);
        inbuf_pop(&c->in, &h);
    }
}

static void flush(NetClient *c) {
    if (c->fd < 0 || c->state == NC_CONNECTING || c->out.count == 0) return;
    size_t w;
    if (outq_flush(&c->out, c->fd, &w) == IO_ERROR) fail(c, "write failed (server closed the connection)");
}

int nc_pump(NetClient *c, short revents) {
    if (c->state == NC_CLOSED) return -1;
    if (c->state == NC_CONNECTING) {
        if (revents & (POLLOUT | POLLERR | POLLHUP)) {
            int err = 0; socklen_t len = sizeof(err);
            getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &err, &len);
            if (err) { char m[96]; snprintf(m, sizeof(m), "connect failed: %s", strerror(err)); fail(c, m); return -1; }
            c->state = NC_HANDSHAKE;                              /* HELLO is already first in the send queue */
        } else if (cq_now_ms() > c->connect_deadline) { fail(c, "connect timeout"); return -1; }
    }
    if (c->state != NC_CONNECTING && (revents & (POLLIN | POLLHUP))) {
        for (int i = 0; i < 8 && c->state != NC_CLOSED; i++) {   /* bounded: never starve the caller's loop */
            size_t added;
            IoStatus st = inbuf_fill(&c->in, c->fd, &added);
            if (st == IO_OK) { parse_frames(c); continue; }
            if (st == IO_EOF) { parse_frames(c); fail(c, "server closed the connection"); }
            else if (st == IO_ERROR) fail(c, "read error");
            break;
        }
    }
    if (c->state != NC_CLOSED && (revents & POLLERR)) fail(c, "socket error");
    flush(c);
    return c->state == NC_CLOSED ? -1 : 0;
}

uint32_t nc_send(NetClient *c, uint8_t type, const uint8_t *payload, size_t len) {
    if (c->state == NC_CLOSED || c->state == NC_IDLE) return 0;
    uint32_t id = c->next_request_id++;
    if (!outq_push(&c->out, type, id, payload, len)) return 0;  /* queue full: caller sees backpressure */
    flush(c);
    return id;
}

NcEvent *nc_next_event(NetClient *c) {
    NcEvent *e = c->ev_head;
    if (!e) return NULL;
    c->ev_head = e->next;
    if (!c->ev_head) c->ev_tail = NULL;
    e->next = NULL;
    c->ev_count--;
    return e;
}

void nc_event_free(NcEvent *e) { if (e) { free(e->payload); free(e); } }

int nc_wait_event(NetClient *c, NcEvent **out, int timeout_ms) {
    int64_t deadline = cq_now_ms() + timeout_ms;
    for (;;) {
        if ((*out = nc_next_event(c)) != NULL) return 1;
        if (c->state == NC_CLOSED) return -1;
        int64_t left = deadline - cq_now_ms();
        if (left < 0) return 0;
        struct pollfd p = { c->fd, nc_events(c), 0 };
        int rc = poll(&p, 1, left > 200 ? 200 : (int)left);   /* short slices so the connect timeout is honoured */
        if (rc < 0 && errno != EINTR) { fail(c, "poll failed"); continue; }
        nc_pump(c, rc > 0 ? p.revents : 0);
    }
}

void nc_close(NetClient *c, bool say_bye) {
    if (c->fd >= 0 && say_bye && c->state == NC_READY) {
        uint8_t hdr[CQ_HDR_LEN];
        cq_header_encode(hdr, CQ_DISCONNECT, 0, 0);
        flush(c);
        ssize_t r = send(c->fd, hdr, sizeof(hdr), MSG_NOSIGNAL | MSG_DONTWAIT);
        (void)r;
    }
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
    for (NcEvent *e; (e = nc_next_event(c)) != NULL;) nc_event_free(e);
    inbuf_free(&c->in);
    outq_free(&c->out);
    c->state = NC_CLOSED;
}
