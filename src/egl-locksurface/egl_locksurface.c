/* EGL_KHR_lock_surface2 for X11 pixmap surfaces, as an LD_PRELOAD shim.
 *
 * Harmattan Qt's meego graphicssystem (libqmeegographicssystem) implements
 * QMeeGoLivePixmap -- an X pixmap the CPU paints into and GL samples, used
 * e.g. by sysuid for the shared status bar pixmap -- with
 * eglLockSurfaceKHR on an EGL pixmap surface. Mesa does not implement
 * EGL_KHR_lock_surface*, and the plugin refuses to work without it
 * ("EGL_KHR_lock_surface2 not found but trying to use capability!").
 *
 * The shim advertises the extension and emulates a lock in the X server:
 * lock reads the pixmap with XGetImage into a client buffer, the
 * EGL_BITMAP_* surface queries describe that buffer, unlock writes it back
 * with XPutImage and waits for the server (XSync), so GL users of the
 * pixmap (texture-from-pixmap through DRI3) see the result afterwards.
 * Only pixmap surfaces can be locked.
 *
 * In the MeeGo session it is preloaded into all clients in the full GPU
 * profile (meego-session-ut, MEEGO_GPU=full).
 *
 * Build: cc -shared -fPIC -O2 -o libegllocksurface.so egl_locksurface.c \
 *            -ldl -lX11
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

#ifndef EGL_LOCK_SURFACE_BIT_KHR
#define EGL_LOCK_SURFACE_BIT_KHR 0x0080
#endif
#ifndef EGL_MATCH_FORMAT_KHR
#define EGL_MATCH_FORMAT_KHR 0x3043
#endif
#define BITMAP_POINTER 0x30C6
#define BITMAP_PITCH 0x30C7
#define BITMAP_ORIGIN 0x30C8
#define BITMAP_RED_OFFSET 0x30C9
#define BITMAP_GREEN_OFFSET 0x30CA
#define BITMAP_BLUE_OFFSET 0x30CB
#define BITMAP_ALPHA_OFFSET 0x30CC
#define BITMAP_LUMINANCE_OFFSET 0x30CD
#define BITMAP_PIXEL_SIZE 0x3110
#define UPPER_LEFT 0x30CF

struct surf {
   EGLSurface surface;
   Pixmap pixmap;
   XImage *img; /* non-NULL while locked */
};

#define MAX_SURF 256
static struct surf surfs[MAX_SURF];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Display *xdpy;
static GC gcs[33];
static int debug = -1;

#define LOG(...)                                                               \
   do {                                                                        \
      if (debug)                                                               \
         fprintf(stderr, "egl-locksurface: " __VA_ARGS__);                     \
   } while (0)

static void *
real(const char *name)
{
   void *p = dlsym(RTLD_NEXT, name);
   if (!p)
      fprintf(stderr, "egl-locksurface: no %s\n", name);
   return p;
}

static struct surf *
find(EGLSurface s)
{
   for (int i = 0; i < MAX_SURF; i++)
      if (surfs[i].surface == s && s)
         return &surfs[i];
   return NULL;
}

static Display *
x(void)
{
   if (debug < 0)
      debug = getenv("EGL_LOCKSURFACE_DEBUG") != NULL;
   if (!xdpy)
      xdpy = XOpenDisplay(NULL);
   return xdpy;
}

/* ---- extension string ---- */

const char *
eglQueryString(EGLDisplay dpy, EGLint name)
{
   static const char *(*fn)(EGLDisplay, EGLint);
   static char *ext;
   if (!fn)
      fn = real("eglQueryString");
   const char *s = fn(dpy, name);
   if (name != EGL_EXTENSIONS || !s || dpy == EGL_NO_DISPLAY)
      return s;
   pthread_mutex_lock(&lock);
   if (!ext || strncmp(ext, s, strlen(s))) {
      free(ext);
      if (asprintf(&ext, "%s%sEGL_KHR_lock_surface EGL_KHR_lock_surface2", s,
                   *s ? " " : "") < 0)
         ext = NULL;
   }
   pthread_mutex_unlock(&lock);
   return ext ? ext : s;
}

