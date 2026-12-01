/* droidmedia-remote wire protocol, shared by droidmedia-host (arm64, UT host) and
 * libdroidmedia-remote (armhf, MeeGo container).
 *
 * One SOCK_SEQPACKET connection per camera, plus one control connection for the calls that
 * need no camera. Requests get exactly one reply (op | DMR_REPLY); events flow host->client
 * at any time. Every message is a header and at most DMR_MAX_PAYLOAD bytes; large data
 * (preview frames, images) goes through memfds passed with SCM_RIGHTS. */
#ifndef DMR_PROTOCOL_H
#define DMR_PROTOCOL_H

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#define DMR_SOCKET_ENV "DROIDMEDIA_REMOTE_SOCKET"
#define DMR_SOCKET_DEFAULT "/tmp/droidmedia-remote.sock"   /* container path */
#define DMR_MAX_PAYLOAD 65536
#define DMR_REPLY 0x8000u

enum {
    /* requests; a/b/c and payload as noted, reply in a unless noted */
    DMR_GET_NUMBER_OF_CAMERAS = 1,
    DMR_GET_INFO,               /* a=camera; reply a=ok b=facing c=orientation */
    DMR_CAMERA_CONSTANTS,       /* reply payload DroidMediaCameraConstants */
    DMR_CONNECT,                /* a=camera */
    DMR_DISCONNECT,
    DMR_LOCK,
    DMR_UNLOCK,
    DMR_START_PREVIEW,
    DMR_STOP_PREVIEW,
    DMR_IS_PREVIEW_ENABLED,
    DMR_START_AUTO_FOCUS,
    DMR_CANCEL_AUTO_FOCUS,
    DMR_SEND_COMMAND,           /* a=cmd b=arg1 c=arg2 */
    DMR_SET_PREVIEW_CALLBACK_FLAGS, /* a=flags */
    DMR_SET_PARAMETERS,         /* payload NUL-terminated string */
    DMR_GET_PARAMETERS,         /* reply payload NUL-terminated string */
    DMR_TAKE_PICTURE,           /* a=msg type */
    DMR_ENABLE_FACE_DETECTION,  /* a=type b=enable */
    DMR_START_RECORDING,
    DMR_STOP_RECORDING,
    DMR_IS_RECORDING_ENABLED,
    DMR_FRAME_DONE,             /* a=ring generation b=slot; no reply */

    /* events */
    DMR_EV_SHUTTER = 100,
    DMR_EV_FOCUS,               /* a=arg */
    DMR_EV_FOCUS_MOVE,          /* a=arg */
    DMR_EV_ERROR,               /* a=arg */
    DMR_EV_ZOOM,                /* a=value b=arg */
    DMR_EV_RAW_IMAGE,           /* fd: memfd holding the data */
    DMR_EV_COMPRESSED_IMAGE,    /* fd */
    DMR_EV_POSTVIEW_FRAME,      /* fd */
    DMR_EV_RAW_IMAGE_NOTIFY,
    DMR_EV_PREVIEW_RING,        /* fd; a=generation b=slots c=slot size */
    DMR_EV_PREVIEW_FRAME,       /* a=generation b=slot c=size; answer with DMR_FRAME_DONE */
    DMR_EV_PREVIEW_METADATA,    /* payload DroidMediaCameraFace[] */
};

struct dmr_msg {
    uint32_t op;
    int32_t a, b, c;
    uint32_t len;               /* payload bytes following the header */
};

/* Sends one message, with an optional fd (fd < 0: none). Callers serialise sends. */
static inline int dmr_send(int sock, uint32_t op, int32_t a, int32_t b, int32_t c,
                           const void *payload, uint32_t len, int fd)
{
    struct dmr_msg h;
    struct iovec iov[2];
    struct msghdr m;
    char cbuf[CMSG_SPACE(sizeof(int))];

    h.op = op; h.a = a; h.b = b; h.c = c; h.len = len;
    iov[0].iov_base = &h;
    iov[0].iov_len = sizeof h;
    iov[1].iov_base = (void *)payload;
    iov[1].iov_len = len;
    memset(&m, 0, sizeof m);
    m.msg_iov = iov;
    m.msg_iovlen = len ? 2 : 1;
    if (fd >= 0) {
        struct cmsghdr *cm;
        memset(cbuf, 0, sizeof cbuf);
        m.msg_control = cbuf;
        m.msg_controllen = sizeof cbuf;
        cm = CMSG_FIRSTHDR(&m);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(cm), &fd, sizeof(int));
    }
    while (sendmsg(sock, &m, MSG_NOSIGNAL) < 0) {
        if (errno != EINTR)
            return -1;
    }
    return 0;
}

/* Receives one message into h and buf (DMR_MAX_PAYLOAD bytes). *fd gets a passed fd or -1.
 * Returns 0, or -1 on EOF/error/malformed message. */
static inline int dmr_recv(int sock, struct dmr_msg *h, void *buf, int *fd)
{
    struct iovec iov[2];
    struct msghdr m;
    char cbuf[CMSG_SPACE(sizeof(int))];
    struct cmsghdr *cm;
    ssize_t n;

    *fd = -1;
    iov[0].iov_base = h;
    iov[0].iov_len = sizeof *h;
    iov[1].iov_base = buf;
    iov[1].iov_len = DMR_MAX_PAYLOAD;
    memset(&m, 0, sizeof m);
    m.msg_iov = iov;
    m.msg_iovlen = 2;
    m.msg_control = cbuf;
    m.msg_controllen = sizeof cbuf;
    do {
        n = recvmsg(sock, &m, MSG_CMSG_CLOEXEC);
    } while (n < 0 && errno == EINTR);
    if (n <= 0)
        return -1;
    for (cm = CMSG_FIRSTHDR(&m); cm; cm = CMSG_NXTHDR(&m, cm)) {
        if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS)
            memcpy(fd, CMSG_DATA(cm), sizeof(int));
    }
    if ((size_t)n < sizeof *h || h->len > DMR_MAX_PAYLOAD || (size_t)n != sizeof *h + h->len
        || (m.msg_flags & (MSG_TRUNC | MSG_CTRUNC))) {
        if (*fd >= 0)
            close(*fd);
        *fd = -1;
        return -1;
    }
    return 0;
}

#endif
