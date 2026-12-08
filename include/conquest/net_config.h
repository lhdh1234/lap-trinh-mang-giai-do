#ifndef CONQUEST_NET_CONFIG_H
#define CONQUEST_NET_CONFIG_H
/* Single source of truth for network limits. Runtime-tunable ones are copied into ServerConfig. */

#define CQ_MAGIC            0x4351u      /* "CQ" */
#define CQ_VERSION          2          /* 2: guest session thay REGISTER/LOGIN (không tương thích với v1) */
#define CQ_HDR_LEN          12
#define CQ_MAX_PAYLOAD      65536u       /* frame payload limit, checked by both peers */
#define CQ_NAME_MAX         32           /* HELLO client name */
#define CQ_ERROR_TEXT_MAX   256
#define CQ_DISCONNECT_MAX   128

#define CQ_DEFAULT_PORT         5555
#define CQ_DEFAULT_BIND         "127.0.0.1"
#define CQ_LISTEN_BACKLOG       128
#define CQ_DEFAULT_MAX_CLIENTS  512      /* all workers together */
#define CQ_DEFAULT_MAX_WORKERS  8
#define CQ_DEFAULT_PER_WORKER   64       /* clients in one mock match */

#define CQ_HANDSHAKE_TIMEOUT_MS 5000     /* HELLO must arrive within this time */
#define CQ_IDLE_TIMEOUT_MS      60000    /* no bytes received at all */
#define CQ_STALL_TIMEOUT_MS     10000    /* queued output without any progress => slow client dropped */
#define CQ_WORKER_IDLE_MS       10000    /* empty worker is stopped after this time */
#define CQ_SHUTDOWN_GRACE_MS    3000     /* supervisor waits this long before SIGKILL */

#define CQ_SENDQ_HIGH   (128u * 1024u)   /* above: stop reading from this client (backpressure) */
#define CQ_SENDQ_LOW    (32u * 1024u)    /* below: resume */
#define CQ_SENDQ_MAX    (512u * 1024u)   /* hard cap per connection */
#define CQ_WRITEV_MAX   16               /* iovec entries per writev */
#define CQ_CLIENT_EVENTS_MAX 256         /* decoded frames a client may hold before it stops reading */

#define CQ_LOG_QUEUE_LEN 1024
#define CQ_LOG_LINE_MAX  256
#endif
