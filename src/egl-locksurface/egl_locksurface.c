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
 * Without DRI2/DRI3 (Mesa's swrast X11 platform, e.g. lima over the sw
 * winsys on a vendor kernel driver) Mesa has neither
 * EGL_NOK_texture_from_pixmap nor EGL_KHR_image_pixmap. The shim then also
 * emulates both by copying, only on displays without
 * EGL_NOK_texture_from_pixmap: eglBindTexImage on a pixmap surface and
 * pixmap EGLImages upload the pixmap with XGetImage. Pixmap EGLImages are
 * GL-texture EGLImages, refreshed from XDamage when a context is made
 * current. Off with EGL_LOCKSURFACE_NO_TFP=1.
 *
 * In the MeeGo session it is preloaded into all clients in the full GPU
 * profile (meego-session-ut, MEEGO_GPU=full).
 *
 * Build: cc -shared -fPIC -O2 -o libegllocksurface.so egl_locksurface.c \
 *            -ldl -lX11 -lXdamage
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
#include <X11/extensions/Xdamage.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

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

static bool need_tfp(EGLDisplay dpy);

EGLSurface
eglCreatePixmapSurface(EGLDisplay dpy, EGLConfig cfg, EGLNativePixmapType pix,
                       const EGLint *attrib)
{
   static EGLSurface (*fn)(EGLDisplay, EGLConfig, EGLNativePixmapType,
                           const EGLint *);
   if (!fn)
      fn = real("eglCreatePixmapSurface");
   /* Mesa rejects the EGL_NOK_texture_from_pixmap attributes when it lacks
    * the extension; eglBindTexImage below covers them instead. */
   EGLint a[64];
   int n = 0;
   bool strip = need_tfp(dpy);
   for (int i = 0; attrib && attrib[i] != EGL_NONE && n < 62; i += 2) {
      if (strip && (attrib[i] == EGL_TEXTURE_FORMAT || attrib[i] == EGL_TEXTURE_TARGET ||
          attrib[i] == EGL_MIPMAP_TEXTURE))
         continue;
      a[n++] = attrib[i];
      a[n++] = attrib[i + 1];
   }
   a[n] = EGL_NONE;
   EGLSurface s = fn(dpy, cfg, pix, a);
   x();
   LOG("pixmap surface 0x%lx -> %p (err 0x%x)\n", (unsigned long)pix, s,
       s ? EGL_SUCCESS : eglGetError());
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

/* ---- texture-from-pixmap emulation by copying ---- */

static __eglMustCastToProperFunctionPointerType (*real_gpa)(const char *);

static struct {
   bool ok;
   void (*GenTextures)(GLsizei, GLuint *);
   void (*DeleteTextures)(GLsizei, const GLuint *);
   void (*BindTexture)(GLenum, GLuint);
   void (*TexParameteri)(GLenum, GLenum, GLint);
   void (*TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum,
                      GLenum, const void *);
   void (*TexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei,
                         GLenum, GLenum, const void *);
   void (*GetIntegerv)(GLenum, GLint *);
   void (*PixelStorei)(GLenum, GLint);
} gl;

static bool
gl_init(void)
{
   if (gl.ok)
      return true;
   if (!real_gpa)
      real_gpa = real("eglGetProcAddress");
#define G(f) *(void **)&gl.f = (void *)real_gpa("gl" #f)
   G(GenTextures);
   G(DeleteTextures);
   G(BindTexture);
   G(TexParameteri);
   G(TexImage2D);
   G(TexSubImage2D);
   G(GetIntegerv);
   G(PixelStorei);
#undef G
   gl.ok = gl.GenTextures && gl.DeleteTextures && gl.BindTexture &&
           gl.TexParameteri && gl.TexImage2D && gl.TexSubImage2D &&
           gl.GetIntegerv && gl.PixelStorei;
   return gl.ok;
}

static int tfp = -1;

static bool
tfp_on(void)
{
   if (tfp < 0)
      tfp = !getenv("EGL_LOCKSURFACE_NO_TFP");
   return tfp;
}

/* Emulate only where Mesa lacks the real extension (no DRI2/DRI3). */
static bool
need_tfp(EGLDisplay dpy)
{
   static const char *(*qs)(EGLDisplay, EGLint);
   if (!tfp_on())
      return false;
   if (!qs)
      qs = real("eglQueryString");
   const char *e = qs(dpy, EGL_EXTENSIONS);
   return !e || !strstr(e, "EGL_NOK_texture_from_pixmap");
}

/* Read the pixmap as tightly packed RGBA8888. Caller frees. */
static uint8_t *
read_rgba(Pixmap p, unsigned *pw, unsigned *ph)
{
   Display *d = x();
   Window root;
   int gx, gy;
   unsigned w, h, bw, depth;
   if (!d || !XGetGeometry(d, p, &root, &gx, &gy, &w, &h, &bw, &depth))
      return NULL;
   XImage *img = XGetImage(d, p, 0, 0, w, h, AllPlanes, ZPixmap);
   if (!img)
      return NULL;
   uint8_t *out = malloc((size_t)w * h * 4);
   for (unsigned y = 0; out && y < h; y++) {
      const uint8_t *row = (uint8_t *)img->data + (size_t)y * img->bytes_per_line;
      uint8_t *o = out + (size_t)y * w * 4;
      for (unsigned i = 0; i < w; i++, o += 4) {
         if (img->bits_per_pixel == 16) {
            uint16_t v = ((const uint16_t *)row)[i];
            o[0] = (v >> 11) << 3;
            o[1] = ((v >> 5) & 63) << 2;
            o[2] = (v & 31) << 3;
            o[3] = 255;
         } else {
            uint32_t v = ((const uint32_t *)row)[i];
            o[0] = v >> 16;
            o[1] = v >> 8;
            o[2] = v;
            o[3] = depth == 32 ? v >> 24 : 255;
         }
      }
   }
   XDestroyImage(img);
   *pw = w;
   *ph = h;
   return out;
}

EGLBoolean
eglBindTexImage(EGLDisplay dpy, EGLSurface s, EGLint buffer)
{
   static EGLBoolean (*fn)(EGLDisplay, EGLSurface, EGLint);
   if (!fn)
      fn = real("eglBindTexImage");
   pthread_mutex_lock(&lock);
   struct surf *f = find(s);
   Pixmap p = f ? f->pixmap : 0;
   pthread_mutex_unlock(&lock);
   if (!p || !need_tfp(dpy) || !gl_init())
      return fn(dpy, s, buffer);
   unsigned w, h;
   pthread_mutex_lock(&lock);
   uint8_t *px = read_rgba(p, &w, &h);
   pthread_mutex_unlock(&lock);
   if (!px)
      return EGL_FALSE;
   gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
   gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, px);
   free(px);
   LOG("bind tex image %p pixmap 0x%lx %ux%u\n", s, p, w, h);
   return EGL_TRUE;
}

