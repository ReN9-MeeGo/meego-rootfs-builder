/*
 * Copyright (C) 2013 Jolla LTD.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public
 * License along with this library; if not, write to the
 * Free Software Foundation, Inc., 59 Temple Place - Suite 330,
 * Boston, MA 02111-1307, USA.
 */

#include <string.h>
#include <gst/video/video.h>

#include "gstcamerabufferpool.h"
#include "convert.h"

GST_DEBUG_CATEGORY_STATIC (droid_pool_debug);
#define GST_CAT_DEFAULT droid_pool_debug

#define DEFAULT_COUNT 2

GstCameraBufferPool *
gst_camera_buffer_pool_new (GstElement * src)
{
  GstCameraBufferPool *pool;

  GST_DEBUG_CATEGORY_INIT (droid_pool_debug, "droidcampool", 0,
      "Android camera viewfinder frames");

  pool = g_new0 (GstCameraBufferPool, 1);
  pool->refcount = 1;
  pool->src = src;
  dc_mutex_init (&pool->lock);
  dc_cond_init (&pool->cond);
  pool->app_queue = g_queue_new ();
  pool->count = DEFAULT_COUNT;
  pool->flushing = TRUE;
  pool->buffer_duration = GST_CLOCK_TIME_NONE;
  pool->orientation = -1;
  return pool;
}

GstCameraBufferPool *
gst_camera_buffer_pool_ref (GstCameraBufferPool * pool)
{
  g_atomic_int_inc (&pool->refcount);
  return pool;
}

void
gst_camera_buffer_pool_unref (GstCameraBufferPool * pool)
{
  if (!g_atomic_int_dec_and_test (&pool->refcount))
    return;

  gst_camera_buffer_pool_drain_app_queue (pool);
  g_queue_free (pool->app_queue);
  if (pool->caps)
    gst_caps_unref (pool->caps);
  dc_cond_clear (&pool->cond);
  dc_mutex_clear (&pool->lock);
  g_free (pool);
}

void
gst_camera_buffer_pool_set_input (GstCameraBufferPool * pool, gint width,
    gint height)
{
  GST_CAMERA_BUFFER_POOL_LOCK (pool);
  pool->in_width = width;
  pool->in_height = height;
  GST_CAMERA_BUFFER_POOL_UNLOCK (pool);
}

gboolean
gst_camera_buffer_pool_set_output (GstCameraBufferPool * pool, GstCaps * caps)
{
  GstStructure *s = gst_caps_get_structure (caps, 0);
  guint32 fourcc = 0;
  gint w = 0, h = 0;

  if (!gst_structure_get_fourcc (s, "format", &fourcc)
      || !gst_structure_get_int (s, "width", &w)
      || !gst_structure_get_int (s, "height", &h)
      || !droidcamsrc_frame_size (fourcc, w, h))
    return FALSE;

  GST_CAMERA_BUFFER_POOL_LOCK (pool);
  if (pool->caps)
    gst_caps_unref (pool->caps);
  pool->caps = gst_caps_ref (caps);
  pool->fourcc = fourcc;
  pool->width = w;
  pool->height = h;
  GST_CAMERA_BUFFER_POOL_UNLOCK (pool);
  return TRUE;
}

GstClockTime
gst_camera_buffer_pool_now (GstElement * src)
{
  GstClock *clock;
  GstClockTime ts = GST_CLOCK_TIME_NONE;

  GST_OBJECT_LOCK (src);
  clock = GST_ELEMENT_CLOCK (src);
  if (clock) {
    GstClockTime now = gst_clock_get_time (clock);
    if (now >= src->base_time)
      ts = now - src->base_time;
  }
  GST_OBJECT_UNLOCK (src);
  return ts;
}

