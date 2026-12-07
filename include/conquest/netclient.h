#ifndef CONQUEST_NETCLIENT_H
#define CONQUEST_NETCLIENT_H
#include <poll.h>
#include "conquest/netbuf.h"

/* Non-blocking network client for the game client of later phases. The caller owns the event loop:
 *   poll({..., {nc_fd(c), nc_events(c)}}) -> nc_pump(c, revents) -> nc_next_event(c) ...
 * Nothing here ever blocks (connect, read and write are all non-blocking). */
typedef enum { NC_IDLE, NC_CONNECTING, NC_HANDSHAKE, NC_READY, NC_CLOSED } NcState;

typedef struct NcEvent { uint8_t type; uint32_t request_id; uint8_t *payload; uint32_t plen; struct NcEvent *next; } NcEvent;

typedef struct {
    int fd;
    NcState state;
    InBuf in;
    OutQ out;
    NcEvent *ev_head, *ev_tail;
    int ev_count;
    char name[CQ_NAME_MAX + 1];
    uint32_t session, match_id, worker_pid;      /* from WELCOME */
    uint32_t next_request_id;
    int64_t connect_deadline;
    char error[96];                              /* why the connection ended, "" while healthy */
} NetClient;

/* Starts a non-blocking connect to an IPv4 address and queues HELLO. 0 or -1 (errno). */
int nc_connect(NetClient *c, const char *ip, uint16_t port, const char *name, int timeout_ms);
int nc_fd(const NetClient *c);
short nc_events(const NetClient *c);             /* POLLIN/POLLOUT interest for the poll set */
/* Process I/O after poll() reported `revents` (0 is fine: also checks the connect timeout). Returns 0, or -1 once closed. */
int nc_pump(NetClient *c, short revents);
/* Queue a frame and try to write it right away. Returns the request id used (>0) or 0 on failure. */
uint32_t nc_send(NetClient *c, uint8_t type, const uint8_t *payload, size_t len);
/* Pops a decoded server frame (caller frees with nc_event_free). NULL if none. Frames received before
 * the connection closed stay available. */
NcEvent *nc_next_event(NetClient *c);
void nc_event_free(NcEvent *e);
/* Convenience for tools/tests: poll+pump until an event arrives. Returns 1 event, 0 timeout, -1 closed (no events left). */
int nc_wait_event(NetClient *c, NcEvent **out, int timeout_ms);
/* Best-effort DISCONNECT, then close the socket and free all buffers. */
void nc_close(NetClient *c, bool say_bye);
#endif
