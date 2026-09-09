/*
 * DRM Cursor Ioctl Hook - LD_PRELOAD library to workaround kernel panic
 * in mediatek_drm driver when handling cursor disable operations.
 *
 * Problem: DRM_IOCTL_MODE_CURSOR with handle=0 causes NULL pointer dereference
 *          in mtk_atomic_complete() at offset 0x1558.
 *
 * Solution: Intercept DRM_IOCTL_MODE_CURSOR and DRM_IOCTL_MODE_CURSOR2 ioctls
 *           on /dev/dri/card* file descriptors and prevent problematic calls
 *           from reaching the kernel.
 *
 * Build:   gcc -shared -fPIC -O2 -o libdrm_cursor_hook.so drm_cursor_hook.c -ldl
 * Usage:   LD_PRELOAD=/path/to/libdrm_cursor_hook.so <program>
 *
 * WARNING: LD_PRELOAD will NOT work with setuid/setcap binaries like Xorg.
 *          Use Xorg config to disable HW cursor instead, or patch the kernel.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <limits.h>

/* DRM ioctl definitions */
#define DRM_IOCTL_BASE 'd'
#define DRM_IO(nr)              _IO(DRM_IOCTL_BASE, nr)
#define DRM_IOR(nr,type)        _IOR(DRM_IOCTL_BASE, nr, type)
#define DRM_IOW(nr,type)        _IOW(DRM_IOCTL_BASE, nr, type)
#define DRM_IOWR(nr,type)       _IOWR(DRM_IOCTL_BASE, nr, type)

/* From drm_mode.h */
struct drm_mode_cursor {
    __u32 flags;
    __u32 crtc_id;
    __s32 x;
    __s32 y;
    __u32 width;
    __u32 height;
    __u32 handle;
};

struct drm_mode_cursor2 {
    __u32 flags;
    __u32 crtc_id;
    __s32 x;
    __s32 y;
    __u32 width;
    __u32 height;
    __u32 handle;
    __s32 hot_x;
    __s32 hot_y;
};

struct drm_mode_connector_set_property {
    __u64 value;
    __u32 prop_id;
    __u32 connector_id;
};

#define DRM_IOCTL_MODE_CURSOR    DRM_IOWR(0xA3, struct drm_mode_cursor)
#define DRM_IOCTL_MODE_CURSOR2   DRM_IOWR(0xBB, struct drm_mode_cursor2)
#define DRM_IOCTL_MODE_SETPROPERTY \
    DRM_IOWR(0xAB, struct drm_mode_connector_set_property)

#define DRM_MODE_CURSOR_BO   0x01
#define DRM_MODE_CURSOR_MOVE 0x02

/* Runtime configuration */
static int g_verbose = 0;
static int g_block_cursor = 1;  /* 1 = block all cursor ioctls, 0 = allow */
static int g_block_setprop = 1; /* 1 = block connector property sets (DPMS) */
static int g_initialized = 0;

/* Original ioctl function pointer */
static int (*real_ioctl)(int fd, unsigned long request, ...) = NULL;

/* Initialize the hook */
static void __attribute__((constructor)) init_hook(void) {
    const char *env;
    
    real_ioctl = dlsym(RTLD_NEXT, "ioctl");
    if (!real_ioctl) {
        fprintf(stderr, "drm_cursor_hook: FATAL - failed to find real ioctl(): %s\n", dlerror());
        _exit(1);
    }
    
    /* Check environment variables */
    env = getenv("DRM_HOOK_VERBOSE");
    if (env && atoi(env) > 0) {
        g_verbose = 1;
    }
    
    env = getenv("DRM_HOOK_BLOCK_CURSOR");
    if (env) {
        g_block_cursor = atoi(env);
    }

    env = getenv("DRM_HOOK_BLOCK_SETPROP");
    if (env) {
        g_block_setprop = atoi(env);
    }

    g_initialized = 1;
    
    if (g_verbose) {
        fprintf(stderr, "drm_cursor_hook: initialized (block_cursor=%d, verbose=%d)\n",
                g_block_cursor, g_verbose);
    }
}

/* Check if fd refers to a DRM device (/dev/dri/card*) */
static int fd_is_drm_device(int fd) {
    char path[PATH_MAX];
    char link[64];
    ssize_t len;
    
    snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
    len = readlink(link, path, sizeof(path) - 1);
    
    if (len <= 0) {
        return 0;
    }
    
    path[len] = '\0';
    
    /* Check if path contains /dev/dri/ */
    if (strstr(path, "/dev/dri/card") != NULL ||
        strstr(path, "/dev/dri/render") != NULL) {
        return 1;
    }
    
    return 0;
}