/* ---- configs: drop the lock-surface requirements Mesa can't match ---- */

EGLBoolean
eglChooseConfig(EGLDisplay dpy, const EGLint *attrib, EGLConfig *configs,
                EGLint size, EGLint *num)
{
   static EGLBoolean (*fn)(EGLDisplay, const EGLint *, EGLConfig *, EGLint,
                           EGLint *);
   if (!fn)
      fn = real("eglChooseConfig");
   EGLint a[128];
   int n = 0;
   for (int i = 0; attrib && attrib[i] != EGL_NONE && n < 124; i += 2) {
      EGLint k = attrib[i], v = attrib[i + 1];
      if (k == EGL_MATCH_FORMAT_KHR)
         continue;
      if (k == EGL_SURFACE_TYPE && v != EGL_DONT_CARE)
         v &= ~EGL_LOCK_SURFACE_BIT_KHR;
      a[n++] = k;
      a[n++] = v;
   }
   a[n] = EGL_NONE;
   return fn(dpy, a, configs, size, num);
}

/* ---- remember which surfaces are pixmaps ---- */

static void
track(EGLSurface s, Pixmap p)
{
   if (s == EGL_NO_SURFACE)
      return;
   pthread_mutex_lock(&lock);
   struct surf *f = find(s);
   for (int i = 0; !f && i < MAX_SURF; i++)
      if (!surfs[i].surface)
         f = &surfs[i];
   if (f) {
      f->surface = s;
      f->pixmap = p;
      f->img = NULL;
   }
   pthread_mutex_unlock(&lock);
}

EGLSurface
eglCreatePixmapSurface(EGLDisplay dpy, EGLConfig cfg, EGLNativePixmapType pix,
                       const EGLint *attrib)
{
   static EGLSurface (*fn)(EGLDisplay, EGLConfig, EGLNativePixmapType,
                           const EGLint *);
   if (!fn)
      fn = real("eglCreatePixmapSurface");
   EGLSurface s = fn(dpy, cfg, pix, attrib);
   track(s, (Pixmap)pix);
   return s;
}

EGLSurface
eglCreatePlatformPixmapSurface(EGLDisplay dpy, EGLConfig cfg, void *pix,
                               const EGLAttrib *attrib)
{
   static EGLSurface (*fn)(EGLDisplay, EGLConfig, void *, const EGLAttrib *);
   if (!fn)
      fn = real("eglCreatePlatformPixmapSurface");
   EGLSurface s = fn(dpy, cfg, pix, attrib);
   if (pix)
      track(s, *(Pixmap *)pix);
   return s;
}

EGLBoolean
eglDestroySurface(EGLDisplay dpy, EGLSurface s)
{
   static EGLBoolean (*fn)(EGLDisplay, EGLSurface);
   if (!fn)
      fn = real("eglDestroySurface");
   pthread_mutex_lock(&lock);
   struct surf *f = find(s);
   if (f) {
      if (f->img)
         XDestroyImage(f->img);
      memset(f, 0, sizeof(*f));
   }
   pthread_mutex_unlock(&lock);
   return fn(dpy, s);
}

/* ---- lock / unlock ---- */

static EGLBoolean
lock_surface(EGLDisplay dpy, EGLSurface s, const EGLint *attrib)
{
   (void)dpy;
   (void)attrib; /* always preserve pixels; usage hints don't matter */
   Display *d = x();
   pthread_mutex_lock(&lock);
   struct surf *f = find(s);
   if (!d || !f || !f->pixmap || f->img) {
      LOG("lock %p refused (%s)\n", s,
          !d ? "no X" : !f ? "not a pixmap surface" : "already locked");
      pthread_mutex_unlock(&lock);
      return EGL_FALSE;
   }
   Window root;
   int gx, gy;
   unsigned w, h, bw, depth;
   if (!XGetGeometry(d, f->pixmap, &root, &gx, &gy, &w, &h, &bw, &depth)) {
      pthread_mutex_unlock(&lock);
      return EGL_FALSE;
   }
   /* Let the server finish GL rendering into the pixmap first. */
   eglWaitClient();
   f->img = XGetImage(d, f->pixmap, 0, 0, w, h, AllPlanes, ZPixmap);
   LOG("lock %p pixmap 0x%lx %ux%u depth %u -> %p pitch %d\n", s, f->pixmap,
       w, h, depth, f->img ? (void *)f->img->data : NULL,
       f->img ? f->img->bytes_per_line : 0);
   EGLBoolean ok = f->img != NULL;
   pthread_mutex_unlock(&lock);
   return ok;
}

