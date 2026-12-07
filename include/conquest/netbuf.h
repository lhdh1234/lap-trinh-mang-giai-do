#ifndef CONQUEST_NETBUF_H
#define CONQUEST_NETBUF_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <sys/types.h>
#include "conquest/protocol.h"

/* Per-connection buffers shared by server worker and client module. Both are bounded. */

typedef enum { IO_OK = 0, IO_AGAIN, IO_FULL, IO_EOF, IO_ERROR } IoStatus;

/* Receive buffer: bytes arrive in arbitrary pieces; frames are cut out of it incrementally. */
typedef struct { uint8_t *buf; size_t cap, start, end; } InBuf;
bool inbuf_init(InBuf *b);                        /* capacity = one maximal frame */
void inbuf_free(InBuf *b);
size_t inbuf_len(const InBuf *b);
/* One read() (EINTR retried). IO_OK = bytes added (*added), IO_AGAIN = EAGAIN, IO_FULL = no room,
 * IO_EOF = peer closed, IO_ERROR = errno set. */
IoStatus inbuf_fill(InBuf *b, int fd, size_t *added);
/* Appends bytes without a socket (tests). */
size_t inbuf_append(InBuf *b, const uint8_t *data, size_t n);
/* CQ_PARSE_OK: a whole frame is buffered, *payload points into the buffer until inbuf_pop().
 * CQ_PARSE_NEED_MORE: incomplete. Other values: the stream is corrupt. */
CqParse inbuf_next(InBuf *b, CqHeader *h, const uint8_t **payload);
void inbuf_pop(InBuf *b, const CqHeader *h);

/* Send queue: frames are kept as header + payload and written with writev(). */
typedef struct OutMsg { uint8_t hdr[CQ_HDR_LEN]; uint8_t *payload; uint32_t plen; size_t sent; struct OutMsg *next; } OutMsg;
typedef struct { OutMsg *head, *tail; size_t bytes, count; } OutQ;
void outq_init(OutQ *q);
void outq_free(OutQ *q);
/* Copies the payload. Returns false (queue unchanged) if the hard cap CQ_SENDQ_MAX would be exceeded or OOM. */
bool outq_push(OutQ *q, uint8_t type, uint32_t request_id, const uint8_t *payload, size_t plen);
/* writev() until the queue is empty or the socket would block. Partial writes advance inside a message.
 * IO_OK = queue empty, IO_AGAIN = data left (*written tells progress), IO_ERROR = errno set (EPIPE, ECONNRESET...). */
IoStatus outq_flush(OutQ *q, int fd, size_t *written);
#endif