EGLBoolean
eglReleaseTexImage(EGLDisplay dpy, EGLSurface s, EGLint buffer)
{
   static EGLBoolean (*fn)(EGLDisplay, EGLSurface, EGLint);
   if (!fn)
      fn = real("eglReleaseTexImage");
   pthread_mutex_lock(&lock);
   bool ours = find(s) != NULL;
   pthread_mutex_unlock(&lock);
   ours = ours && need_tfp(dpy);
   return ours ? EGL_TRUE : fn(dpy, s, buffer);
}

/* Pixmap EGLImages: a GL texture holding a copy, re-read on damage. */
struct pimg {
   EGLImageKHR image;
   EGLContext ctx;
   Pixmap pixmap;
   GLuint tex;
   unsigned w, h;
   Damage damage;
   bool dirty;
};
static struct pimg pimgs[MAX_SURF];
static int npimg;
static int damage_ev = -1;

static void
pimg_upload(struct pimg *m)
{
   unsigned w, h;
   uint8_t *px = read_rgba(m->pixmap, &w, &h);
   if (!px)
      return;
   GLint old;
   gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &old);
   gl.BindTexture(GL_TEXTURE_2D, m->tex);
   gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
   /* TexSubImage keeps the storage the EGLImage siblings share. */
   if (w == m->w && h == m->h)
      gl.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE,
                       px);
   else
      LOG("pixmap 0x%lx resized %ux%u -> %ux%u, not refreshed\n", m->pixmap,
          m->w, m->h, w, h);
   gl.BindTexture(GL_TEXTURE_2D, old);
   free(px);
   m->dirty = false;
}

/* Called with a context current: refresh images that X reported damaged. */
static void
pimg_refresh(void)
{
   Display *d = xdpy;
   if (!npimg || !d || damage_ev < 0)
      return;
   pthread_mutex_lock(&lock);
   XSync(d, False);
   XEvent ev;
   while (XCheckTypedEvent(d, damage_ev + XDamageNotify, &ev)) {
      XDamageNotifyEvent *de = (XDamageNotifyEvent *)&ev;
      for (int i = 0; i < npimg; i++)
         if (pimgs[i].damage == de->damage)
            pimgs[i].dirty = true;
   }
   EGLContext cur = eglGetCurrentContext();
   for (int i = 0; i < npimg; i++) {
      struct pimg *m = &pimgs[i];
      if (!m->dirty || cur == EGL_NO_CONTEXT)
         continue;
      XDamageSubtract(d, m->damage, None, None);
      pimg_upload(m);
      LOG("refreshed pixmap 0x%lx\n", m->pixmap);
   }
   pthread_mutex_unlock(&lock);
}

typedef EGLImageKHR (*create_image_fn)(EGLDisplay, EGLContext, EGLenum,
                                       EGLClientBuffer, const EGLint *);
typedef EGLBoolean (*destroy_image_fn)(EGLDisplay, EGLImageKHR);
static create_image_fn real_create_image;
static destroy_image_fn real_destroy_image;

