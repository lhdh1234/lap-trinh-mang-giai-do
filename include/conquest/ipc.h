#ifndef CONQUEST_IPC_H
#define CONQUEST_IPC_H
#include <stdint.h>

/* Supervisor <-> worker control channel: one AF_UNIX SOCK_SEQPACKET socketpair per worker.
 * Every record is 8 bytes; IPC_ASSIGN carries a client socket as SCM_RIGHTS ancillary data. */
typedef enum {
    IPC_ASSIGN = 1,       /* supervisor -> worker: new client (fd attached), session id */
    IPC_STOP,             /* supervisor -> worker: finish and exit */
    IPC_CLIENT_LEFT       /* worker -> supervisor: a client of this worker is gone */
} IpcType;

typedef struct { uint8_t type; uint32_t session; } IpcMsg;

/* fd < 0: no descriptor attached. Never raises SIGPIPE. Returns 0 or -1 (errno: EAGAIN, EPIPE...). */
int ipc_send(int ctl, IpcType type, uint32_t session, int fd);
/* Returns 1 = message (and *fd >= 0 if a descriptor arrived, else -1), 0 = peer closed, -1 = errno (EAGAIN: nothing queued). */
int ipc_recv(int ctl, IpcMsg *msg, int *fd);
#endif
