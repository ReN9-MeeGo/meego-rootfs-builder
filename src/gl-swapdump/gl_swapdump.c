/* LD_PRELOAD debugging aid for a GL compositor (written for mcompositor,
 * whose animations hold an X server grab, so no X client can capture them):
 *
 * - dumps each frame it presents (eglSwapBuffers) to
 *   $SWAPDUMP_DIR/frame-NNNN.rgba (header: "SWD1" w h, then RGBA rows,
 *   bottom-up, downscaled by $SWAPDUMP_SCALE, default 4), at most
 *   $SWAPDUMP_MAX frames (default 400); the frame is copied on the GPU first,
 *   as a kbase window buffer may have no CPU mapping;
 * - logs to $SWAPDUMP_DIR/swaps.log (default /tmp/swapdump, which must exist):
 *   per swap the mean/black statistics and GL errors; every
 *   XCompositeNameWindowPixmap (window -> pixmap), eglCreateImageKHR result
 *   and glEGLImageTargetTexture2DOES (texture <- pixmap), with the centre
 *   colours of every bound texture sampled at each swap; shader sources and
 *   compile/link status; program use and uniform values (capped).
 *
 * In the MeeGo session: MEEGO_MC_PRELOAD=/usr/lib/libswapdump.so (meego-ut-run)
 * preloads it into mcompositor only; scripts/anim-probe.py drives the
 * animations. Found the missing matProj of mcompositor's effect shaders
 * (src/mcompositor-matproj).
 *
 * Build: cc -shared -fPIC -O2 -o libswapdump.so gl_swapdump.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

static EGLBoolean (*real_swap)(EGLDisplay, EGLSurface);
static int frame, max_frames = -1, scale = 4;
static const char *dir;
static FILE *logf;

struct img_rec { void *img; unsigned long pix; };
static struct img_rec imgs[16];
static int nimgs;
struct tex_rec { GLuint tex; unsigned long pix; };
static struct tex_rec texs[16];
static int ntexs;
typedef void (*target_fn)(GLenum, void *);
static target_fn image_target;

static void sample_images(void)
{
   if (!ntexs || !logf)
      return;
   GLint fb = 0, tex_prev = 0;
   glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
   glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex_prev);
   GLuint tex, tfb;
   glGenTextures(1, &tex);
   glGenFramebuffers(1, &tfb);
   fprintf(logf, "     tex:");
   (void)tex;
   for (int i = 0; i < ntexs; i++) {
      glBindFramebuffer(GL_FRAMEBUFFER, tfb);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texs[i].tex, 0);
      unsigned char a[4] = {0}, b[4] = {0};
      GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
      if (st == GL_FRAMEBUFFER_COMPLETE) {
         glReadPixels(100, 150, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, a);
         glReadPixels(150, 100, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, b);
      }
      fprintf(logf, " t%u:%lx=%02x%02x%02x/%02x%02x%02x%s", texs[i].tex, texs[i].pix, a[0], a[1], a[2], b[0], b[1], b[2],
              st == GL_FRAMEBUFFER_COMPLETE ? "" : "(inc)");
   }
   fprintf(logf, " glerr=0x%x\n", glGetError());
   glBindFramebuffer(GL_FRAMEBUFFER, fb);
   glDeleteFramebuffers(1, &tfb);
   glDeleteTextures(1, &tex);
   glBindTexture(GL_TEXTURE_2D, tex_prev);
}

EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surf)
{
   if (!real_swap) {
      real_swap = dlsym(RTLD_NEXT, "eglSwapBuffers");
      dir = getenv("SWAPDUMP_DIR") ? getenv("SWAPDUMP_DIR") : "/tmp/swapdump";
      max_frames = getenv("SWAPDUMP_MAX") ? atoi(getenv("SWAPDUMP_MAX")) : 400;
      scale = getenv("SWAPDUMP_SCALE") ? atoi(getenv("SWAPDUMP_SCALE")) : 4;
      char p[512];
      snprintf(p, sizeof p, "%s/swaps.log", dir);
      logf = fopen(p, "a");
   }

   if (frame < max_frames) {
      EGLint w = 0, h = 0;
      eglQuerySurface(dpy, surf, EGL_WIDTH, &w);
      eglQuerySurface(dpy, surf, EGL_HEIGHT, &h);
      GLint fb = 0;
      glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      GLenum err0 = glGetError();
      unsigned char *buf = calloc((size_t)w * h, 4);
      /* The window's back buffer may have no CPU mapping (a KMS dumb
       * buffer on kbase): copy it on the GPU into a private texture and
       * read that back instead. */
      GLint tex_prev = 0;
      glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex_prev);
      GLuint tex, tfb;
      glGenTextures(1, &tex);
      glBindTexture(GL_TEXTURE_2D, tex);
      glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 0, 0, w, h, 0);
      glGenFramebuffers(1, &tfb);
      glBindFramebuffer(GL_FRAMEBUFFER, tfb);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
      glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf);
      GLenum err1 = glGetError();
      glBindFramebuffer(GL_FRAMEBUFFER, fb);
      glDeleteFramebuffers(1, &tfb);
      glDeleteTextures(1, &tex);
      glBindTexture(GL_TEXTURE_2D, tex_prev);

      int ow = w / scale, oh = h / scale;
      long sum = 0, black = 0, n = 0;
      unsigned char *out = malloc((size_t)ow * oh * 4);
      for (int y = 0; y < oh; y++)
         for (int x = 0; x < ow; x++) {
            unsigned char *s = buf + ((size_t)(y * scale) * w + x * scale) * 4;
            memcpy(out + ((size_t)y * ow + x) * 4, s, 4);
            sum += s[0] + s[1] + s[2];
            black += s[0] < 8 && s[1] < 8 && s[2] < 8;
            n++;
         }
      char p[512];
      snprintf(p, sizeof p, "%s/frame-%04d.rgba", dir, frame);
      FILE *f = fopen(p, "wb");
      if (f) {
         uint32_t hdr[3] = {0x31445753, (uint32_t)ow, (uint32_t)oh};
         fwrite(hdr, sizeof hdr, 1, f);
         fwrite(out, (size_t)ow * oh * 4, 1, f);
         fclose(f);
      }
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      if (logf) {
         fprintf(logf, "%04d t=%ld.%03ld surf=%p %dx%d fb=%d err=0x%x/0x%x mean=%.1f black=%.2f\n",
                 frame, (long)ts.tv_sec, ts.tv_nsec / 1000000, surf, w, h, fb, err0, err1,
                 n ? sum / (3.0 * n) : 0, n ? (double)black / n : 0);
         fflush(logf);
      }
      free(out);
      free(buf);
   }
   if (frame < max_frames)
      sample_images();
   frame++;
   return real_swap(dpy, surf);
}

