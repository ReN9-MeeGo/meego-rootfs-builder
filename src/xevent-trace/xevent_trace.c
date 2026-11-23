/*
 * LD_PRELOAD shim that logs the X events a client receives, to debug input
 * that never reaches MeeGo apps. Writes one line per event to
 * $XEVENT_TRACE_LOG (default /tmp/xevent-trace.<pid>.log).
 *
 * Build: cc -shared -fPIC -O2 -o libxeventtrace.so xevent_trace.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>

static FILE *out;

static int open_log(void)
{
    if (!out) {
        char path[128];
        const char *p = getenv("XEVENT_TRACE_LOG");

        if (!p) {
            snprintf(path, sizeof(path), "/tmp/xevent-trace.%d.log", getpid());
            p = path;
        }
        out = fopen(p, "a");
        if (!out)
            return 0;
        setvbuf(out, NULL, _IOLBF, 0);
    }
    return out != NULL;
}

static void trace(Display *dpy, XEvent *ev)
{
    struct timespec ts;

    if (!open_log())
        return;
    clock_gettime(CLOCK_REALTIME, &ts);
    if (ev->type == GenericEvent)
        fprintf(out, "%ld.%03ld generic ext=%d evtype=%d\n", (long)ts.tv_sec,
                ts.tv_nsec / 1000000, ev->xgeneric.extension, ev->xgeneric.evtype);
    else if (ev->type == ButtonPress || ev->type == ButtonRelease)
        fprintf(out, "%ld.%03ld %s win=0x%lx %d,%d\n", (long)ts.tv_sec,
                ts.tv_nsec / 1000000, ev->type == ButtonPress ? "press" : "release",
                ev->xbutton.window, ev->xbutton.x, ev->xbutton.y);
    else if (ev->type == KeyPress || ev->type == KeyRelease)
        fprintf(out, "%ld.%03ld %s keycode=%u state=0x%x win=0x%lx send=%d\n", (long)ts.tv_sec,
                ts.tv_nsec / 1000000, ev->type == KeyPress ? "keypress" : "keyrelease",
                ev->xkey.keycode, ev->xkey.state, ev->xkey.window, ev->xkey.send_event);
    else if (ev->type != Expose && ev->type != PropertyNotify)
        fprintf(out, "%ld.%03ld type=%d win=0x%lx\n", (long)ts.tv_sec,
                ts.tv_nsec / 1000000, ev->type, ev->xany.window);
    (void)dpy;
}

int XNextEvent(Display *dpy, XEvent *ev)
{
    static int (*real)(Display *, XEvent *);
    int r;

    if (!real)
        real = dlsym(RTLD_NEXT, "XNextEvent");
    r = real(dpy, ev);
    trace(dpy, ev);
    return r;
}

/* XInput2 structs as laid out by libXi (no XInput2 headers in the sysroot). */
typedef struct {
    int type; unsigned long serial; Bool send_event; Display *display;
    int extension, evtype; Time time; int deviceid, sourceid, detail;
    Window root, event, child;
    double root_x, root_y, event_x, event_y;
    int flags;
    struct { int mask_len; unsigned char *mask; } buttons;
    struct { int mask_len; unsigned char *mask; double *values; } valuators;
} XIDevEv;

typedef struct { int type, sourceid, number; Atom label;
                 double min, max, value; int resolution, mode; } XIValInfo;
typedef struct { int deviceid; char *name; int use, attachment; Bool enabled;
                 int num_classes; int **classes; } XIDevInfo;

static void atom_name(Display *dpy, Atom a, char *buf, size_t n)
{
    char *s = a ? XGetAtomName(dpy, a) : NULL;

    snprintf(buf, n, "%s", s ? s : "-");
    if (s)
        XFree(s);
}

Bool XGetEventData(Display *dpy, XGenericEventCookie *c)
{
    static Bool (*real)(Display *, XGenericEventCookie *);
    Bool r;
    XIDevEv *e;
    int i, k;

    if (!real)
        real = dlsym(RTLD_NEXT, "XGetEventData");
    r = real(dpy, c);
    if (!r || !c->data || c->evtype < 2 || c->evtype > 6 || !open_log())
        return r;
    e = c->data;
    fprintf(out, "  xi2 evtype=%d dev=%d src=%d detail=%d win=0x%lx ev=%.1f,%.1f root=%.1f,%.1f flags=0x%x val:",
            e->evtype, e->deviceid, e->sourceid, e->detail, e->event,
            e->event_x, e->event_y, e->root_x, e->root_y, e->flags);
    for (i = 0, k = 0; i < e->valuators.mask_len * 8; i++)
        if (e->valuators.mask[i >> 3] & (1 << (i & 7)))
            fprintf(out, " %d=%.1f", i, e->valuators.values[k++]);
    fputc('\n', out);
    return r;
}

void *XIQueryDevice(Display *dpy, int id, int *n)
{
    static void *(*real)(Display *, int, int *);
    XIDevInfo *d;
    int i, j;
    char name[64];

    if (!real)
        real = dlsym(RTLD_NEXT, "XIQueryDevice");
    d = real(dpy, id, n);
    if (!d || !open_log())
        return d;
    for (i = 0; i < *n; i++) {
        fprintf(out, "  device %d '%s' use=%d att=%d\n", d[i].deviceid,
                d[i].name, d[i].use, d[i].attachment);
        for (j = 0; j < d[i].num_classes; j++) {
            XIValInfo *v = (XIValInfo *)d[i].classes[j];

            if (v->type != 2)
                continue;
            atom_name(dpy, v->label, name, sizeof(name));
            fprintf(out, "    valuator %d '%s' %.0f..%.0f mode=%d\n",
                    v->number, name, v->min, v->max, v->mode);
        }
    }
    return d;
}