static EGLBoolean
unlock_surface(EGLDisplay dpy, EGLSurface s)
{
   (void)dpy;
   Display *d = x();
   pthread_mutex_lock(&lock);
   struct surf *f = find(s);
   if (!d || !f || !f->img) {
      pthread_mutex_unlock(&lock);
      return EGL_FALSE;
   }
   XImage *img = f->img;
   f->img = NULL;
   unsigned depth = img->depth;
   if (depth > 32)
      depth = 32;
   if (!gcs[depth])
      gcs[depth] = XCreateGC(d, f->pixmap, 0, NULL);
   XPutImage(d, f->pixmap, gcs[depth], img, 0, 0, 0, 0, img->width,
             img->height);
   XSync(d, False);
   XDestroyImage(img);
   pthread_mutex_unlock(&lock);
   LOG("unlock %p\n", s);
   return EGL_TRUE;
}

EGLBoolean
eglLockSurfaceKHR(EGLDisplay dpy, EGLSurface s, const EGLint *attrib)
{
   return lock_surface(dpy, s, attrib);
}

EGLBoolean
eglUnlockSurfaceKHR(EGLDisplay dpy, EGLSurface s)
{
   return unlock_surface(dpy, s);
}

EGLBoolean
eglQuerySurface(EGLDisplay dpy, EGLSurface s, EGLint attr, EGLint *value)
{
   static EGLBoolean (*fn)(EGLDisplay, EGLSurface, EGLint, EGLint *);
   if (!fn)
      fn = real("eglQuerySurface");
   if ((attr >= BITMAP_POINTER && attr <= BITMAP_LUMINANCE_OFFSET) ||
       attr == BITMAP_PIXEL_SIZE) {
      pthread_mutex_lock(&lock);
      struct surf *f = find(s);
      XImage *img = f ? f->img : NULL;
      pthread_mutex_unlock(&lock);
      if (!img)
         return EGL_FALSE;
      bool rgb565 = img->bits_per_pixel == 16;
      switch (attr) {
      case BITMAP_POINTER:
         *value = (EGLint)(intptr_t)img->data;
         break;
      case BITMAP_PITCH:
         *value = img->bytes_per_line;
         break;
      case BITMAP_ORIGIN:
         *value = UPPER_LEFT;
         break;
      case BITMAP_RED_OFFSET:
         *value = rgb565 ? 11 : 16;
         break;
      case BITMAP_GREEN_OFFSET:
         *value = rgb565 ? 5 : 8;
         break;
      case BITMAP_BLUE_OFFSET:
         *value = 0;
         break;
      case BITMAP_ALPHA_OFFSET:
         *value = img->depth == 32 ? 24 : 0;
         break;
      case BITMAP_LUMINANCE_OFFSET:
         *value = 0;
         break;
      case BITMAP_PIXEL_SIZE:
         *value = img->bits_per_pixel;
         break;
      }
      return EGL_TRUE;
   }
   return fn(dpy, s, attr, value);
}

__eglMustCastToProperFunctionPointerType
eglGetProcAddress(const char *name)
{
   static __eglMustCastToProperFunctionPointerType (*fn)(const char *);
   if (!fn)
      fn = real("eglGetProcAddress");
   if (name && !strcmp(name, "eglLockSurfaceKHR"))
      return (__eglMustCastToProperFunctionPointerType)eglLockSurfaceKHR;
   if (name && !strcmp(name, "eglUnlockSurfaceKHR"))
      return (__eglMustCastToProperFunctionPointerType)eglUnlockSurfaceKHR;
   return fn(name);
}
