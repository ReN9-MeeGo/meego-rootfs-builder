/* libdroidmedia-remote: the droidmedia camera API for 32-bit processes in the MeeGo
 * container, forwarded to droidmedia-host on the UT host (see protocol.h).
 *
 * Callbacks run on one dispatcher thread per camera, in the order the host sent them, so a
 * callback may call back into this API. Buffer-queue functions are stubs: frames arrive
 * through preview_frame_cb (enable it with droid_media_camera_set_preview_callback_flags). */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/un.h>

#include "droidmedia.h"
#include "droidmediacamera.h"
#include "droidmediaconstants.h"
#include "protocol.h"

#define EXPORT __attribute__((visibility("default")))

struct event {
    struct dmr_msg h;
    int fd;
    char *payload;
    struct event *next;
};

struct _DroidMediaCamera {
    int sock;
    pthread_t reader, dispatcher;
    pthread_mutex_t call_lock;      /* one request in flight */
    pthread_mutex_t send_lock;
    pthread_mutex_t lock;           /* reply slot, event queue, closed */
    pthread_cond_t cond;
    int closed;
    int have_reply;
    struct dmr_msg reply;
    char *reply_payload;
    struct event *head, *tail;
    DroidMediaCameraCallbacks cb;
    void *cb_data;
    char *ring;
    size_t ring_size, slot_size;
    int32_t gen;
};
typedef struct _DroidMediaCamera Remote;

static pthread_mutex_t control_lock = PTHREAD_MUTEX_INITIALIZER;
static Remote *control;

static void *reader_main(void *arg)
{
    Remote *r = arg;
    char *buf = malloc(DMR_MAX_PAYLOAD);
    struct dmr_msg h;
    int fd;

    while (buf && dmr_recv(r->sock, &h, buf, &fd) == 0) {
        char *payload = NULL;
        if (h.len) {
            payload = malloc(h.len);
            if (payload)
                memcpy(payload, buf, h.len);
        }
        pthread_mutex_lock(&r->lock);
        if (h.op & DMR_REPLY) {
            if (fd >= 0)
                close(fd);
            free(r->reply_payload);
            r->reply = h;
            r->reply_payload = payload;
            r->have_reply = 1;
        } else {
            struct event *e = calloc(1, sizeof *e);
            if (e) {
                e->h = h;
                e->fd = fd;
                e->payload = payload;
                if (r->tail)
                    r->tail->next = e;
                else
                    r->head = e;
                r->tail = e;
            } else {
                if (fd >= 0)
                    close(fd);
                free(payload);
            }
        }
        pthread_cond_broadcast(&r->cond);
        pthread_mutex_unlock(&r->lock);
    }
    pthread_mutex_lock(&r->lock);
    r->closed = 1;
    pthread_cond_broadcast(&r->cond);
    pthread_mutex_unlock(&r->lock);
    free(buf);
    return NULL;
}

static void send_locked(Remote *r, uint32_t op, int32_t a, int32_t b)
{
    pthread_mutex_lock(&r->send_lock);
    dmr_send(r->sock, op, a, b, 0, NULL, 0, -1);
    pthread_mutex_unlock(&r->send_lock);
}

/* Calls cb with a mapping of fd (an image), then drops it. */
static void deliver_blob(int fd, void (*cb)(void *, DroidMediaData *), void *data)
{
    struct stat st;
    if (fd < 0)
        return;
    if (cb && fstat(fd, &st) == 0 && st.st_size > 0) {
        void *p = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0);
        if (p != MAP_FAILED) {
            DroidMediaData mem;
            mem.data = p;
            mem.size = st.st_size;
            cb(data, &mem);
            munmap(p, st.st_size);
        }
    }
    close(fd);
}

