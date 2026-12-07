#include "conquest/ipc.h"
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

typedef struct { uint8_t type, pad[3]; uint32_t session, len; } IpcHdr;

int ipc_send(int ctl, IpcType type, uint32_t session, int fd) { return ipc_send_data(ctl, type, session, fd, NULL, 0); }

int ipc_send_data(int ctl, IpcType type, uint32_t session, int fd, const void *data, size_t len) {
    if (len > IPC_DATA_MAX) { errno = EMSGSIZE; return -1; }
    IpcHdr h = { type, { 0, 0, 0 }, session, (uint32_t)len };
    struct iovec iov[2] = { { &h, sizeof(h) }, { (void *)data, len } };
    union { struct cmsghdr align; char buf[CMSG_SPACE(sizeof(int))]; } ctrl;
    struct msghdr mh;
    memset(&mh, 0, sizeof(mh));
    mh.msg_iov = iov;
    mh.msg_iovlen = len ? 2 : 1;
    if (fd >= 0) {
        memset(&ctrl, 0, sizeof(ctrl));
        mh.msg_control = ctrl.buf;
        mh.msg_controllen = sizeof(ctrl.buf);
        struct cmsghdr *c = CMSG_FIRSTHDR(&mh);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &fd, sizeof(int));
    }
    for (;;) {
        ssize_t n = sendmsg(ctl, &mh, MSG_NOSIGNAL);
        if (n == (ssize_t)(sizeof(h) + len)) return 0;
        if (n < 0 && errno == EINTR) continue;
        if (n >= 0) errno = EIO;
        return -1;
    }
}

int ipc_recv(int ctl, IpcMsg *msg, int *fd) {
    IpcHdr h;
    struct iovec iov[2] = { { &h, sizeof(h) }, { msg->data, sizeof(msg->data) } };
    union { struct cmsghdr align; char buf[CMSG_SPACE(sizeof(int))]; } ctrl;
    struct msghdr mh;
    memset(&mh, 0, sizeof(mh));
    mh.msg_iov = iov;
    mh.msg_iovlen = 2;
    mh.msg_control = ctrl.buf;
    mh.msg_controllen = sizeof(ctrl.buf);
    *fd = -1;
    ssize_t n;
    do { n = recvmsg(ctl, &mh, MSG_CMSG_CLOEXEC); } while (n < 0 && errno == EINTR);
    if (n < 0) return -1;
    if (n == 0) return 0;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&mh); c; c = CMSG_NXTHDR(&mh, c)) {
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len == CMSG_LEN(sizeof(int)))
            memcpy(fd, CMSG_DATA(c), sizeof(int));
    }
    /* A descriptor that arrives with a malformed or truncated record is closed here, never leaked. */
    if (n < (ssize_t)sizeof(h) || (mh.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) || (size_t)n != sizeof(h) + h.len) {
        if (*fd >= 0) close(*fd);
        *fd = -1;
        errno = EPROTO;
        return -1;
    }
    msg->type = h.type;
    msg->session = h.session;
    msg->len = h.len;
    return 1;
}
