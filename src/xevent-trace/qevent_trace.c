/*
 * LD_PRELOAD shim that logs the input-related Qt 4 events a MeeGo app
 * delivers (mouse, graphics-scene mouse, touch, gesture), with the receiver's
 * class and whether it was accepted. Wraps QCoreApplication::notifyInternal,
 * which QtGui reaches through the PLT. Writes to $QEVENT_TRACE_LOG
 * (default /tmp/qevent-trace.<pid>.log).
 *
 * Build: cc -shared -fPIC -O2 -o libqeventtrace.so qevent_trace.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

/* Qt 4 ABI: QEvent { vptr; QEventPrivate *d; ushort t; ushort flags; } where
 * flags bit 2 is m_accept (after posted, spont); QMetaObject { superdata; stringdata; ... } with the
 * class name first in stringdata; metaObject() is the first virtual. */
struct qevent { void *vptr, *d; unsigned short t, flags; };
struct qmetaobject { const void *super; const char *stringdata; };

static FILE *out;

/* QList<T*> as QListData::Data: ref, alloc, begin, end, flags, array[]. */
struct qlistdata { int ref, alloc, begin, end; unsigned flags; void *array[1]; };

/* "gestures: type/state ..." for QGestureEvent (Gesture, GestureOverride). */
static void gesture_list(struct qevent *ev, char *buf, size_t n)
{
    static void (*gestures)(struct qlistdata **, void *);
    static int (*gtype)(void *), (*gstate)(void *);
    struct qlistdata *l = NULL;
    size_t used = 0;
    int i;

    buf[0] = 0;
    if (!gestures) {
        gestures = dlsym(RTLD_DEFAULT, "_ZNK13QGestureEvent8gesturesEv");
        gtype = dlsym(RTLD_DEFAULT, "_ZNK8QGesture11gestureTypeEv");
        gstate = dlsym(RTLD_DEFAULT, "_ZNK8QGesture5stateEv");
        if (!gestures || !gtype || !gstate)
            return;
    }
    /* Returned by value; the extra reference leaks, fine for a trace. */
    gestures(&l, ev);
    for (i = l->begin; l && i < l->end && used + 16 < n; i++)
        used += snprintf(buf + used, n - used, " %#x/%d", gtype(l->array[i]),
                         gstate(l->array[i]));
}

static const char *class_of(void *obj)
{
    const struct qmetaobject *(*mo)(void *);

    if (!obj)
        return "-";
    mo = (const struct qmetaobject *(*)(void *))(*(void ***)obj)[0];
    return mo(obj)->stringdata;
}

static int interesting(int t)
{
    return (t >= 2 && t <= 5) ||        /* mouse press/release/dblclick/move */
           (t >= 155 && t <= 158) ||    /* GraphicsSceneMouse* */
           t == 186 || t == 187 ||      /* GrabMouse, UngrabMouse */
           (t >= 194 && t <= 196) ||    /* TouchBegin/Update/End */
           t == 198 || t == 202;        /* Gesture, GestureOverride */
}

/* A (non-static) member function: the application is the first argument. */
int _ZN16QCoreApplication14notifyInternalEP7QObjectP6QEvent(void *app,
                                                            void *receiver,
                                                            struct qevent *ev)
{
    static int (*real)(void *, void *, struct qevent *);
    struct timespec ts;
    const char *cls;
    int t, r;

    if (!real)
        real = dlsym(RTLD_NEXT,
                     "_ZN16QCoreApplication14notifyInternalEP7QObjectP6QEvent");
    t = ev ? ev->t : 0;
    if (!interesting(t))
        return real(app, receiver, ev);
    /* The receiver may be gone once the event is delivered. */
    cls = class_of(receiver);
    r = real(app, receiver, ev);
    if (!out) {
        char path[128];
        const char *p = getenv("QEVENT_TRACE_LOG");

        if (!p) {
            snprintf(path, sizeof(path), "/tmp/qevent-trace.%d.log", getpid());
            p = path;
        }
        out = fopen(p, "a");
        if (!out)
            return r;
        setvbuf(out, NULL, _IOLBF, 0);
    }
    clock_gettime(CLOCK_REALTIME, &ts);
    {
        char g[128] = "";

        if (t == 198 || t == 202)
            gesture_list(ev, g, sizeof(g));
        fprintf(out, "%ld.%03ld t=%d %s ret=%d acc=%d%s\n", (long)ts.tv_sec,
                ts.tv_nsec / 1000000, t, cls, r, (ev->flags >> 2) & 1, g);
    }
    return r;
}