static void dispatch(Remote *r, struct event *e)
{
    DroidMediaCameraCallbacks *cb = &r->cb;
    void *d = r->cb_data;

    switch (e->h.op) {
    case DMR_EV_SHUTTER: if (cb->shutter_cb) cb->shutter_cb(d); break;
    case DMR_EV_FOCUS: if (cb->focus_cb) cb->focus_cb(d, e->h.a); break;
    case DMR_EV_FOCUS_MOVE: if (cb->focus_move_cb) cb->focus_move_cb(d, e->h.a); break;
    case DMR_EV_ERROR: if (cb->error_cb) cb->error_cb(d, e->h.a); break;
    case DMR_EV_ZOOM: if (cb->zoom_cb) cb->zoom_cb(d, e->h.a, e->h.b); break;
    case DMR_EV_RAW_IMAGE_NOTIFY: if (cb->raw_image_notify_cb) cb->raw_image_notify_cb(d); break;
    case DMR_EV_RAW_IMAGE: deliver_blob(e->fd, cb->raw_image_cb, d); e->fd = -1; break;
    case DMR_EV_COMPRESSED_IMAGE: deliver_blob(e->fd, cb->compressed_image_cb, d); e->fd = -1; break;
    case DMR_EV_POSTVIEW_FRAME: deliver_blob(e->fd, cb->postview_frame_cb, d); e->fd = -1; break;
    case DMR_EV_PREVIEW_METADATA:
        if (cb->preview_metadata_cb)
            cb->preview_metadata_cb(d, (const DroidMediaCameraFace *)e->payload,
                                    e->h.len / sizeof(DroidMediaCameraFace));
        break;
    case DMR_EV_PREVIEW_RING:
        /* every frame of the old ring was dispatched before this event */
        if (r->ring)
            munmap(r->ring, r->ring_size);
        r->ring = NULL;
        if (e->fd >= 0 && e->h.b > 0 && e->h.c > 0) {
            size_t size = (size_t)e->h.b * e->h.c;
            void *p = mmap(NULL, size, PROT_READ, MAP_SHARED, e->fd, 0);
            if (p != MAP_FAILED) {
                r->ring = p;
                r->ring_size = size;
                r->slot_size = e->h.c;
                r->gen = e->h.a;
            }
        }
        break;
    case DMR_EV_PREVIEW_FRAME:
        if (r->ring && e->h.a == r->gen && e->h.b >= 0
            && (size_t)(e->h.b + 1) * r->slot_size <= r->ring_size
            && e->h.c > 0 && (size_t)e->h.c <= r->slot_size && cb->preview_frame_cb) {
            DroidMediaData mem;
            mem.data = r->ring + e->h.b * r->slot_size;
            mem.size = e->h.c;
            cb->preview_frame_cb(d, &mem);
        }
        send_locked(r, DMR_FRAME_DONE, e->h.a, e->h.b);
        break;
    }
}

static void *dispatcher_main(void *arg)
{
    Remote *r = arg;
    for (;;) {
        pthread_mutex_lock(&r->lock);
        while (!r->head && !r->closed)
            pthread_cond_wait(&r->cond, &r->lock);
        struct event *e = r->head;
        if (!e) {
            pthread_mutex_unlock(&r->lock);
            break;
        }
        r->head = e->next;
        if (!r->head)
            r->tail = NULL;
        pthread_mutex_unlock(&r->lock);
        dispatch(r, e);
        if (e->fd >= 0)
            close(e->fd);
        free(e->payload);
        free(e);
    }
    return NULL;
}

static Remote *remote_open(void)
{
    const char *path = getenv(DMR_SOCKET_ENV);
    struct sockaddr_un sa;
    Remote *r;

    if (!path || !*path)
        path = DMR_SOCKET_DEFAULT;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof sa.sun_path)
        return NULL;
    strcpy(sa.sun_path, path);
    int s = socket(AF_UNIX, SOCK_SEQPACKET, 0);
    if (s < 0)
        return NULL;
    if (connect(s, (struct sockaddr *)&sa, sizeof sa) < 0) {
        fprintf(stderr, "droidmedia-remote: cannot connect to %s: %m\n", path);
        close(s);
        return NULL;
    }
    r = calloc(1, sizeof *r);
    if (!r) {
        close(s);
        return NULL;
    }
    r->sock = s;
    pthread_mutex_init(&r->call_lock, NULL);
    pthread_mutex_init(&r->send_lock, NULL);
    pthread_mutex_init(&r->lock, NULL);
    pthread_cond_init(&r->cond, NULL);
    if (pthread_create(&r->reader, NULL, reader_main, r) != 0) {
        close(s);
        free(r);
        return NULL;
    }
    if (pthread_create(&r->dispatcher, NULL, dispatcher_main, r) != 0) {
        shutdown(s, SHUT_RDWR);
        pthread_join(r->reader, NULL);
        close(s);
        free(r);
        return NULL;
    }
    return r;
}

/* Must not be called from a callback of r (the dispatcher would join itself). */
static void remote_close(Remote *r)
{
    if (!r)
        return;
    shutdown(r->sock, SHUT_RDWR);
    pthread_join(r->reader, NULL);
    pthread_join(r->dispatcher, NULL);
    close(r->sock);
    if (r->ring)
        munmap(r->ring, r->ring_size);
    free(r->reply_payload);
    free(r);
}