/* Intercept ioctl() calls */
int ioctl(int fd, unsigned long request, ...) {
    va_list ap;
    void *arg;
    
    if (!g_initialized) {
        init_hook();
    }
    
    va_start(ap, request);
    arg = va_arg(ap, void*);
    va_end(ap);
    
    /* Check if this is a DRM device */
    if (fd_is_drm_device(fd)) {
        
        /* Intercept DRM_IOCTL_MODE_CURSOR */
        if (request == DRM_IOCTL_MODE_CURSOR) {
            struct drm_mode_cursor *cursor = (struct drm_mode_cursor *)arg;
            
            if (g_verbose) {
                fprintf(stderr, "drm_cursor_hook: DRM_IOCTL_MODE_CURSOR on fd=%d: "
                        "flags=0x%x, crtc_id=%u, x=%d, y=%d, width=%u, height=%u, handle=%u\n",
                        fd, cursor->flags, cursor->crtc_id, cursor->x, cursor->y,
                        cursor->width, cursor->height, cursor->handle);
            }
            
            /* Block problematic cursor operations */
            if (g_block_cursor) {
                /* Block ANY cursor operation with handle=0 (cursor not set) */
                if (cursor->handle == 0) {
                    if (g_verbose) {
                        fprintf(stderr, "drm_cursor_hook: BLOCKED cursor operation with handle=0 "
                                "(flags=0x%x) - would cause kernel panic\n", cursor->flags);
                    }
                    /* Return success without calling kernel */
                    return 0;
                }
                
                /* Optionally block all cursor BO operations (uncomment to enable) */
                /*
                if (cursor->flags & DRM_MODE_CURSOR_BO) {
                    if (g_verbose) {
                        fprintf(stderr, "drm_cursor_hook: BLOCKED cursor BO operation\n");
                    }
                    return 0;
                }
                */
            }
        }
        
        /*
         * Intercept DRM_IOCTL_MODE_SETPROPERTY.
         *
         * Xorg's modesetting driver sets the connector DPMS property before a
         * CRTC is attached. mediatek_drm then takes the doze path with no crtc
         * and dereferences NULL:
         *   [DISP][E]mtk_atomic_doze_preparation connector has no crtc
         *   Unable to handle kernel paging request at virtual address ...1558
         *   mtk_atomic_complete <- mtk_atomic_commit <- set_property_atomic
         *   <- drm_mode_obj_set_property_ioctl <- drm_connector_property_set_ioctl
         * This is a different bug from the cursor panic above and the cursor
         * workarounds do not help. We cannot resolve the DPMS property id from
         * here, so block connector property sets outright -- Xorg only needs
         * them for DPMS, which we do not want on this device anyway.
         */
        if (request == DRM_IOCTL_MODE_SETPROPERTY) {
            struct drm_mode_connector_set_property *prop =
                (struct drm_mode_connector_set_property *)arg;

            if (g_verbose) {
                fprintf(stderr, "drm_cursor_hook: DRM_IOCTL_MODE_SETPROPERTY on fd=%d: "
                        "connector_id=%u, prop_id=%u, value=%llu\n",
                        fd, prop->connector_id, prop->prop_id,
                        (unsigned long long)prop->value);
            }

            if (g_block_setprop) {
                if (g_verbose) {
                    fprintf(stderr, "drm_cursor_hook: BLOCKED connector property set "
                            "(connector=%u prop=%u) - would cause kernel panic\n",
                            prop->connector_id, prop->prop_id);
                }
                return 0;
            }
        }

        /* Intercept DRM_IOCTL_MODE_CURSOR2 */
        if (request == DRM_IOCTL_MODE_CURSOR2) {
            struct drm_mode_cursor2 *cursor = (struct drm_mode_cursor2 *)arg;
            
            if (g_verbose) {
                fprintf(stderr, "drm_cursor_hook: DRM_IOCTL_MODE_CURSOR2 on fd=%d: "
                        "flags=0x%x, crtc_id=%u, x=%d, y=%d, width=%u, height=%u, handle=%u, "
                        "hot_x=%d, hot_y=%d\n",
                        fd, cursor->flags, cursor->crtc_id, cursor->x, cursor->y,
                        cursor->width, cursor->height, cursor->handle,
                        cursor->hot_x, cursor->hot_y);
            }
            
            if (g_block_cursor) {
                if ((cursor->flags & DRM_MODE_CURSOR_BO) && cursor->handle == 0) {
                    if (g_verbose) {
                        fprintf(stderr, "drm_cursor_hook: BLOCKED cursor2 disable (handle=0) "
                                "- would cause kernel panic\n");
                    }
                    return 0;
                }
            }
        }
    }
    
    /* Call the real ioctl */
    return real_ioctl(fd, request, arg);
}
