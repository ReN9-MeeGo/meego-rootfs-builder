/*
 * LD_PRELOAD shim that makes Xwayland's touch look like the N9's mtdev
 * touchscreen to MeeGo.
 *
 * mcompositor: MeeGo's swipe extension reads touch positions from the XI2 events of the
 * master pointer. Without mtdev's "Abs MT Position" axes it takes valuators 0
 * and 1 ("Rel X/Y") as screen pixels, but Xwayland's touch device reports them
 * normalized to 0..65535, so every swipe looks far off screen. Rewrite them to
 * the event's root position, and make the master pointer always report them
 * as "Rel X/Y".
 *
 * Apps: Harmattan Qt builds QTouchEvents, which MeeGo's pan recognizer
 * (MPanRecognizerTouch on ARM) needs, from the master pointer's "Abs MT"
 * valuators, decides at startup whether the device has them, and takes
 * press/release from "Abs MT Tracking ID", which Xwayland lacks. Present the
 * master pointer as the N9 touchscreen and add the tracking ID (valuator 2)
 * to presses and motion, always slot 0; releases carry none. Qt also reads the touch-point
 * count from the device property "Max Contacts", which only mtdev set.
 *
 * Build: cc -shared -fPIC -O2 -o libxi2touchabs.so xi2_touch_abs.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>

/* XIDeviceEvent as laid out by libXi (no XInput2 headers in the sysroot). */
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
                 int num_classes; void **classes; } XIDevInfo;

#define XI_ButtonPress 4
#define XI_Motion 6
#define XIValuatorClass 2
#define VCP 2 /* Virtual core pointer */

#define XIPointerEmulated 0x10000
#define TRACKING_VAL 2

/* mcompositor gets the swipe-extension fixes; Qt in apps scales the touch
 * valuators by the device range itself, so they only get the tracking ID. */
static int active(void)
{
    static int on = -1;

    if (on < 0)
        on = !strcmp(program_invocation_short_name, "mcompositor");
    return on;
}

/*
 * The master pointer only carries valuators after a slave device has used it,
 * and the extension reads them once at startup. Make sure it always reports
 * "Rel X/Y" as valuators 0 and 1. libXi frees each device's classes array
 * with one Xfree, so the extended copy goes in a single allocation too.
 */
/*
 * Present the master pointer as the N9 touchscreen: valuators 0/1 "Abs MT
 * Position X/Y" in screen pixels and 2 "Abs MT Tracking ID". Qt only enables its multitouch path, and with it the QTouchEvents
 * MeeGo's pan recognizer needs, if it sees these axes at startup, when the
 * master pointer still has the mouse layout.
 */
static int atom_is(Display *dpy, Atom a, const char *name)
{
    return a && a == XInternAtom(dpy, name, True);
}

static void present_as_touchscreen(Display *dpy, XIDevInfo *d, int n)
{
    static const char *const labels[3] = {
        "Abs MT Position X", "Abs MT Position Y", "Abs MT Tracking ID",
    };
    int i, j, k;

    for (i = 0; i < n; i++) {
        XIDevInfo *dev = &d[i];
        void **cl;
        XIValInfo *v;

        if (dev->deviceid != VCP)
            continue;
        cl = malloc((dev->num_classes + 3) * sizeof(void *) + 3 * sizeof(XIValInfo));
        if (!cl)
            continue;
        /* Keep the button and other classes, replace the valuators. */
        for (j = 0, k = 0; j < dev->num_classes; j++)
            if (((XIValInfo *)dev->classes[j])->type != XIValuatorClass)
                cl[k++] = dev->classes[j];
        v = (XIValInfo *)(cl + dev->num_classes + 3);
        for (j = 0; j < 3; j++, v++) {
            memset(v, 0, sizeof(*v));
            v->type = XIValuatorClass;
            v->sourceid = VCP;
            v->number = j;
            v->label = XInternAtom(dpy, labels[j], False);
            v->min = j == TRACKING_VAL ? -1 : 0;
            v->max = j == 0 ? DisplayWidth(dpy, DefaultScreen(dpy)) - 1 :
                     j == 1 ? DisplayHeight(dpy, DefaultScreen(dpy)) - 1 : 65535;
            v->mode = 1; /* Absolute */
            cl[k++] = v;
        }
        dev->num_classes = k;
        dev->classes = cl;
    }
}

