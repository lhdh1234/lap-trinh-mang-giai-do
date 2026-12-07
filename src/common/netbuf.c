#include "conquest/netbuf.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/uio.h>

/* ---------- receive buffer ---------- */

bool inbuf_init(InBuf *b) {
    b->cap = CQ_HDR_LEN + CQ_MAX_PAYLOAD;
    b->start = b->end = 0;
    b->buf = malloc(b->cap);
    return b->buf != NULL;
}
void inbuf_free(InBuf *b) { free(b->buf); b->buf = NULL; b->start = b->end = b->cap = 0; }
size_t inbuf_len(const InBuf *b) { return b->end - b->start; }

static void inbuf_compact(InBuf *b) {
    if (b->start == 0) return;
    memmove(b->buf, b->buf + b->start, b->end - b->start);
    b->end -= b->start;
    b->start = 0;
}

IoStatus inbuf_fill(InBuf *b, int fd, size_t *added) {
    *added = 0;
    inbuf_compact(b);
    if (b->end == b->cap) return IO_FULL;
    for (;;) {
        ssize_t n = read(fd, b->buf + b->end, b->cap - b->end);
        if (n > 0) { b->end += (size_t)n; *added = (size_t)n; return IO_OK; }
        if (n == 0) return IO_EOF;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return IO_AGAIN;
        return IO_ERROR;
    }
}

size_t inbuf_append(InBuf *b, const uint8_t *data, size_t n) {
    inbuf_compact(b);
    size_t room = b->cap - b->end;
    if (n > room) n = room;
    memcpy(b->buf + b->end, data, n);
    b->end += n;
    return n;
}

CqParse inbuf_next(InBuf *b, CqHeader *h, const uint8_t **payload) {
    size_t avail = inbuf_len(b);
    CqParse p = cq_header_decode(b->buf + b->start, avail, h);
    if (p != CQ_PARSE_OK) return p;
    if (avail < CQ_HDR_LEN + (size_t)h->payload_len) return CQ_PARSE_NEED_MORE;
    *payload = b->buf + b->start + CQ_HDR_LEN;
    return CQ_PARSE_OK;
}

void inbuf_pop(InBuf *b, const CqHeader *h) {
    b->start += CQ_HDR_LEN + h->payload_len;
    if (b->start == b->end) b->start = b->end = 0;
}

/* ---------- send queue ---------- */

void outq_init(OutQ *q) { memset(q, 0, sizeof(*q)); }

void outq_free(OutQ *q) {
    while (q->head) { OutMsg *m = q->head; q->head = m->next; free(m->payload); free(m); }
    q->tail = NULL; q->bytes = q->count = 0;
}

bool outq_push(OutQ *q, uint8_t type, uint32_t request_id, const uint8_t *payload, size_t plen) {
    if (plen > CQ_MAX_PAYLOAD || q->bytes + CQ_HDR_LEN + plen > CQ_SENDQ_MAX) return false;
    OutMsg *m = calloc(1, sizeof(*m));
    if (!m) return false;
    if (plen) {
        m->payload = malloc(plen);
        if (!m->payload) { free(m); return false; }
        memcpy(m->payload, payload, plen);
    }
    m->plen = (uint32_t)plen;
    cq_header_encode(m->hdr, type, request_id, (uint32_t)plen);
    if (q->tail) q->tail->next = m; else q->head = m;
    q->tail = m;
    q->bytes += CQ_HDR_LEN + plen;
    q->count++;
    return true;
}

/* Consume n written bytes from the front of the queue (may end in the middle of a message). */
static void outq_advance(OutQ *q, size_t n) {
    q->bytes -= n;
    while (n > 0 && q->head) {
        OutMsg *m = q->head;
        size_t left = CQ_HDR_LEN + m->plen - m->sent;
        if (n < left) { m->sent += n; return; }
        n -= left;
        q->head = m->next;
        if (!q->head) q->tail = NULL;
        q->count--;
        free(m->payload); free(m);
    }
}

IoStatus outq_flush(OutQ *q, int fd, size_t *written) {
    *written = 0;
    while (q->head) {
        struct iovec iov[CQ_WRITEV_MAX];
        int cnt = 0;
        for (OutMsg *m = q->head; m && cnt + 2 <= CQ_WRITEV_MAX; m = m->next) {
            if (m->sent < CQ_HDR_LEN) { iov[cnt].iov_base = m->hdr + m->sent; iov[cnt].iov_len = CQ_HDR_LEN - m->sent; cnt++; }
            size_t poff = m->sent > CQ_HDR_LEN ? m->sent - CQ_HDR_LEN : 0;
            if (m->plen > poff) { iov[cnt].iov_base = m->payload + poff; iov[cnt].iov_len = m->plen - poff; cnt++; }
        }
        ssize_t n = writev(fd, iov, cnt);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) return IO_AGAIN;
            return IO_ERROR;
        }
        *written += (size_t)n;
        outq_advance(q, (size_t)n);
    }
    return IO_OK;
}