static EGLImageKHR
shim_create_image(EGLDisplay dpy, EGLContext ctx, EGLenum target,
                  EGLClientBuffer buf, const EGLint *attrib)
{
   EGLImageKHR r = real_create_image(dpy, ctx, target, buf, attrib);
   if (r != EGL_NO_IMAGE_KHR || target != EGL_NATIVE_PIXMAP_KHR ||
       !need_tfp(dpy) || !gl_init())
      return r;
   Display *d = x();
   EGLContext cur = eglGetCurrentContext();
   if (!d || cur == EGL_NO_CONTEXT) {
      LOG("pixmap image 0x%lx: no current context\n", (unsigned long)buf);
      return r;
   }
   Pixmap p = (Pixmap)(uintptr_t)buf;
   unsigned w, h;
   pthread_mutex_lock(&lock);
   uint8_t *px = read_rgba(p, &w, &h);
   pthread_mutex_unlock(&lock);
   if (!px)
      return r;
   GLint old;
   GLuint tex;
   gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &old);
   gl.GenTextures(1, &tex);
   gl.BindTexture(GL_TEXTURE_2D, tex);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
   gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
   gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 px);
   gl.BindTexture(GL_TEXTURE_2D, old);
   free(px);
   const EGLint a[] = {EGL_GL_TEXTURE_LEVEL_KHR, 0, EGL_IMAGE_PRESERVED_KHR,
                       EGL_TRUE, EGL_NONE};
   r = real_create_image(dpy, cur, EGL_GL_TEXTURE_2D_KHR,
                         (EGLClientBuffer)(uintptr_t)tex, a);
   LOG("pixmap image 0x%lx %ux%u -> tex %u image %p\n", p, w, h, tex, r);
   if (r == EGL_NO_IMAGE_KHR) {
      gl.DeleteTextures(1, &tex);
      return r;
   }
   pthread_mutex_lock(&lock);
   if (damage_ev < 0) {
      int err;
      if (!XDamageQueryExtension(d, &damage_ev, &err))
         damage_ev = -2;
   }
   if (npimg < MAX_SURF) {
      struct pimg *m = &pimgs[npimg++];
      *m = (struct pimg){r, cur, p, tex, w, h, 0, false};
      if (damage_ev >= 0)
         m->damage = XDamageCreate(d, p, XDamageReportNonEmpty);
   }
   pthread_mutex_unlock(&lock);
   return r;
}

static EGLBoolean
shim_destroy_image(EGLDisplay dpy, EGLImageKHR image)
{
   pthread_mutex_lock(&lock);
   for (int i = 0; i < npimg; i++) {
      struct pimg *m = &pimgs[i];
      if (m->image != image)
         continue;
      if (m->damage)
         XDamageDestroy(xdpy, m->damage);
      /* The texture belongs to the creating context's share group. */
      if (eglGetCurrentContext() != EGL_NO_CONTEXT)
         gl.DeleteTextures(1, &m->tex);
      pimgs[i] = pimgs[--npimg];
      break;
   }
   pthread_mutex_unlock(&lock);
   return real_destroy_image(dpy, image);
}

EGLBoolean
eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read,
               EGLContext ctx)
{
   static EGLBoolean (*fn)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
   if (!fn)
      fn = real("eglMakeCurrent");
   EGLBoolean ok = fn(dpy, draw, read, ctx);
   if (ok && ctx != EGL_NO_CONTEXT)
      pimg_refresh();
   return ok;
}

EGLBoolean
eglSwapBuffers(EGLDisplay dpy, EGLSurface s)
{
   static EGLBoolean (*fn)(EGLDisplay, EGLSurface);
   if (!fn)
      fn = real("eglSwapBuffers");
   EGLBoolean ok = fn(dpy, s);
   /* Qt keeps one context current: refresh for the next frame here too. */
   pimg_refresh();
   return ok;
}

__eglMustCastToProperFunctionPointerType
eglGetProcAddress(const char *name)
{
   if (!real_gpa)
      real_gpa = real("eglGetProcAddress");
   if (!name)
      return real_gpa(name);
   if (!strcmp(name, "eglLockSurfaceKHR"))
      return (__eglMustCastToProperFunctionPointerType)eglLockSurfaceKHR;
   if (!strcmp(name, "eglUnlockSurfaceKHR"))
      return (__eglMustCastToProperFunctionPointerType)eglUnlockSurfaceKHR;
   if (!strcmp(name, "eglCreateImageKHR")) {
      real_create_image = (create_image_fn)real_gpa(name);
      return real_create_image
                ? (__eglMustCastToProperFunctionPointerType)shim_create_image
                : NULL;
   }
   if (!strcmp(name, "eglDestroyImageKHR")) {
      real_destroy_image = (destroy_image_fn)real_gpa(name);
      return real_destroy_image
                ? (__eglMustCastToProperFunctionPointerType)shim_destroy_image
                : NULL;
   }
   return real_gpa(name);
}
