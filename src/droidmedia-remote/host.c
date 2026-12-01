/* droidmedia-host: serves the Android camera through droidmedia (64-bit, via libhybris) to
 * droidmedia-remote clients in the 32-bit MeeGo container. The vendor ships no 32-bit gralloc
 * mapper, so droidmedia cannot run in the container itself.
 *
 * usage: droidmedia-host SOCKET-PATH */
#define _GNU_SOURCE
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/un.h>

#include "droidmedia.h"
#include "droidmediacamera.h"
#include "droidmediaconstants.h"
#include "protocol.h"

#define RING_SLOTS 4
#define HYBRIS_DIR "/usr/lib/aarch64-linux-gnu"

struct conn {
    int sock;
    pthread_mutex_t send_lock;
    DroidMediaCamera *cam;
    pthread_mutex_t ring_lock;
    char *ring;
    size_t slot_size;
    int32_t gen;
    int busy[RING_SLOTS];
    unsigned dropped;
};

static int send_ev(struct conn *c, uint32_t op, int32_t a, int32_t b, int32_t cc,
                   const void *payload, uint32_t len, int fd)
{
    pthread_mutex_lock(&c->send_lock);
    int r = dmr_send(c->sock, op, a, b, cc, payload, len, fd);
    pthread_mutex_unlock(&c->send_lock);
    return r;
}

/* Images go through a memfd of their own: they can be several MB. */
static void send_blob(struct conn *c, uint32_t op, DroidMediaData *mem)
{
    if (!mem || !mem->data || mem->size <= 0)
        return;
    int fd = memfd_create("droidmedia-image", MFD_CLOEXEC);
    if (fd < 0)
        return;
    const char *p = mem->data;
    size_t left = mem->size;
    if (ftruncate(fd, left) == 0) {
        while (left) {
            ssize_t n = write(fd, p, left);
            if (n <= 0)
                break;
            p += n;
            left -= n;
        }
        if (!left)
            send_ev(c, op, 0, 0, 0, NULL, 0, fd);
    }
    close(fd);
}

static void shutter_cb(void *d) { send_ev(d, DMR_EV_SHUTTER, 0, 0, 0, NULL, 0, -1); }
static void focus_cb(void *d, int arg) { send_ev(d, DMR_EV_FOCUS, arg, 0, 0, NULL, 0, -1); }
static void focus_move_cb(void *d, int arg) { send_ev(d, DMR_EV_FOCUS_MOVE, arg, 0, 0, NULL, 0, -1); }
static void error_cb(void *d, int arg) { send_ev(d, DMR_EV_ERROR, arg, 0, 0, NULL, 0, -1); }
static void zoom_cb(void *d, int v, int arg) { send_ev(d, DMR_EV_ZOOM, v, arg, 0, NULL, 0, -1); }
static void raw_image_cb(void *d, DroidMediaData *m) { send_blob(d, DMR_EV_RAW_IMAGE, m); }
static void compressed_image_cb(void *d, DroidMediaData *m) { send_blob(d, DMR_EV_COMPRESSED_IMAGE, m); }
static void postview_frame_cb(void *d, DroidMediaData *m) { send_blob(d, DMR_EV_POSTVIEW_FRAME, m); }
static void raw_image_notify_cb(void *d) { send_ev(d, DMR_EV_RAW_IMAGE_NOTIFY, 0, 0, 0, NULL, 0, -1); }

static void preview_metadata_cb(void *d, const DroidMediaCameraFace *faces, size_t n)
{
    size_t max = DMR_MAX_PAYLOAD / sizeof *faces;
    if (n > max)
        n = max;
    send_ev(d, DMR_EV_PREVIEW_METADATA, n, 0, 0, faces, n * sizeof *faces, -1);
}

static void video_frame_cb(void *d, DroidMediaCameraRecordingData *data)
{
    struct conn *c = d;
    droid_media_camera_release_recording_frame(c->cam, data);   /* recording not served yet */
}

static void ring_free_locked(struct conn *c)
{
    if (c->ring)
        munmap(c->ring, RING_SLOTS * c->slot_size);
    c->ring = NULL;
    c->slot_size = 0;
}

/* Called on a binder thread with an NV21 copy of the frame. A frame with no free slot is
 * dropped: the client is still busy with older ones. */