/* Log every EGLImage mcompositor creates (it gets the entry point through
 * eglGetProcAddress, so wrap that too). */
#include <EGL/eglext.h>
static PFNEGLCREATEIMAGEKHRPROC real_create;
static __eglMustCastToProperFunctionPointerType (*real_gpa)(const char *);

static EGLImageKHR log_create(EGLDisplay d, EGLContext c, EGLenum target,
                              EGLClientBuffer buf, const EGLint *attrs)
{
   EGLImageKHR img = real_create(d, c, target, buf, attrs);
   if (img != EGL_NO_IMAGE_KHR) {
      int slot = nimgs < 16 ? nimgs++ : 15;
      if (slot == 15)
         memmove(imgs, imgs + 1, sizeof(imgs[0]) * 15);
      imgs[slot].img = img;
      imgs[slot].pix = (unsigned long)(uintptr_t)buf;
   }
   EGLint err = img == EGL_NO_IMAGE_KHR ? eglGetError() : EGL_SUCCESS;
   if (!logf) {
      char p[512];
      snprintf(p, sizeof p, "%s/swaps.log",
               getenv("SWAPDUMP_DIR") ? getenv("SWAPDUMP_DIR") : "/tmp/swapdump");
      logf = fopen(p, "a");
   }
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   if (logf) {
      fprintf(logf, "IMG t=%ld.%03ld target=0x%x buf=0x%lx -> %p err=0x%x (next frame %04d)\n",
              (long)ts.tv_sec, ts.tv_nsec / 1000000, target, (unsigned long)(uintptr_t)buf,
              img, err, frame);
      fflush(logf);
   }
   return img;
}

static void log_target(GLenum target, void *image)
{
   image_target(target, image);
   GLint tex = 0;
   glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
   unsigned long pix = 0;
   for (int i = 0; i < nimgs; i++)
      if (imgs[i].img == image)
         pix = imgs[i].pix;
   int slot = -1;
   for (int i = 0; i < ntexs; i++)
      if (texs[i].tex == (GLuint)tex)
         slot = i;
   if (slot < 0)
      slot = ntexs < 16 ? ntexs++ : 15;
   texs[slot].tex = tex;
   texs[slot].pix = pix;
   if (logf) {
      fprintf(logf, "BIND tex %d <- image %p (pixmap 0x%lx) err=0x%x\n", tex, image, pix, glGetError());
      fflush(logf);
   }
}

__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name)
{
   if (!real_gpa)
      real_gpa = dlsym(RTLD_NEXT, "eglGetProcAddress");
   __eglMustCastToProperFunctionPointerType f = real_gpa(name);
   if (f && !strcmp(name, "glEGLImageTargetTexture2DOES")) {
      image_target = (target_fn)f;
      return (__eglMustCastToProperFunctionPointerType)log_target;
   }
   if (f && !strcmp(name, "eglCreateImageKHR")) {
      real_create = (PFNEGLCREATEIMAGEKHRPROC)f;
      return (__eglMustCastToProperFunctionPointerType)log_create;
   }
   return f;
}