void *XIQueryDevice(Display *dpy, int id, int *n)
{
    static void *(*real)(Display *, int, int *);
    XIDevInfo *d;
    int i, j, has[2] = {0, 0};

    if (!real)
        real = dlsym(RTLD_NEXT, "XIQueryDevice");
    d = real(dpy, id, n);
    if (d && !active())
        present_as_touchscreen(dpy, d, *n);
    for (i = 0; d && active() && i < *n; i++) {
        XIDevInfo *dev = &d[i];
        void **cl;
        XIValInfo *v;
        int add;

        if (dev->deviceid != VCP)
            continue;
        for (j = 0; j < dev->num_classes; j++) {
            XIValInfo *c = dev->classes[j];

            /* After a touch, the master pointer takes the touch device's
             * "Abs MT Position" labels, which send the extension down the
             * mtdev path that needs an "Abs MT Tracking ID" axis Xwayland
             * lacks. Relabel, so pressed state comes from the event type. */
            if (c->type == XIValuatorClass && c->number < 2) {
                has[c->number] = 1;
                c->label = XInternAtom(dpy, c->number ? "Rel Y" : "Rel X", False);
            }
        }
        add = !has[0] + !has[1];
        if (!add)
            continue;
        cl = malloc((dev->num_classes + add) * sizeof(void *) +
                    add * sizeof(XIValInfo));
        if (!cl)
            continue;
        /* Keep the old class data alive: it shares the old allocation, which
         * leaks; XIQueryDevice on the master pointer is rare. */
        memcpy(cl, dev->classes, dev->num_classes * sizeof(void *));
        v = (XIValInfo *)(cl + dev->num_classes + add);
        for (j = 0; j < 2; j++) {
            if (has[j])
                continue;
            memset(v, 0, sizeof(*v));
            v->type = XIValuatorClass;
            v->sourceid = VCP;
            v->number = j;
            v->label = XInternAtom(dpy, j ? "Rel Y" : "Rel X", False);
            v->min = v->max = -1;
            cl[dev->num_classes++] = v++;
        }
        dev->classes = cl;
    }
    return d;
}

/* Qt reads "Max Contacts" (INTEGER, format 8) from the master pointer's source
 * device; without it, multitouch stays off. Xwayland gives one touch point. */
int XIGetProperty(Display *dpy, int dev, Atom prop, long off, long len, Bool del,
                  Atom type, Atom *type_ret, int *format_ret,
                  unsigned long *n_ret, unsigned long *after_ret,
                  unsigned char **data)
{
    static int (*real)(Display *, int, Atom, long, long, Bool, Atom, Atom *,
                       int *, unsigned long *, unsigned long *, unsigned char **);
    int r;

    if (!real)
        real = dlsym(RTLD_NEXT, "XIGetProperty");
    r = real(dpy, dev, prop, off, len, del, type, type_ret, format_ret, n_ret,
             after_ret, data);
    if (active() || !atom_is(dpy, prop, "Max Contacts") ||
        (r == Success && *n_ret > 0))
        return r;
    if (r == Success && *data)
        XFree(*data);
    *data = malloc(1);
    if (!*data)
        return BadAlloc;
    (*data)[0] = 1;
    *type_ret = XA_INTEGER;
    *format_ret = 8;
    *n_ret = 1;
    *after_ret = 0;
    return Success;
}

Bool XGetEventData(Display *dpy, XGenericEventCookie *c)
{
    static Bool (*real)(Display *, XGenericEventCookie *);
    static int xi_opcode = -1;
    XIDevEv *e;
    int k;

    if (!real)
        real = dlsym(RTLD_NEXT, "XGetEventData");
    if (!real(dpy, c))
        return False;
    if (xi_opcode == -1) {
        int ev, err;

        if (!XQueryExtension(dpy, "XInputExtension", &xi_opcode, &ev, &err))
            xi_opcode = 0;
    }
    e = c->data;
    if (!active()) {
        /* Touch-emulated pointer events carry valuators 0 and 1 only; append
         * the tracking ID. Event data stays valid until XFreeEventData and Qt
         * peeks ahead while compressing motion, so use a small ring. */
        static unsigned char masks[16][1];
        static double vals[16][3];
        static int ring;

        /* Releases carry no tracking ID: the touch point is gone. */
        if (e && c->extension == xi_opcode && (c->evtype == XI_ButtonPress ||
            c->evtype == XI_Motion) && e->deviceid == VCP &&
            (e->flags & XIPointerEmulated) && e->valuators.mask_len >= 1 &&
            e->valuators.mask[0] == 3) {
            for (k = 1; k < e->valuators.mask_len; k++)
                if (e->valuators.mask[k])
                    return True;
            ring = (ring + 1) % 16;
            masks[ring][0] = 3 | 1 << TRACKING_VAL;
            /* Qt takes the positions as pixels, like the N9 driver sent. */
            vals[ring][0] = e->root_x;
            vals[ring][1] = e->root_y;
            /* Qt indexes its touch points by the ID, so it must be a valid
             * slot (-1 crashes): always 0. */
            vals[ring][2] = 0;
            e->valuators.mask_len = 1;
            e->valuators.mask = masks[ring];
            e->valuators.values = vals[ring];
        }
        return True;
    }
    if (!e || c->extension != xi_opcode || c->evtype < XI_ButtonPress ||
        c->evtype > XI_Motion || e->deviceid != VCP ||
        e->valuators.mask_len < 1)
        return True;
    /* values[] is packed: one entry per set mask bit, in bit order. */
    k = 0;
    if (e->valuators.mask[0] & 1)
        e->valuators.values[k++] = e->root_x;
    if (e->valuators.mask[0] & 2)
        e->valuators.values[k] = e->root_y;
    return True;
}