/* One request/reply. *out gets the reply payload (malloc'd, caller frees) if out != NULL.
 * Returns the reply's a, or 0 if the host is gone. */
static int32_t call(Remote *r, uint32_t op, int32_t a, int32_t b, int32_t c,
                    const void *payload, uint32_t len, struct dmr_msg *reply, char **out)
{
    int32_t ret = 0;
    if (out)
        *out = NULL;
    if (!r)
        return 0;
    pthread_mutex_lock(&r->call_lock);
    pthread_mutex_lock(&r->send_lock);
    int sent = dmr_send(r->sock, op, a, b, c, payload, len, -1);
    pthread_mutex_unlock(&r->send_lock);
    if (sent == 0) {
        pthread_mutex_lock(&r->lock);
        while (!r->have_reply && !r->closed)
            pthread_cond_wait(&r->cond, &r->lock);
        if (r->have_reply) {
            r->have_reply = 0;
            if (r->reply.op == (op | DMR_REPLY)) {
                ret = r->reply.a;
                if (reply)
                    *reply = r->reply;
                if (out) {
                    *out = r->reply_payload;
                    r->reply_payload = NULL;
                }
            }
        }
        pthread_mutex_unlock(&r->lock);
    }
    pthread_mutex_unlock(&r->call_lock);
    return ret;
}

static Remote *control_remote(void)
{
    pthread_mutex_lock(&control_lock);
    if (control && control->closed) {
        remote_close(control);
        control = NULL;
    }
    if (!control)
        control = remote_open();
    Remote *r = control;
    pthread_mutex_unlock(&control_lock);
    return r;
}

EXPORT bool droid_media_init()
{
    return control_remote() != NULL;
}

EXPORT void droid_media_deinit()
{
    pthread_mutex_lock(&control_lock);
    remote_close(control);
    control = NULL;
    pthread_mutex_unlock(&control_lock);
}

EXPORT int droid_media_camera_get_number_of_cameras()
{
    return call(control_remote(), DMR_GET_NUMBER_OF_CAMERAS, 0, 0, 0, NULL, 0, NULL, NULL);
}

EXPORT bool droid_media_camera_get_info(DroidMediaCameraInfo *info, int camera_number)
{
    struct dmr_msg rep;
    if (!call(control_remote(), DMR_GET_INFO, camera_number, 0, 0, NULL, 0, &rep, NULL))
        return false;
    info->facing = rep.b;
    info->orientation = rep.c;
    return true;
}

EXPORT void droid_media_camera_constants_init(DroidMediaCameraConstants *c)
{
    char *k = NULL;
    struct dmr_msg rep;
    memset(c, 0, sizeof *c);
    call(control_remote(), DMR_CAMERA_CONSTANTS, 0, 0, 0, NULL, 0, &rep, &k);
    if (k && rep.len == sizeof *c)
        memcpy(c, k, sizeof *c);
    free(k);
}

EXPORT DroidMediaCamera *droid_media_camera_connect(int camera_number)
{
    Remote *r = remote_open();
    if (r && !call(r, DMR_CONNECT, camera_number, 0, 0, NULL, 0, NULL, NULL)) {
        remote_close(r);
        r = NULL;
    }
    return r;
}

EXPORT bool droid_media_camera_reconnect(DroidMediaCamera *camera)
{
    return camera && !camera->closed;
}

EXPORT void droid_media_camera_disconnect(DroidMediaCamera *camera)
{
    if (!camera)
        return;
    call(camera, DMR_DISCONNECT, 0, 0, 0, NULL, 0, NULL, NULL);
    remote_close(camera);
}

EXPORT void droid_media_camera_set_callbacks(DroidMediaCamera *camera,
                                             DroidMediaCameraCallbacks *cb, void *data)
{
    pthread_mutex_lock(&camera->lock);
    if (cb)
        camera->cb = *cb;
    else
        memset(&camera->cb, 0, sizeof camera->cb);
    camera->cb_data = data;
    pthread_mutex_unlock(&camera->lock);
}

#define SIMPLE(name, op) \
    EXPORT bool name(DroidMediaCamera *camera) { return call(camera, op, 0, 0, 0, NULL, 0, NULL, NULL); }
