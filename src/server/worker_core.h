#ifndef CONQUEST_WORKER_CORE_H
#define CONQUEST_WORKER_CORE_H
/* Internal to src/server: the connection engine shared by every worker role (echo, lobby, match).
 * One poll() loop owns all connection state; roles plug in through WorkerOps and never touch sockets directly. */
#include "conquest/ipc.h"
#include "conquest/logger.h"
#include "conquest/netbuf.h"
#include "conquest/netutil.h"
#include "conquest/server.h"

typedef enum { CS_HANDSHAKE, CS_READY } ConnState;

typedef struct Conn {
    int fd;
    ConnState state;
    uint32_t session;
    char name[64];                 /* HELLO client name; trong trận: nickname của người chơi (tối đa LB_USER_MAX = 60 byte) */
    char peer[32];
    InBuf in;
    OutQ out;
    int64_t accepted_ms, last_rx_ms, last_progress_ms;
    bool paused;     /* backpressure: output queue is high, stop reading requests from this client */
    bool closing;    /* an ERROR/DISCONNECT is queued; close after it is flushed */
    bool dead;       /* remove at the end of this loop pass */
    bool frozen;     /* a match is starting: stop reading, keep flushing */
    bool handed;     /* the descriptor now belongs to a match worker: no reads, no writes, no timeouts; close our copy */
    const char *why; /* log text for the close */
    void *app;       /* role-specific session data */
} Conn;

typedef struct Worker Worker;
typedef struct WorkerOps {
    int  (*init)(Worker *);                                   /* before the loop; non-zero = abort */
    void (*fini)(Worker *);
    void (*on_open)(Worker *, Conn *);
    void (*on_frame)(Worker *, Conn *, const CqHeader *, const uint8_t *);   /* types the core does not handle itself */
    void (*on_close)(Worker *, Conn *);
    void (*on_ctl)(Worker *, IpcMsg *, int fd);               /* supervisor messages other than ASSIGN/STOP; owns fd */
    void (*on_tick)(Worker *);                                /* once per loop pass, after I/O */
    int64_t (*next_deadline)(Worker *);                       /* thời điểm tuyệt đối (ms) role cần được đánh thức; 0 = không có. Poll ngủ tới đó. */
} WorkerOps;

struct Worker {
    const ServerConfig *cfg;
    WorkerSpec spec;
    const WorkerOps *ops;
    void *app;
    int ctl;
    Logger *lg;
    Conn **conns;
    int nconns, capacity;
    bool stopping;
    int64_t stop_deadline;
    uint32_t *left_q;                 /* CLIENT_LEFT notices not yet delivered to the supervisor */
    size_t left_n, left_cap;
    unsigned long frames_in, frames_out;
};

bool conn_send(Conn *c, uint8_t type, uint32_t req, const uint8_t *p, size_t n);
void conn_kill(Conn *c, const char *why);
void conn_flush(Worker *w, Conn *c);
/* Ends a freeze: reads resume and requests that were already buffered are processed. */
void conn_unfreeze(Worker *w, Conn *c);
/* Fatal protocol error: ERROR frame, then close once it has left the queue. */
void conn_fail(Worker *w, Conn *c, CqErrorCode code, const char *text);
/* Command error: ERROR frame carrying the request id; the connection stays open. */
void conn_reply_error(Worker *w, Conn *c, uint32_t req, CqErrorCode code, const char *text);
/* Registers an already connected socket (takes ownership; closes it on refusal). ready = skip the HELLO handshake. */
Conn *worker_add_conn(Worker *w, int fd, uint32_t session, bool ready);
void worker_begin_shutdown(Worker *w, const char *reason);
int worker_ctl_send(Worker *w, IpcType type, uint32_t session, const void *data, size_t len);

extern const WorkerOps lobby_ops, match_ops;
#endif