GstBuffer *
gst_camera_buffer_pool_convert (GstCameraBufferPool * pool,
    const guint8 * data, gsize size)
{
  GstBuffer *buf;
  GstCaps *caps;
  gint in_w, in_h, w, h;
  guint32 fourcc;
  GstClockTime ts, dur;

  GST_CAMERA_BUFFER_POOL_LOCK (pool);
  if (pool->flushing || !pool->caps || !pool->in_width) {
    GST_CAMERA_BUFFER_POOL_UNLOCK (pool);
    return NULL;
  }
  caps = gst_caps_ref (pool->caps);
  in_w = pool->in_width;
  in_h = pool->in_height;
  fourcc = pool->fourcc;
  w = pool->width;
  h = pool->height;
  dur = pool->buffer_duration;
  GST_CAMERA_BUFFER_POOL_UNLOCK (pool);

  if (size < (gsize) in_w * in_h * 3 / 2) {
    GST_WARNING ("preview frame of %u bytes is short for %dx%d NV21",
        (guint) size, in_w, in_h);
    gst_caps_unref (caps);
    return NULL;
  }

  buf = gst_buffer_new_and_alloc (droidcamsrc_frame_size (fourcc, w, h));
  droidcamsrc_convert_nv21 (data, in_w, in_h, GST_BUFFER_DATA (buf), fourcc,
      w, h);
  gst_buffer_set_caps (buf, caps);
  gst_caps_unref (caps);

  ts = gst_camera_buffer_pool_now (pool->src);
  if (GST_CLOCK_TIME_IS_VALID (ts) && GST_CLOCK_TIME_IS_VALID (dur) && ts > dur)
    ts -= dur;
  GST_BUFFER_TIMESTAMP (buf) = ts;
  GST_BUFFER_DURATION (buf) = dur;
  return buf;
}

void
gst_camera_buffer_pool_push_frame (GstCameraBufferPool * pool,
    const guint8 * data, gsize size)
{
  GstBuffer *buf = gst_camera_buffer_pool_convert (pool, data, size);

  if (!buf)
    return;

  GST_CAMERA_BUFFER_POOL_LOCK (pool);
  if (pool->flushing) {
    GST_CAMERA_BUFFER_POOL_UNLOCK (pool);
    gst_buffer_unref (buf);
    return;
  }
  GST_BUFFER_OFFSET (buf) = pool->frames++;
  GST_BUFFER_OFFSET_END (buf) = pool->frames;
  g_queue_push_tail (pool->app_queue, buf);
  while (g_queue_get_length (pool->app_queue) > (guint) pool->count)
    gst_buffer_unref (GST_BUFFER (g_queue_pop_head (pool->app_queue)));
  dc_cond_signal (&pool->cond);
  GST_CAMERA_BUFFER_POOL_UNLOCK (pool);
}

GstBuffer *
gst_camera_buffer_pool_pop (GstCameraBufferPool * pool)
{
  GstBuffer *buf = NULL;

  GST_CAMERA_BUFFER_POOL_LOCK (pool);
  while (!pool->flushing && g_queue_is_empty (pool->app_queue))
    dc_cond_wait (&pool->cond, &pool->lock);
  if (!pool->flushing)
    buf = g_queue_pop_head (pool->app_queue);
  GST_CAMERA_BUFFER_POOL_UNLOCK (pool);
  return buf;
}

void
gst_camera_buffer_pool_unlock_app_queue (GstCameraBufferPool * pool)
{
  GST_CAMERA_BUFFER_POOL_LOCK (pool);
  dc_cond_broadcast (&pool->cond);
  GST_CAMERA_BUFFER_POOL_UNLOCK (pool);
}

void
gst_camera_buffer_pool_drain_app_queue (GstCameraBufferPool * pool)
{
  GST_CAMERA_BUFFER_POOL_LOCK (pool);
  while (!g_queue_is_empty (pool->app_queue))
    gst_buffer_unref (GST_BUFFER (g_queue_pop_head (pool->app_queue)));
  GST_CAMERA_BUFFER_POOL_UNLOCK (pool);
}

void
gst_camera_buffer_pool_clear (GstCameraBufferPool * pool)
{
  gst_camera_buffer_pool_drain_app_queue (pool);
}
