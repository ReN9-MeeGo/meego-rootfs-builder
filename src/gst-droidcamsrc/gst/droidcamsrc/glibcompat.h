/* Embedded mutexes/conditions as GLib >= 2.32 has them, on top of the GLib 2.28 that the
 * Harmattan SDK ships (the container runs a newer GLib, where these are plain wrappers). */
#ifndef __GLIB_COMPAT_H__
#define __GLIB_COMPAT_H__

#include <glib.h>

G_BEGIN_DECLS

#if GLIB_CHECK_VERSION(2, 32, 0)
typedef GMutex DcMutex;
typedef GRecMutex DcRecMutex;
typedef GCond DcCond;
#define dc_mutex_init(m) g_mutex_init (m)
#define dc_mutex_clear(m) g_mutex_clear (m)
#define dc_mutex_lock(m) g_mutex_lock (m)
#define dc_mutex_unlock(m) g_mutex_unlock (m)
#define dc_cond_init(c) g_cond_init (c)
#define dc_cond_clear(c) g_cond_clear (c)
#define dc_cond_signal(c) g_cond_signal (c)
#define dc_cond_broadcast(c) g_cond_broadcast (c)
#define dc_cond_wait(c, m) g_cond_wait (c, m)
#define dc_cond_wait_until(c, m, t) g_cond_wait_until (c, m, t)
#else
typedef struct { GMutex *m; } DcMutex;
typedef struct { GCond *c; } DcCond;
#define dc_mutex_init(x) ((x)->m = g_mutex_new ())
#define dc_mutex_clear(x) (g_mutex_free ((x)->m), (x)->m = NULL)
#define dc_mutex_lock(x) g_mutex_lock ((x)->m)
#define dc_mutex_unlock(x) g_mutex_unlock ((x)->m)
#define dc_cond_init(x) ((x)->c = g_cond_new ())
#define dc_cond_clear(x) (g_cond_free ((x)->c), (x)->c = NULL)
#define dc_cond_signal(x) g_cond_signal ((x)->c)
#define dc_cond_broadcast(x) g_cond_broadcast ((x)->c)
#define dc_cond_wait(x, mx) g_cond_wait ((x)->c, (mx)->m)
#endif

#ifndef G_VALUE_INIT
#define G_VALUE_INIT { 0, { { 0 } } }
#endif

G_END_DECLS

#endif
