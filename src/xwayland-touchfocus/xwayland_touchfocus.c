/*
 * LD_PRELOAD shim for the host Xwayland on Ubuntu Touch.
 *
 * Xwayland routes the pointer events it emulates from touch through its
 * wl_pointer focus. Mir only gives a touch-only phone pointer focus as a side
 * effect of some edge gestures, so most taps reached the X clients as a bare
 * XI DeviceChanged and nothing else. On wl_touch.down, when the pointer has no
 * focus, feed Xwayland's own wl_pointer.enter (and frame) handler for the
 * touched surface first.
 *
 * No libwayland headers needed; build for the host (aarch64):
 *   clang --target=aarch64-linux-gnu -shared -fPIC -O2 -nostdlib \
 *       -o libxwayland-touchfocus.so xwayland_touchfocus.c
 */
#include <stdint.h>
#include <string.h>

#define RTLD_NEXT ((void *)-1l)

struct wl_proxy;
typedef int32_t wl_fixed_t;

extern void *dlsym(void *handle, const char *symbol);
extern const char *wl_proxy_get_class(struct wl_proxy *proxy);

struct pointer_listener {
    void (*enter)(void *, struct wl_proxy *, uint32_t, struct wl_proxy *,
                  wl_fixed_t, wl_fixed_t);
    void (*leave)(void *, struct wl_proxy *, uint32_t, struct wl_proxy *);
    void (*motion)(void *, struct wl_proxy *, uint32_t, wl_fixed_t, wl_fixed_t);
    void (*button)(void *, struct wl_proxy *, uint32_t, uint32_t, uint32_t,
                   uint32_t);
    void (*axis)(void *, struct wl_proxy *, uint32_t, uint32_t, wl_fixed_t);
    void (*frame)(void *, struct wl_proxy *);
    void (*rest[8])(void);   /* axis_source .. axis_relative_direction */
};

struct touch_listener {
    void (*down)(void *, struct wl_proxy *, uint32_t, uint32_t,
                 struct wl_proxy *, int32_t, wl_fixed_t, wl_fixed_t);
    void (*rest[8])(void);   /* up .. orientation */
};

/* Xwayland has one seat; keep its pointer. */
static const struct pointer_listener *ptr_listener;
static void *ptr_data;
static struct wl_proxy *ptr_proxy;
static struct wl_proxy *ptr_focus;

static const struct touch_listener *touch_orig;
static struct touch_listener touch_wrap;

static void wrap_enter(void *data, struct wl_proxy *p, uint32_t serial,
                       struct wl_proxy *surface, wl_fixed_t x, wl_fixed_t y)
{
    ptr_focus = surface;
    ptr_listener->enter(data, p, serial, surface, x, y);
}

static void wrap_leave(void *data, struct wl_proxy *p, uint32_t serial,
                       struct wl_proxy *surface)
{
    ptr_focus = NULL;
    ptr_listener->leave(data, p, serial, surface);
}

static struct pointer_listener ptr_wrap;

static void touch_down(void *data, struct wl_proxy *t, uint32_t serial,
                       uint32_t time, struct wl_proxy *surface, int32_t id,
                       wl_fixed_t x, wl_fixed_t y)
{
    if (ptr_listener && surface && ptr_focus != surface) {
        ptr_focus = surface;
        ptr_listener->enter(ptr_data, ptr_proxy, serial, surface, x, y);
        if (ptr_listener->frame)
            ptr_listener->frame(ptr_data, ptr_proxy);
    }
    touch_orig->down(data, t, serial, time, surface, id, x, y);
}

int wl_proxy_add_listener(struct wl_proxy *proxy, void (**impl)(void),
                          void *data)
{
    static int (*real)(struct wl_proxy *, void (**)(void), void *);
    const char *cls;

    if (!real)
        real = (int (*)(struct wl_proxy *, void (**)(void), void *))
            dlsym(RTLD_NEXT, "wl_proxy_add_listener");

    cls = wl_proxy_get_class(proxy);
    if (cls && !strcmp(cls, "wl_pointer") && !ptr_listener) {
        ptr_listener = (const struct pointer_listener *)impl;
        ptr_data = data;
        ptr_proxy = proxy;
        ptr_wrap = *ptr_listener;
        ptr_wrap.enter = wrap_enter;
        ptr_wrap.leave = wrap_leave;
        impl = (void (**)(void))&ptr_wrap;
    } else if (cls && !strcmp(cls, "wl_touch") && !touch_orig) {
        touch_orig = (const struct touch_listener *)impl;
        touch_wrap = *touch_orig;
        touch_wrap.down = touch_down;
        impl = (void (**)(void))&touch_wrap;
    }
    return real(proxy, impl, data);
}