SIMPLE(droid_media_camera_lock, DMR_LOCK)
SIMPLE(droid_media_camera_unlock, DMR_UNLOCK)
SIMPLE(droid_media_camera_start_preview, DMR_START_PREVIEW)
SIMPLE(droid_media_camera_is_preview_enabled, DMR_IS_PREVIEW_ENABLED)
SIMPLE(droid_media_camera_start_auto_focus, DMR_START_AUTO_FOCUS)
SIMPLE(droid_media_camera_cancel_auto_focus, DMR_CANCEL_AUTO_FOCUS)
SIMPLE(droid_media_camera_start_recording, DMR_START_RECORDING)
SIMPLE(droid_media_camera_is_recording_enabled, DMR_IS_RECORDING_ENABLED)

EXPORT void droid_media_camera_stop_preview(DroidMediaCamera *camera)
{
    call(camera, DMR_STOP_PREVIEW, 0, 0, 0, NULL, 0, NULL, NULL);
}

EXPORT void droid_media_camera_stop_recording(DroidMediaCamera *camera)
{
    call(camera, DMR_STOP_RECORDING, 0, 0, 0, NULL, 0, NULL, NULL);
}

EXPORT bool droid_media_camera_send_command(DroidMediaCamera *camera, int32_t cmd,
                                            int32_t arg1, int32_t arg2)
{
    return call(camera, DMR_SEND_COMMAND, cmd, arg1, arg2, NULL, 0, NULL, NULL);
}

EXPORT void droid_media_camera_set_preview_callback_flags(DroidMediaCamera *camera, int flags)
{
    call(camera, DMR_SET_PREVIEW_CALLBACK_FLAGS, flags, 0, 0, NULL, 0, NULL, NULL);
}

EXPORT bool droid_media_camera_set_parameters(DroidMediaCamera *camera, const char *params)
{
    size_t len = strlen(params);
    if (len >= DMR_MAX_PAYLOAD)
        return false;
    return call(camera, DMR_SET_PARAMETERS, 0, 0, 0, params, len, NULL, NULL);
}

/* Returns a malloc'd string the caller frees, as droidmedia does. */
EXPORT char *droid_media_camera_get_parameters(DroidMediaCamera *camera)
{
    char *p = NULL;
    struct dmr_msg rep;
    if (!call(camera, DMR_GET_PARAMETERS, 0, 0, 0, NULL, 0, &rep, &p) || !p || !rep.len
        || p[rep.len - 1] != 0) {
        free(p);
        return NULL;
    }
    return p;
}

EXPORT bool droid_media_camera_take_picture(DroidMediaCamera *camera, int msgType)
{
    return call(camera, DMR_TAKE_PICTURE, msgType, 0, 0, NULL, 0, NULL, NULL);
}

EXPORT bool droid_media_camera_enable_face_detection(DroidMediaCamera *camera,
                                                     DroidMediaCameraFaceDetectionType type,
                                                     bool enable)
{
    return call(camera, DMR_ENABLE_FACE_DETECTION, type, enable, 0, NULL, 0, NULL, NULL);
}

EXPORT bool droid_media_camera_store_meta_data_in_buffers(DroidMediaCamera *camera, bool enabled)
{
    (void)camera; (void)enabled;
    return false;
}

/* No buffer queue across the process boundary: callers see a queue that never fires. */
EXPORT DroidMediaBufferQueue *droid_media_camera_get_buffer_queue(DroidMediaCamera *camera)
{
    (void)camera;
    return NULL;
}

EXPORT void droid_media_buffer_queue_set_callbacks(DroidMediaBufferQueue *queue,
                                                   DroidMediaBufferQueueCallbacks *cb, void *data)
{
    (void)queue; (void)cb; (void)data;
}

EXPORT void droid_media_buffer_get_info(DroidMediaBuffer *buffer, DroidMediaBufferInfo *info)
{
    (void)buffer;
    memset(info, 0, sizeof *info);
}

EXPORT bool droid_media_buffer_lock_ycbcr(DroidMediaBuffer *buffer, uint32_t flags,
                                          DroidMediaBufferYCbCr *ycbcr)
{
    (void)buffer; (void)flags; (void)ycbcr;
    return false;
}

EXPORT void droid_media_buffer_unlock(DroidMediaBuffer *buffer)
{
    (void)buffer;
}

EXPORT void droid_media_buffer_release(DroidMediaBuffer *buffer, EGLDisplay display,
                                       EGLSyncKHR fence)
{
    (void)buffer; (void)display; (void)fence;
}