static void preview_frame_cb(void *d, DroidMediaData *mem)
{
    struct conn *c = d;
    if (!mem || !mem->data || mem->size <= 0)
        return;
    size_t size = mem->size;

    pthread_mutex_lock(&c->ring_lock);
    if (!c->ring || size > c->slot_size) {
        ring_free_locked(c);
        size_t slot = (size + 4095) & ~(size_t)4095;
        int fd = memfd_create("droidmedia-preview", MFD_CLOEXEC);
        if (fd < 0 || ftruncate(fd, RING_SLOTS * slot) != 0) {
            if (fd >= 0)
                close(fd);
            pthread_mutex_unlock(&c->ring_lock);
            return;
        }
        char *ring = mmap(NULL, RING_SLOTS * slot, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (ring == MAP_FAILED) {
            close(fd);
            pthread_mutex_unlock(&c->ring_lock);
            return;
        }
        c->ring = ring;
        c->slot_size = slot;
        c->gen++;
        memset(c->busy, 0, sizeof c->busy);
        send_ev(c, DMR_EV_PREVIEW_RING, c->gen, RING_SLOTS, slot, NULL, 0, fd);
        close(fd);
    }
    int s;
    for (s = 0; s < RING_SLOTS && c->busy[s]; s++)
        ;
    if (s == RING_SLOTS) {
        c->dropped++;
        pthread_mutex_unlock(&c->ring_lock);
        return;
    }
    c->busy[s] = 1;
    memcpy(c->ring + s * c->slot_size, mem->data, size);
    int32_t gen = c->gen;
    pthread_mutex_unlock(&c->ring_lock);
    send_ev(c, DMR_EV_PREVIEW_FRAME, gen, s, size, NULL, 0, -1);
}

/* The preview BufferQueue lives in this process; hand every buffer straight back. */
static bool queue_buffer_created(void *d, DroidMediaBuffer *b) { (void)d; (void)b; return true; }
static bool queue_frame_available(void *d, DroidMediaBuffer *b)
{
    (void)d;
    droid_media_buffer_release(b, NULL, NULL);
    return true;
}
static void queue_buffers_released(void *d) { (void)d; }

static void camera_close(struct conn *c)
{
    if (!c->cam)
        return;
    if (droid_media_camera_is_preview_enabled(c->cam))
        droid_media_camera_stop_preview(c->cam);
    droid_media_camera_disconnect(c->cam);
    c->cam = NULL;
    pthread_mutex_lock(&c->ring_lock);
    ring_free_locked(c);
    pthread_mutex_unlock(&c->ring_lock);
    if (c->dropped)
        fprintf(stderr, "droidmedia-host: %u preview frames dropped\n", c->dropped);
    c->dropped = 0;
}

static bool camera_open(struct conn *c, int n)
{
    if (c->cam)
        return false;
    c->cam = droid_media_camera_connect(n);
    if (!c->cam)
        return false;
    DroidMediaCameraCallbacks cb = {
        shutter_cb, focus_cb, focus_move_cb, error_cb, zoom_cb, raw_image_cb,
        compressed_image_cb, postview_frame_cb, raw_image_notify_cb, preview_frame_cb,
        preview_metadata_cb, video_frame_cb,
    };
    droid_media_camera_set_callbacks(c->cam, &cb, c);
    DroidMediaBufferQueue *queue = droid_media_camera_get_buffer_queue(c->cam);
    if (queue) {
        DroidMediaBufferQueueCallbacks qcb = {
            queue_buffer_created, queue_frame_available, queue_buffers_released,
        };
        droid_media_buffer_queue_set_callbacks(queue, &qcb, c);
    }
    return true;
}

static void *serve(void *arg)
{
    struct conn *c = arg;
    struct dmr_msg h;
    char *buf = malloc(DMR_MAX_PAYLOAD + 1);
    int fd;

    while (buf && dmr_recv(c->sock, &h, buf, &fd) == 0) {
        if (fd >= 0)
            close(fd);
        int32_t ra = 0, rb = 0, rc = 0;
        const void *payload = NULL;
        uint32_t len = 0;
        char *params = NULL;
        DroidMediaCameraConstants k;

        switch (h.op) {
        case DMR_FRAME_DONE:
            pthread_mutex_lock(&c->ring_lock);
            if (h.a == c->gen && h.b >= 0 && h.b < RING_SLOTS)
                c->busy[h.b] = 0;
            pthread_mutex_unlock(&c->ring_lock);
            continue;
        case DMR_GET_NUMBER_OF_CAMERAS:
            ra = droid_media_camera_get_number_of_cameras();
            break;
        case DMR_GET_INFO: {
            DroidMediaCameraInfo info;
            ra = droid_media_camera_get_info(&info, h.a);
            if (ra) {
                rb = info.facing;
                rc = info.orientation;
            }
            break;
        }
        case DMR_CAMERA_CONSTANTS:
            droid_media_camera_constants_init(&k);
            payload = &k;
            len = sizeof k;
            break;
        case DMR_CONNECT:
            ra = camera_open(c, h.a);
            break;
        case DMR_DISCONNECT:
            camera_close(c);
            ra = 1;
            break;
        default:
            if (!c->cam)
                break;      /* camera calls without a camera fail with a=0 */
            switch (h.op) {
            case DMR_LOCK: ra = droid_media_camera_lock(c->cam); break;
            case DMR_UNLOCK: ra = droid_media_camera_unlock(c->cam); break;
            case DMR_START_PREVIEW: ra = droid_media_camera_start_preview(c->cam); break;
            case DMR_STOP_PREVIEW: droid_media_camera_stop_preview(c->cam); ra = 1; break;
            case DMR_IS_PREVIEW_ENABLED: ra = droid_media_camera_is_preview_enabled(c->cam); break;
            case DMR_START_AUTO_FOCUS: ra = droid_media_camera_start_auto_focus(c->cam); break;
            case DMR_CANCEL_AUTO_FOCUS: ra = droid_media_camera_cancel_auto_focus(c->cam); break;
            case DMR_SEND_COMMAND:
                ra = droid_media_camera_send_command(c->cam, h.a, h.b, h.c);
                break;
            case DMR_SET_PREVIEW_CALLBACK_FLAGS:
                droid_media_camera_set_preview_callback_flags(c->cam, h.a);
                ra = 1;
                break;
            case DMR_SET_PARAMETERS:
                buf[h.len] = 0;
                ra = droid_media_camera_set_parameters(c->cam, buf);
                break;
            case DMR_GET_PARAMETERS:
                params = droid_media_camera_get_parameters(c->cam);
                if (params && strlen(params) < DMR_MAX_PAYLOAD) {
                    ra = 1;
                    payload = params;
                    len = strlen(params) + 1;
                }
                break;
            case DMR_TAKE_PICTURE: ra = droid_media_camera_take_picture(c->cam, h.a); break;
            case DMR_ENABLE_FACE_DETECTION:
                ra = droid_media_camera_enable_face_detection(c->cam, h.a, h.b);
                break;
            case DMR_IS_RECORDING_ENABLED:
                ra = droid_media_camera_is_recording_enabled(c->cam);
                break;
            case DMR_START_RECORDING:   /* not served yet: frames come from the preview */
            case DMR_STOP_RECORDING:
            default:
                break;
            }
        }
        send_ev(c, h.op | DMR_REPLY, ra, rb, rc, payload, len, -1);
        free(params);
    }

    /* client went away (or crashed): never leave the camera open */
    camera_close(c);
    close(c->sock);
    free(buf);
    free(c);
    return NULL;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s SOCKET-PATH\n", argv[0]);
        return 2;
    }
    /* libhybris' linker uses static TLS, so it has to be loaded at startup. */
    if (!getenv("DMR_PRELOADED")) {
        setenv("DMR_PRELOADED", "1", 1);
        setenv("LD_PRELOAD", HYBRIS_DIR "/libhybris-common.so.1:" HYBRIS_DIR "/libhybris/linker/q.so", 1);
        execv("/proc/self/exe", argv);
        perror("droidmedia-host: re-exec");
        return 1;
    }
    unsetenv("LD_PRELOAD");
    signal(SIGPIPE, SIG_IGN);

    if (!droid_media_init()) {
        fprintf(stderr, "droidmedia-host: droid_media_init failed\n");
        return 1;
    }
    int srv = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    if (strlen(argv[1]) >= sizeof sa.sun_path) {
        fprintf(stderr, "droidmedia-host: socket path too long\n");
        return 1;
    }
    strcpy(sa.sun_path, argv[1]);
    unlink(argv[1]);
    if (srv < 0 || bind(srv, (struct sockaddr *)&sa, sizeof sa) < 0 || listen(srv, 8) < 0) {
        perror("droidmedia-host: socket");
        return 1;
    }
    chmod(argv[1], 0600);
    fprintf(stderr, "droidmedia-host: %d cameras, listening on %s\n",
            droid_media_camera_get_number_of_cameras(), argv[1]);

    for (;;) {
        int s = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
        if (s < 0) {
            if (errno == EINTR)
                continue;
            perror("droidmedia-host: accept");
            return 1;
        }
        struct conn *c = calloc(1, sizeof *c);
        pthread_t t;
        c->sock = s;
        pthread_mutex_init(&c->send_lock, NULL);
        pthread_mutex_init(&c->ring_lock, NULL);
        if (pthread_create(&t, NULL, serve, c) != 0) {
            close(s);
            free(c);
            continue;
        }
        pthread_detach(t);
    }
}
