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

/* Viewfinder frames for the droidmedia backend: the HAL's NV21 preview callback frames,
 * scaled and converted to the negotiated raw format and queued for the vfsrc task.
 * (Upstream handed gralloc buffers to the HAL as a preview window instead.) */

#ifndef __GST_CAMERA_BUFFER_POOL_H__
#define __GST_CAMERA_BUFFER_POOL_H__

#include <gst/gst.h>
#include "glibcompat.h"

G_BEGIN_DECLS

typedef struct _GstCameraBufferPool GstCameraBufferPool;

/* One mutex guards the whole pool, including the queue the vfsrc task waits on. */
#define GST_CAMERA_BUFFER_POOL_LOCK(p) dc_mutex_lock (&(p)->lock)
#define GST_CAMERA_BUFFER_POOL_UNLOCK(p) dc_mutex_unlock (&(p)->lock)

struct _GstCameraBufferPool {
  volatile gint refcount;
  GstElement *src;

  DcMutex lock;
  DcCond cond;
  GQueue *app_queue;

  /* frames kept for a slow consumer; older ones are dropped */
  int count;

  /* HAL preview size (NV21) */
  gint in_width;
  gint in_height;

  /* negotiated output */
  GstCaps *caps;
  guint32 fourcc;
  gint width;
  gint height;

  guint64 frames;
  gboolean flushing;

  GstClockTime buffer_duration;
  int fps_n;
  int fps_d;
  int orientation;
};

GstCameraBufferPool *gst_camera_buffer_pool_new (GstElement * src);
GstCameraBufferPool *gst_camera_buffer_pool_ref (GstCameraBufferPool * pool);
void gst_camera_buffer_pool_unref (GstCameraBufferPool * pool);

/* HAL preview size, as the HAL reports it after set_parameters. */
void gst_camera_buffer_pool_set_input (GstCameraBufferPool * pool, gint width, gint height);
/* Output raw caps (fixed video/x-raw-yuv). */
gboolean gst_camera_buffer_pool_set_output (GstCameraBufferPool * pool, GstCaps * caps);

/* Converts one NV21 preview frame to the output caps; NULL while flushing. */
GstBuffer *gst_camera_buffer_pool_convert (GstCameraBufferPool * pool, const guint8 * data,
    gsize size);
/* From the preview callback: converts one NV21 frame and queues it. */
void gst_camera_buffer_pool_push_frame (GstCameraBufferPool * pool, const guint8 * data,
    gsize size);

/* Waits for a frame; NULL once the pool is flushing. */
GstBuffer *gst_camera_buffer_pool_pop (GstCameraBufferPool * pool);

void gst_camera_buffer_pool_unlock_app_queue (GstCameraBufferPool * pool);
void gst_camera_buffer_pool_drain_app_queue (GstCameraBufferPool * pool);
void gst_camera_buffer_pool_clear (GstCameraBufferPool * pool);

/* Running time of src's clock now, or GST_CLOCK_TIME_NONE. */
GstClockTime gst_camera_buffer_pool_now (GstElement * src);

G_END_DECLS

#endif /* __GST_CAMERA_BUFFER_POOL_H__  */
