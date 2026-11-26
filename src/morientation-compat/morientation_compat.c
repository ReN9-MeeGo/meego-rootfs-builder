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

static int from_framework(const void *caller)
{
    Dl_info info;

    return dladdr(caller, &info) && info.dli_fname &&
           strstr(info.dli_fname, "libmeegotouchcore");
}

void _ZN7MWindow19setOrientationAngleEN1M16OrientationAngleE(void *self, int angle)
{
    static set_angle_fn orig;
    static int debug = -1;
    const void *caller = __builtin_return_address(0);
    int out = angle;

    if (!orig)
        orig = (set_angle_fn)dlsym(RTLD_NEXT,
            "_ZN7MWindow19setOrientationAngleEN1M16OrientationAngleE");
    if (debug < 0)
        debug = getenv("MORIENTATION_COMPAT_DEBUG") != NULL;
    if (!from_framework(caller))
        out = (angle + device_offset()) % 360;
    if (debug) {
        Dl_info info;
        dladdr(caller, &info);
        fprintf(stderr, "morientation-compat: %s set %d -> %d\n",
                info.dli_fname ? info.dli_fname : "?", angle, out);
    }
    orig(self, out);
}
