/*
 * morientation-compat: N9 apps on portrait-native displays.
 *
 * Harmattan apps hardcode the N9's angles: they lock "portrait" with
 * MWindow::setOrientationAngle(M::Angle270), because the N9's display is
 * landscape-native. libmeegotouch itself handles portrait-native targets
 * (MDeviceProfile::orientationFromAngle uses the target resolution), so on
 * such a target 270 means landscape and the app comes out sideways.
 *
 * This preload treats every angle set from outside libmeegotouchcore (whose
 * orientation tracker already speaks device angles) as an N9 angle and turns
 * it by the offset between the N9's native orientation and the device's:
 * +90 on portrait-native targets, nothing on landscape-native ones.
 * Windows an app locks without setting an angle get N9 angle 0 (landscape),
 * pinned until the app sets an angle itself.
 * MORIENTATION_COMPAT_DEBUG=1 logs each call to stderr.
 *
 * Build (armhf; ut-overlay/usr/lib), preloaded by meego-session-ut and
 * meego-session-device:
 *   clang --target=arm-linux-gnueabihf --sysroot=SYSROOT -fuse-ld=lld \
 *     -shared -fPIC -O2 -o libmorientationcompat.so morientation_compat.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PORTRAIT = 0, LANDSCAPE = 1 };  /* M::Orientation */

typedef void (*set_angle_fn)(void *self, int angle);
typedef void *(*instance_fn)(void);
typedef int (*from_angle_fn)(const void *profile, int angle);

/* Angle offset from N9 angles to device angles; -1 until known. */
static int offset = -1;

static int device_offset(void)
{
    instance_fn instance;
    from_angle_fn from_angle;
    void *profile;

    if (offset >= 0)
        return offset;
    instance = (instance_fn)dlsym(RTLD_DEFAULT, "_ZN14MDeviceProfile8instanceEv");
    from_angle = (from_angle_fn)dlsym(RTLD_DEFAULT,
        "_ZNK14MDeviceProfile20orientationFromAngleEN1M16OrientationAngleE");
    if (!instance || !from_angle || !(profile = instance())) {
        if (getenv("MORIENTATION_COMPAT_DEBUG"))
            fprintf(stderr, "morientation-compat: no device profile yet\n");
        return 0;  /* pass through, ask again next time */
    }
    offset = from_angle(profile, 0) == PORTRAIT ? 90 : 0;
    if (getenv("MORIENTATION_COMPAT_DEBUG")) {
        int res[2] = { -1, -1 };
        void (*resolution)(int *, const void *) = (void (*)(int *, const void *))
            dlsym(RTLD_DEFAULT, "_ZNK14MDeviceProfile10resolutionEv");
        if (resolution)
            resolution(res, profile);
        fprintf(stderr, "morientation-compat: resolution %dx%d, angle 0 is %s, offset %d\n",
                res[0], res[1], offset ? "portrait" : "landscape", offset);
    }
    return offset;
}

/* A slot call (camera-ui connects to setOrientationAngle) comes in through
 * MWindow::qt_metacall in libmeegotouchcore but carries the app's angle. */
static int from_framework(const void *caller)
{
    Dl_info info;

    return dladdr(caller, &info) && info.dli_fname &&
           strstr(info.dli_fname, "libmeegotouchcore") &&
           !(info.dli_sname && strstr(info.dli_sname, "qt_metacall"));
}

/* Windows the app has set an angle on itself. */
static void *app_set[32];
static int n_app_set;

static void remember(void *win)
{
    int i;

    for (i = 0; i < n_app_set; i++)
        if (app_set[i] == win)
            return;
    if (n_app_set < (int)(sizeof(app_set) / sizeof(app_set[0])))
        app_set[n_app_set++] = win;
}

/* Windows the lock hook turned. camera-ui unlocks right after, and the
 * tracker then copies the current app window's angle (home, 0) with no
 * sensor to say otherwise, so they stay pinned until the app sets an angle. */
static void *pinned[8];
static int pinned_angle[8];

static int find_pin(void *win)
{
    int i;

    for (i = 0; i < 8; i++)
        if (pinned[i] == win)
            return i;
    return -1;
}

static int app_has_set(void *win)
{
    int i;

    for (i = 0; i < n_app_set; i++)
        if (app_set[i] == win)
            return 1;
    return 0;
}

void _ZN7MWindow19setOrientationAngleEN1M16OrientationAngleE(void *self, int angle)
{
    static set_angle_fn orig;
    static int debug = -1;
    const void *caller = __builtin_return_address(0);
    int out = angle;
    int i;

    if (!orig)
        orig = (set_angle_fn)dlsym(RTLD_NEXT,
            "_ZN7MWindow19setOrientationAngleEN1M16OrientationAngleE");
    if (debug < 0)
        debug = getenv("MORIENTATION_COMPAT_DEBUG") != NULL;
    if (!from_framework(caller)) {
        out = (angle + device_offset()) % 360;
        remember(self);
        if ((i = find_pin(self)) >= 0)
            pinned[i] = NULL;
    } else if ((i = find_pin(self)) >= 0) {
        out = pinned_angle[i];
    }
    if (debug) {
        Dl_info info;
        dladdr(caller, &info);
        fprintf(stderr, "morientation-compat: %p %s(%s+%#lx) set %d -> %d\n", self,
                info.dli_fname ? info.dli_fname : "?",
                info.dli_sname ? info.dli_sname : "?",
                (unsigned long)((const char *)caller - (const char *)info.dli_fbase),
                angle, out);
    }
    orig(self, out);
}

/*
 * Landscape-only N9 apps (camera-ui) never set an angle: they lock the
 * default one, which is 0 = landscape on the N9 but portrait here. Turn a
 * window the app hasn't set itself to landscape (270) first.
 */
void _ZN7MWindow20lockOrientationAngleEv(void *self)
{
    static void (*orig)(void *);
    static set_angle_fn set;
    const void *caller = __builtin_return_address(0);
    int off, i;

    if (!orig) {
        orig = (void (*)(void *))dlsym(RTLD_NEXT, "_ZN7MWindow20lockOrientationAngleEv");
        set = (set_angle_fn)dlsym(RTLD_NEXT,
            "_ZN7MWindow19setOrientationAngleEN1M16OrientationAngleE");
    }
    if (!from_framework(caller) && !app_has_set(self) && (off = device_offset())) {
        /* 270, not 90: at 90 camera-ui comes out upside down on the Titan */
        off = (off + 180) % 360;
        if (getenv("MORIENTATION_COMPAT_DEBUG"))
            fprintf(stderr, "morientation-compat: %p lock of unset window, set %d first\n", self, off);
        set(self, off);
        if ((i = find_pin(self)) >= 0 || (i = find_pin(NULL)) >= 0) {
            pinned[i] = self;
            pinned_angle[i] = off;
        }
    }
    orig(self);
}
