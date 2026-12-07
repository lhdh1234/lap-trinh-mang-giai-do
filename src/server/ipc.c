#include "conquest/ipc.h"
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

int ipc_send(int ctl, IpcType type, uint32_t session, int fd) {
    uint8_t rec[8] = { (uint8_t)type, 0, 0, 0 };
    memcpy(rec + 4, &session, 4);                   /* same host: native byte order is fine */
    struct iovec iov = { rec, sizeof(rec) };
    union { struct cmsghdr align; char buf[CMSG_SPACE(sizeof(int))]; } ctrl;
    struct msghdr mh;
    memset(&mh, 0, sizeof(mh));
    mh.msg_iov = &iov;
    mh.msg_iovlen = 1;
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
        if (n == (ssize_t)sizeof(rec)) return 0;
        if (n < 0 && errno == EINTR) continue;
        if (n >= 0) errno = EIO;
        return -1;
    }
}

int ipc_recv(int ctl, IpcMsg *msg, int *fd) {
    uint8_t rec[8];
    struct iovec iov = { rec, sizeof(rec) };
    union { struct cmsghdr align; char buf[CMSG_SPACE(sizeof(int))]; } ctrl;
    struct msghdr mh;
    memset(&mh, 0, sizeof(mh));
    mh.msg_iov = &iov;
    mh.msg_iovlen = 1;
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
    if (n != (ssize_t)sizeof(rec)) { if (*fd >= 0) close(*fd); *fd = -1; errno = EPROTO; return -1; }
    msg->type = rec[0];
    memcpy(&msg->session, rec + 4, 4);
    return 1;
}