/* Which window does each named pixmap belong to? */
#include <X11/Xlib.h>
Pixmap XCompositeNameWindowPixmap(Display *dpy, Window win)
{
   static Pixmap (*real)(Display *, Window);
   if (!real)
      real = dlsym(RTLD_NEXT, "XCompositeNameWindowPixmap");
   Pixmap p = real(dpy, win);
   XWindowAttributes wa;
   int ok = XGetWindowAttributes(dpy, win, &wa);
   char *name = NULL;
   XFetchName(dpy, win, &name);
   if (logf) {
      fprintf(logf, "NAME win=0x%lx (%s) -> pixmap 0x%lx  %dx%d depth %d map %d\n", win,
              name ? name : "?", p, ok ? wa.width : -1, ok ? wa.height : -1,
              ok ? wa.depth : -1, ok ? wa.map_state : -1);
      fflush(logf);
   }
   if (name)
      XFree(name);
   return p;
}

/* Log shader compile/link failures (with source) and every program use
 * count, to spot effect shaders that do not build on Mesa. */
static void open_log(void)
{
   if (!logf) {
      char p[512];
      snprintf(p, sizeof p, "%s/swaps.log",
               getenv("SWAPDUMP_DIR") ? getenv("SWAPDUMP_DIR") : "/tmp/swapdump");
      logf = fopen(p, "a");
   }
}

void glCompileShader(GLuint sh)
{
   static void (*real)(GLuint);
   if (!real)
      real = dlsym(RTLD_NEXT, "glCompileShader");
   real(sh);
   GLint ok = 0;
   glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
   open_log();
   if (logf) {
      char info[2048] = "", src[8192] = "";
      glGetShaderInfoLog(sh, sizeof info, NULL, info);
      glGetShaderSource(sh, sizeof src, NULL, src);
      fprintf(logf, "SHADER %u compile %s %s\n%s\n--- end source\n", sh, ok ? "ok" : "FAILED", info, src);
      fflush(logf);
   }
}

void glLinkProgram(GLuint prog)
{
   static void (*real)(GLuint);
   if (!real)
      real = dlsym(RTLD_NEXT, "glLinkProgram");
   real(prog);
   GLint ok = 0;
   glGetProgramiv(prog, GL_LINK_STATUS, &ok);
   open_log();
   if (logf) {
      char info[2048] = "";
      glGetProgramInfoLog(prog, sizeof info, NULL, info);
      fprintf(logf, "PROGRAM %u link %s %s\n", prog, ok ? "ok" : "FAILED", info);
      fflush(logf);
   }
}

/* Uniform / program traffic, capped, to see what the effects feed their
 * shaders. */
static int ulines;
#define ULOG(...) do { open_log(); if (logf && ulines < 4000) { ulines++; fprintf(logf, __VA_ARGS__); fflush(logf); } } while (0)

GLint glGetUniformLocation(GLuint prog, const GLchar *name)
{
   static GLint (*real)(GLuint, const GLchar *);
   if (!real) real = dlsym(RTLD_NEXT, "glGetUniformLocation");
   GLint l = real(prog, name);
   ULOG("ULOC prog %u %s -> %d (frame %d)\n", prog, name, l, frame);
   return l;
}
void glUseProgram(GLuint prog)
{
   static void (*real)(GLuint);
   static GLuint last;
   if (!real) real = dlsym(RTLD_NEXT, "glUseProgram");
   if (prog != last) ULOG("USE %u (frame %d)\n", prog, frame);
   last = prog;
   real(prog);
}
void glUniform1f(GLint l, GLfloat v)
{
   static void (*real)(GLint, GLfloat);
   if (!real) real = dlsym(RTLD_NEXT, "glUniform1f");
   ULOG("U1f %d = %f (frame %d)\n", l, v, frame);
   real(l, v);
}
void glUniform1i(GLint l, GLint v)
{
   static void (*real)(GLint, GLint);
   if (!real) real = dlsym(RTLD_NEXT, "glUniform1i");
   ULOG("U1i %d = %d (frame %d)\n", l, v, frame);
   real(l, v);
}
void glUniform4f(GLint l, GLfloat a, GLfloat b, GLfloat c, GLfloat d)
{
   static void (*real)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
   if (!real) real = dlsym(RTLD_NEXT, "glUniform4f");
   ULOG("U4f %d = %f %f %f %f (frame %d)\n", l, a, b, c, d, frame);
   real(l, a, b, c, d);
}
void glUniform4fv(GLint l, GLsizei n, const GLfloat *v)
{
   static void (*real)(GLint, GLsizei, const GLfloat *);
   if (!real) real = dlsym(RTLD_NEXT, "glUniform4fv");
   ULOG("U4fv %d n%d = %f %f %f %f (frame %d)\n", l, n, v[0], v[1], v[2], v[3], frame);
   real(l, n, v);
}
void glUniform1fv(GLint l, GLsizei n, const GLfloat *v)
{
   static void (*real)(GLint, GLsizei, const GLfloat *);
   if (!real) real = dlsym(RTLD_NEXT, "glUniform1fv");
   ULOG("U1fv %d n%d = %f (frame %d)\n", l, n, v[0], frame);
   real(l, n, v);
}
