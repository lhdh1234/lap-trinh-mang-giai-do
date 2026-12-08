#ifndef CONQUEST_IPC_H
#define CONQUEST_IPC_H
#include <stddef.h>
#include <stdint.h>
#include "conquest/lobby_config.h"
#include "conquest/net_config.h"

/* Supervisor <-> worker control channel: one AF_UNIX SOCK_SEQPACKET socketpair per worker, so every record
 * is one datagram: a 12-byte header, an optional data block, and optionally ONE client socket as SCM_RIGHTS
 * ancillary data. Native byte order (same host, same binary). Never carries game data.
 *
 * Match start (Phase 3), all relayed by the supervisor which only forwards descriptors, never reads them:
 *   lobby --MATCH_REQ--> supervisor (forks the match worker) <--WORKER_READY-- match worker
 *   lobby <--MATCH_READY/FAIL-- supervisor
 *   lobby --HANDOFF(fd, user, team, leftover bytes)-->  supervisor --> match worker   (one per member)
 *   lobby --HANDOFF_DONE(count)--> supervisor --> match worker;   lobby <--HANDOFF_ACK-- supervisor <-- worker
 *   lobby <--MEMBER_LEFT(session)-- supervisor <--CLIENT_LEFT-- match worker;   lobby <--MATCH_ENDED-- supervisor */
typedef enum {
    IPC_ASSIGN = 1,       /* supervisor -> worker: new client (fd attached), session id */
    IPC_STOP,             /* supervisor -> worker: finish and exit */
    IPC_CLIENT_LEFT,      /* worker -> supervisor: a client of this worker is gone (session id) */
    IPC_MATCH_REQ,        /* lobby -> supervisor: IpcMatchInfo{room_id} */
    IPC_WORKER_READY,     /* match worker -> supervisor */
    IPC_MATCH_READY,      /* supervisor -> lobby: IpcMatchInfo{room_id, match_id, worker_pid} */
    IPC_MATCH_FAIL,       /* supervisor -> lobby: IpcMatchInfo{room_id, code = IpcFail} */
    IPC_HANDOFF,          /* lobby -> supervisor -> match worker: fd + IpcHandoff + leftover bytes */
    IPC_HANDOFF_DONE,     /* lobby -> supervisor -> match worker: IpcMatchInfo{match_id, code = member count} */
    IPC_HANDOFF_ACK,      /* match worker -> supervisor -> lobby: IpcMatchInfo{room_id, match_id} */
    IPC_MEMBER_LEFT,      /* supervisor -> lobby: a handed-off member's connection ended (session id) */
    IPC_MATCH_ENDED,      /* supervisor -> lobby: IpcMatchInfo{room_id, match_id} */
    IPC_MEMBER_SYNC       /* supervisor -> (new) lobby: IpcMember of a player already inside a running match */
} IpcType;

typedef enum { IPC_FAIL_FORK = 1, IPC_FAIL_BUSY, IPC_FAIL_INIT, IPC_FAIL_DIED } IpcFail;

typedef struct { uint32_t room_id, match_id, worker_pid, code; } IpcMatchInfo;
/* Followed in the data block by `leftover_len` bytes the lobby had already read from the socket but not yet processed. */
typedef struct { uint32_t match_id, user_id, leftover_len; uint8_t team; char name[LB_USER_MAX + 1]; } IpcHandoff;

typedef struct { uint32_t user_id, match_id; char name[LB_USER_MAX + 1]; } IpcMember;

#define IPC_DATA_MAX (sizeof(IpcHandoff) + CQ_HDR_LEN + CQ_MAX_PAYLOAD)
typedef struct { uint8_t type; uint32_t session; uint32_t len; uint8_t data[IPC_DATA_MAX]; } IpcMsg;

/* fd < 0: no descriptor attached. Never raises SIGPIPE. Returns 0 or -1 (errno: EAGAIN, EPIPE...). */
int ipc_send(int ctl, IpcType type, uint32_t session, int fd);
int ipc_send_data(int ctl, IpcType type, uint32_t session, int fd, const void *data, size_t len);
/* Returns 1 = message (and *fd >= 0 if a descriptor arrived, else -1), 0 = peer closed, -1 = errno (EAGAIN: nothing queued). */
int ipc_recv(int ctl, IpcMsg *msg, int *fd);
#endif
