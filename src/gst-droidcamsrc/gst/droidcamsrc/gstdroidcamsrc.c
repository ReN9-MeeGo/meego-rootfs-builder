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

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif /* HAVE_CONFIG_H */

#include "gstdroidcamsrc.h"
#include "convert.h"

#ifndef GST_USE_UNSTABLE_API
#define GST_USE_UNSTABLE_API
#include <gst/basecamerabinsrc/gstbasecamerasrc.h>
#undef GST_USE_UNSTABLE_API
#endif /* GST_USE_UNSTABLE_API */
#include <stdlib.h>
#include <string.h>
#include "cameraparams.h"
#include <gst/video/video.h>
#include "enums.h"
#include "gstvfsrcpad.h"
#include "gstimgsrcpad.h"
#include "gstvidsrcpad.h"
#include "gstphotoiface.h"

#define DEFAULT_CAMERA_DEVICE         0
#define DEFAULT_MODE                  MODE_IMAGE
#define DEFAULT_VIDEO_METADATA        TRUE
#define DEFAULT_IMAGE_NOISE_REDUCTION TRUE
#define DEFAULT_MAX_ZOOM              10.0
#define DEFAULT_VIDEO_TORCH           FALSE

GST_DEBUG_CATEGORY_STATIC (droidcam_debug);
#define GST_CAT_DEFAULT droidcam_debug

static GstStaticPadTemplate vfsrc_template =
GST_STATIC_PAD_TEMPLATE (GST_BASE_CAMERA_SRC_VIEWFINDER_PAD_NAME,
    GST_PAD_SRC,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS ("video/x-raw-yuv, format = (fourcc) "
        DROIDCAMSRC_RAW_FORMATS ", "
        "framerate = (fraction) [ 0, MAX ], "
        "width = (int) [ 1, MAX ], height = (int) [ 1, MAX ], "
        "orientation-angle = {-1, 0, 90, 180, 270}"));

static GstStaticPadTemplate imgsrc_template =
GST_STATIC_PAD_TEMPLATE (GST_BASE_CAMERA_SRC_IMAGE_PAD_NAME,
    GST_PAD_SRC,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS ("image/jpeg, "
        "framerate = (fraction) [ 0, MAX ], "
        "width = (int) [ 1, MAX ], height = (int) [ 1, MAX ]"));

static GstStaticPadTemplate vidsrc_template =
GST_STATIC_PAD_TEMPLATE (GST_BASE_CAMERA_SRC_VIDEO_PAD_NAME,
    GST_PAD_SRC,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS ("video/x-raw-yuv, format = (fourcc) "
        DROIDCAMSRC_RAW_FORMATS ", "
        "framerate = (fraction) [ 0, MAX ], "
        "width = (int) [ 1, MAX ], height = (int) [ 1, MAX ] "));

static void gst_droid_cam_src_finalize (GObject * object);
static void gst_droid_cam_src_get_property (GObject * object, guint prop_id,
    GValue * value, GParamSpec * pspec);
static void gst_droid_cam_src_set_property (GObject * object, guint prop_id,
    const GValue * value, GParamSpec * pspec);

static GstStateChangeReturn gst_droid_cam_src_change_state (GstElement *
    element, GstStateChange transition);
static gboolean gst_droid_cam_src_send_event (GstElement * element,
    GstEvent * event);
static const GstQueryType *gst_droid_cam_src_get_query_types (GstElement *
    element);
static gboolean gst_droid_cam_src_query (GstElement * element,
    GstQuery * query);

static gboolean gst_droid_cam_src_setup_pipeline (GstDroidCamSrc * src);
static gboolean gst_droid_cam_src_set_callbacks (GstDroidCamSrc * src);
static gboolean gst_droid_cam_src_set_camera_params (GstDroidCamSrc * src);
static gboolean gst_droid_cam_src_open_segment (GstDroidCamSrc * src,
    GstPad * pad);
static void gst_droid_cam_src_update_segment (GstDroidCamSrc * src,
    GstBuffer * buffer);
static void gst_droid_cam_src_tear_down_pipeline (GstDroidCamSrc * src);
static gboolean gst_droid_cam_src_probe_camera (GstDroidCamSrc * src);

static gboolean gst_droid_cam_src_start_pipeline (GstDroidCamSrc * src);
static void gst_droid_cam_src_stop_pipeline (GstDroidCamSrc * src);

static void gst_droid_cam_src_start_capture (GstDroidCamSrc * src);
static void gst_droid_cam_src_stop_capture (GstDroidCamSrc * src);

static gboolean gst_droid_cam_src_flush_buffers (GstDroidCamSrc * src);
static gboolean gst_droid_cam_src_start_image_capture_unlocked (GstDroidCamSrc *
    src);
static gboolean gst_droid_cam_src_start_video_capture_unlocked (GstDroidCamSrc *
    src);
static void gst_droid_cam_src_stop_video_capture (GstDroidCamSrc * src);
static void gst_droid_cam_src_apply_image_noise_reduction (GstDroidCamSrc *
    src);

static void gst_droid_cam_src_shutter_cb (void *user);
static void gst_droid_cam_src_focus_cb (void *user, int arg);
static void gst_droid_cam_src_focus_move_cb (void *user, int arg);
static void gst_droid_cam_src_error_cb (void *user, int arg);
static void gst_droid_cam_src_compressed_image_cb (void *user,
    DroidMediaData * mem);
static void gst_droid_cam_src_preview_frame_cb (void *user,
    DroidMediaData * mem);

static void gst_droid_cam_src_handle_compressed_image (GstDroidCamSrc * src,
    DroidMediaData * mem);
static void gst_droid_cam_src_close_camera (GstDroidCamSrc * src);

static gboolean gst_droid_cam_src_finish_capture (GstDroidCamSrc * src);
static void gst_droid_cam_src_update_max_zoom (GstDroidCamSrc * src);

#if 0
static void gst_droid_cam_src_set_recording_hint (GstDroidCamSrc * src,
    gboolean apply);
#endif

static void gst_droid_cam_src_send_capture_start (GstDroidCamSrc * src);
static void gst_droid_cam_src_send_capture_end (GstDroidCamSrc * src);
static void gst_droid_cam_src_boilerplate_init (GType type);
static void gst_droid_cam_src_send_message (GstDroidCamSrc * src,
    const gchar * msg_name, int status);
static void gst_droid_cam_src_adjust_video_torch (GstDroidCamSrc * src);
static gboolean gst_droid_cam_src_handle_roi_event (GstDroidCamSrc * src,
    GstEvent * event);

GST_BOILERPLATE_FULL (GstDroidCamSrc, gst_droid_cam_src, GstBin,
    GST_TYPE_BIN, gst_droid_cam_src_boilerplate_init);

enum
{
  /* action signals */
  START_CAPTURE_SIGNAL,
  STOP_CAPTURE_SIGNAL,
  /* emit signals */
  LAST_SIGNAL
};

static guint droidcamsrc_signals[LAST_SIGNAL];

typedef struct
{
  guint x;
  guint y;
  guint w;
  guint h;
  guint p;
} RoiEntry;

static void
gst_droid_cam_src_boilerplate_init (GType type)
{
  GST_DEBUG_CATEGORY_INIT (droidcam_debug, "droidcam", 0,
      "Android camera source");

  gst_photo_iface_init (type);
}

static void
gst_droid_cam_src_base_init (gpointer gclass)
{
  GstElementClass *element_class = GST_ELEMENT_CLASS (gclass);

  gst_element_class_set_details_simple (element_class,
      "Android camera source",
      "Source/Video/Device",
      "Android camera HAL source",
      "Mohammed Hassan <mohammed.hassan@jollamobile.com>");

  gst_element_class_add_pad_template (element_class,
      gst_static_pad_template_get (&vfsrc_template));

  gst_element_class_add_pad_template (element_class,
      gst_static_pad_template_get (&imgsrc_template));

  gst_element_class_add_pad_template (element_class,
      gst_static_pad_template_get (&vidsrc_template));
}

static void
gst_droid_cam_src_class_init (GstDroidCamSrcClass * klass)
{
  GObjectClass *gobject_class = (GObjectClass *) klass;
  GstElementClass *element_class = (GstElementClass *) klass;
  GstDroidCamSrcClass *droidcamsrc_class = (GstDroidCamSrcClass *) klass;

  droidcamsrc_class->set_camera_params = gst_droid_cam_src_set_camera_params;
  droidcamsrc_class->open_segment = gst_droid_cam_src_open_segment;
  droidcamsrc_class->update_segment = gst_droid_cam_src_update_segment;

  gobject_class->finalize = gst_droid_cam_src_finalize;
  gobject_class->get_property = gst_droid_cam_src_get_property;
  gobject_class->set_property = gst_droid_cam_src_set_property;

  element_class->change_state =
      GST_DEBUG_FUNCPTR (gst_droid_cam_src_change_state);
  element_class->send_event = GST_DEBUG_FUNCPTR (gst_droid_cam_src_send_event);
  element_class->get_query_types =
      GST_DEBUG_FUNCPTR (gst_droid_cam_src_get_query_types);
  element_class->query = GST_DEBUG_FUNCPTR (gst_droid_cam_src_query);

  g_object_class_install_property (gobject_class, PROP_CAMERA_DEVICE,
      g_param_spec_enum ("camera-device", "Camera device",
          "Defines which camera device should be used",
          GST_TYPE_DROID_CAM_SRC_CAMERA_DEVICE,
          DEFAULT_CAMERA_DEVICE, G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_MODE,
      g_param_spec_enum ("mode", "Mode",
          "The capture mode (still image capture or video recording)",
          gst_camerabin_mode_get_type (),
          DEFAULT_MODE, G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_READY_FOR_CAPTURE,
      g_param_spec_boolean ("ready-for-capture", "Ready for capture",
          "Element is ready for starting another capture",
          TRUE, G_PARAM_READABLE | G_PARAM_STATIC_STRINGS));

  /* TODO: We should negotiate that via caps negotiation */
  g_object_class_install_property (gobject_class, PROP_VIDEO_METADATA,
      g_param_spec_boolean ("video-metadata", "Video metadata",
          "Set output mode for video data",
          DEFAULT_VIDEO_METADATA, G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_SENSOR_MOUNT_ANGLE,
      g_param_spec_enum ("sensor-mount-angle", "Sensor mount angle",
          "The orientation angle of camera sensor relative to the natural display orientation.",
          GST_TYPE_DROID_CAM_SRC_SENSOR_MOUNT_ANGLE,
          GST_DROID_CAM_SRC_SENSOR_MOUNT_ANGLE_UNKNOWN,
          G_PARAM_READABLE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_IMAGE_NOISE_REDUCTION,
      g_param_spec_boolean ("image-noise-reduction", "Image noise reduction",
          "HAL specific noise reduction for captured images",
          DEFAULT_IMAGE_NOISE_REDUCTION,
          G_PARAM_READABLE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_MAX_ZOOM,
      g_param_spec_float ("max-zoom", "Maximum zoom level (note: may change "
          "depending on resolution/implementation)",
          "Digital zoom factor", 1.0f, G_MAXFLOAT,
          DEFAULT_MAX_ZOOM, G_PARAM_READABLE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_VIDEO_TORCH,
      g_param_spec_boolean ("video-torch", "Video torch",
          "Sets torch light on or off for video recording",
          DEFAULT_VIDEO_TORCH, G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  gst_photo_iface_add_properties (gobject_class);

  droidcamsrc_signals[START_CAPTURE_SIGNAL] =
      g_signal_new_class_handler ("start-capture",
      G_TYPE_FROM_CLASS (klass),
      G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION,
      G_CALLBACK (gst_droid_cam_src_start_capture),
      NULL, NULL, g_cclosure_marshal_VOID__VOID, G_TYPE_NONE, 0);

  droidcamsrc_signals[STOP_CAPTURE_SIGNAL] =
      g_signal_new_class_handler ("stop-capture",
      G_TYPE_FROM_CLASS (klass),
      G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION,
      G_CALLBACK (gst_droid_cam_src_stop_capture),
      NULL, NULL, g_cclosure_marshal_VOID__VOID, G_TYPE_NONE, 0);
}

static void
gst_droid_cam_src_init (GstDroidCamSrc * src, GstDroidCamSrcClass * gclass)
{
  GST_OBJECT_FLAG_SET (src, GST_ELEMENT_IS_SOURCE);

  src->dev = NULL;
  src->video_pool = NULL;
  src->user_camera_device = DEFAULT_CAMERA_DEVICE;
  src->camera_device = DEFAULT_CAMERA_DEVICE;
  src->mode = DEFAULT_MODE;
  src->video_metadata = DEFAULT_VIDEO_METADATA;
  src->pool = NULL;
  src->camera_params = NULL;
  src->events = NULL;
  src->settings = gst_camera_settings_new ();
  src->image_noise_reduction = DEFAULT_IMAGE_NOISE_REDUCTION;
  src->max_zoom = DEFAULT_MAX_ZOOM;
  src->video_torch = DEFAULT_VIDEO_TORCH;
  src->min_ev_comp = 0;
  src->max_ev_comp = 0;
  src->ev_comp_step = 0.0;

  gst_segment_init (&src->segment, GST_FORMAT_TIME);

  src->capturing = FALSE;
  dc_mutex_init (&src->capturing_mutex);

  src->image_renegotiate = TRUE;
  src->video_renegotiate = TRUE;

  dc_mutex_init (&src->params_lock);

  dc_mutex_init (&src->img_lock);
  dc_cond_init (&src->img_cond);
  src->img_task_running = FALSE;
  src->img_queue = g_queue_new ();

  src->video_task_running = FALSE;
  dc_mutex_init (&src->video_lock);
  dc_cond_init (&src->video_cond);
  src->video_queue = g_queue_new ();

  src->pushed_video_frames = 0;
  dc_mutex_init (&src->pushed_video_frames_lock);
  dc_cond_init (&src->pushed_video_frames_cond);

  src->video_capture_status = VIDEO_CAPTURE_STOPPED;
  dc_mutex_init (&src->video_capture_status_lock);
  dc_cond_init (&src->video_capture_status_cond);

  src->num_video_frames = 0;
  dc_mutex_init (&src->num_video_frames_lock);
  dc_cond_init (&src->num_video_frames_cond);

  src->device_info[0].orientation =
      GST_DROID_CAM_SRC_SENSOR_MOUNT_ANGLE_UNKNOWN;
  src->device_info[0].id = -1;
  src->device_info[1].orientation =
      GST_DROID_CAM_SRC_SENSOR_MOUNT_ANGLE_UNKNOWN;
  src->device_info[1].id = -1;

  gst_photo_iface_init_settings (src);

  src->vfsrc = gst_vf_src_pad_new (&vfsrc_template,
      GST_BASE_CAMERA_SRC_VIEWFINDER_PAD_NAME);
  gst_element_add_pad (GST_ELEMENT (src), src->vfsrc);

  src->imgsrc = gst_img_src_pad_new (&imgsrc_template,
      GST_BASE_CAMERA_SRC_IMAGE_PAD_NAME);
  gst_element_add_pad (GST_ELEMENT (src), src->imgsrc);

  src->vidsrc = gst_vid_src_pad_new (&vidsrc_template,
      GST_BASE_CAMERA_SRC_VIDEO_PAD_NAME);
  gst_element_add_pad (GST_ELEMENT (src), src->vidsrc);
}

static void
gst_droid_cam_src_finalize (GObject * object)
{
  GstDroidCamSrc *src = GST_DROID_CAM_SRC (object);

  if (src->events) {
    g_list_foreach (src->events, (GFunc) gst_event_unref, NULL);
    g_list_free (src->events);
    src->events = NULL;
  }

  dc_mutex_clear (&src->params_lock);

  dc_mutex_clear (&src->capturing_mutex);

  dc_mutex_clear (&src->img_lock);
  dc_cond_clear (&src->img_cond);

  g_queue_foreach (src->img_queue, (GFunc) gst_buffer_unref, NULL);
  g_queue_free (src->img_queue);

  dc_mutex_clear (&src->video_lock);
  dc_cond_clear (&src->video_cond);
  g_queue_free (src->video_queue);

  dc_mutex_clear (&src->pushed_video_frames_lock);
  dc_cond_clear (&src->pushed_video_frames_cond);

  dc_mutex_clear (&src->video_capture_status_lock);
  dc_cond_clear (&src->video_capture_status_cond);

  dc_cond_clear (&src->num_video_frames_cond);
  dc_mutex_clear (&src->num_video_frames_lock);

  gst_camera_settings_destroy (src->settings);
  src->settings = NULL;

  G_OBJECT_CLASS (parent_class)->finalize (object);
}

static void
gst_droid_cam_src_get_property (GObject * object, guint prop_id,
    GValue * value, GParamSpec * pspec)
{
  GstDroidCamSrc *src = GST_DROID_CAM_SRC (object);

  if (gst_photo_iface_get_property (src, prop_id, value, pspec)) {
    return;
  }

  switch (prop_id) {
    case PROP_CAMERA_DEVICE:
      g_value_set_enum (value, src->camera_device);
      break;

    case PROP_MODE:
      g_value_set_enum (value, src->mode);
      break;

    case PROP_VIDEO_METADATA:
      g_value_set_boolean (value, src->video_metadata);
      break;

    case PROP_READY_FOR_CAPTURE:
      g_value_set_boolean (value, !src->capturing);
      break;

    case PROP_SENSOR_MOUNT_ANGLE:
      g_value_set_enum (value,
          src->device_info[src->camera_device].orientation);
      break;

    case PROP_IMAGE_NOISE_REDUCTION:
      g_value_set_boolean (value, src->image_noise_reduction);
      break;

    case PROP_MAX_ZOOM:
      g_value_set_float (value, src->max_zoom);
      break;

    case PROP_VIDEO_TORCH:
      g_value_set_boolean (value, src->video_torch);
      break;

    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
  }
}

static void
gst_droid_cam_src_set_property (GObject * object, guint prop_id,
    const GValue * value, GParamSpec * pspec)
{
  GstDroidCamSrc *src = GST_DROID_CAM_SRC (object);

  if (gst_photo_iface_set_property (src, prop_id, value, pspec)) {
    return;
  }

  switch (prop_id) {
    case PROP_CAMERA_DEVICE:
      src->user_camera_device = g_value_get_enum (value);
      if (!src->dev) {
        src->camera_device = src->user_camera_device;
      }

      break;

    case PROP_MODE:
      src->mode = g_value_get_enum (value);
      gst_photo_iface_update_focus_mode (src);
      gst_droid_cam_src_apply_image_noise_reduction (src);
      gst_droid_cam_src_adjust_video_torch (src);
#if 0
      gst_droid_cam_src_set_recording_hint (src, TRUE);
#endif
      break;

    case PROP_VIDEO_METADATA:
      src->video_metadata = g_value_get_boolean (value);
      break;

    case PROP_IMAGE_NOISE_REDUCTION:
      src->image_noise_reduction = g_value_get_boolean (value);
      gst_droid_cam_src_apply_image_noise_reduction (src);
      break;

    case PROP_VIDEO_TORCH:
      src->video_torch = g_value_get_boolean (value);
      gst_droid_cam_src_adjust_video_torch (src);
      break;

    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
  }
}

static gboolean
gst_droid_cam_src_setup_pipeline (GstDroidCamSrc * src)
{
  int id;
  gchar *params = NULL;

  GST_DEBUG_OBJECT (src, "setup pipeline for camera %d", src->camera_device);

  src->camera_device = src->user_camera_device;

  id = src->device_info[src->camera_device].id;
  if (id == -1) {
    GST_ELEMENT_ERROR (src, LIBRARY, INIT,
        ("failed to open camera device %d because it's not been detected",
            src->camera_device), (NULL));
    goto cleanup;
  }

  src->dev = droid_media_camera_connect (id);
  if (!src->dev) {
    GST_ELEMENT_ERROR (src, LIBRARY, INIT,
        ("failed to open camera device %d", src->camera_device), (NULL));
    goto cleanup;
  }

  dc_mutex_lock (&src->params_lock);
  params = droid_media_camera_get_parameters (src->dev);
  if (params) {
    src->camera_params = camera_params_from_string (params);
    free (params);
  }
  dc_mutex_unlock (&src->params_lock);

  if (!src->camera_params) {
    GST_ELEMENT_ERROR (src, LIBRARY, INIT,
        ("failed to read camera parameters"), (NULL));
    goto cleanup;
  }

  gst_photo_iface_init_ev_comp (src);
  gst_photo_iface_settings_to_params (src);

  /* TODO: If we end up with a device with 1 camera then this will break. */
  if (src->camera_device == 0) {
    gst_droid_cam_src_apply_image_noise_reduction (src);
    gst_droid_cam_src_adjust_video_torch (src);
  }

  if (!gst_droid_cam_src_set_callbacks (src)) {
    goto cleanup;
  }

  GST_CAMERA_BUFFER_POOL_LOCK (src->pool);
  src->pool->orientation = src->device_info[src->camera_device].orientation;
  GST_CAMERA_BUFFER_POOL_UNLOCK (src->pool);

  return TRUE;

cleanup:
  gst_droid_cam_src_close_camera (src);
  return FALSE;
}

static gboolean
gst_droid_cam_src_probe_camera (GstDroidCamSrc * src)
{
  int num_of_cameras;
  DroidMediaCameraInfo info;
  int x;

  GST_DEBUG_OBJECT (src, "probe camera");

  if (!droid_media_init ()) {
    GST_ELEMENT_ERROR (src, LIBRARY, INIT, ("Could not initialize droidmedia"),
        (NULL));
    goto cleanup;
  }

  droid_media_camera_constants_init (&src->c);

  src->pool = gst_camera_buffer_pool_new (GST_ELEMENT (src));
  src->video_pool = gst_camera_buffer_pool_new (GST_ELEMENT (src));

  num_of_cameras = droid_media_camera_get_number_of_cameras ();
  GST_INFO_OBJECT (src, "number of cameras: %d", num_of_cameras);

  if (num_of_cameras <= 0) {
    GST_ELEMENT_ERROR (src, LIBRARY, INIT, ("no cameras found"), (NULL));
    goto cleanup;
  }

  for (x = 0; x < num_of_cameras; x++) {
    int dev;
    if (!droid_media_camera_get_info (&info, x)) {
      GST_WARNING_OBJECT (src, "Error getting camera %d info", x);
      continue;
    }

    if (info.facing == DROID_MEDIA_CAMERA_FACING_BACK) {
      dev = 0;
    } else if (info.facing == DROID_MEDIA_CAMERA_FACING_FRONT) {
      dev = 1;
    } else {
      GST_WARNING_OBJECT (src, "Unknown camera %d", x);
      continue;
    }

    /* first camera of each facing wins; phones list extra lenses after them */
    if (src->device_info[dev].id != -1)
      continue;

    src->device_info[dev].id = x;
    src->device_info[dev].orientation = info.orientation;

    GST_INFO_OBJECT (src, "camera %d with orientation %d", x, info.orientation);
  }

  g_object_notify (G_OBJECT (src), "sensor-mount-angle");

  return TRUE;

cleanup:
  gst_droid_cam_src_tear_down_pipeline (src);
  return FALSE;
}

/* Closes the camera; the pools and the probe results stay. */
static void
gst_droid_cam_src_close_camera (GstDroidCamSrc * src)
{
  if (src->dev) {
    droid_media_camera_disconnect (src->dev);
    src->dev = NULL;
  }

  GST_OBJECT_LOCK (src);
  if (src->camera_params) {
    camera_params_free (src->camera_params);
    src->camera_params = NULL;
  }
  GST_OBJECT_UNLOCK (src);
}

static void
gst_droid_cam_src_tear_down_pipeline (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "tear down pipeline");

  gst_droid_cam_src_close_camera (src);

  if (src->pool) {
    gst_camera_buffer_pool_unref (src->pool);
    src->pool = NULL;
  }

  if (src->video_pool) {
    gst_camera_buffer_pool_unref (src->video_pool);
    src->video_pool = NULL;
  }

  src->device_info[0].id = -1;
  src->device_info[1].id = -1;
}

static gboolean
gst_droid_cam_src_set_callbacks (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "set callbacks");

  memset (&src->callbacks, 0, sizeof (src->callbacks));
  src->callbacks.shutter_cb = gst_droid_cam_src_shutter_cb;
  src->callbacks.focus_cb = gst_droid_cam_src_focus_cb;
  src->callbacks.focus_move_cb = gst_droid_cam_src_focus_move_cb;
  src->callbacks.error_cb = gst_droid_cam_src_error_cb;
  src->callbacks.compressed_image_cb = gst_droid_cam_src_compressed_image_cb;
  src->callbacks.preview_frame_cb = gst_droid_cam_src_preview_frame_cb;
  droid_media_camera_set_callbacks (src->dev, &src->callbacks, src);

  /* The preview reaches us as NV21 copies, not as gralloc buffers. */
  droid_media_camera_set_preview_callback_flags (src->dev,
      src->c.CAMERA_FRAME_CALLBACK_FLAG_CAMERA);

  return TRUE;
}

void
gst_droid_cam_src_update_preview_size (GstDroidCamSrc * src)
{
  gchar *params;
  struct camera_params *p;
  int w = 0, h = 0;

  if (!src->dev)
    return;

  dc_mutex_lock (&src->params_lock);
  params = droid_media_camera_get_parameters (src->dev);
  dc_mutex_unlock (&src->params_lock);
  if (!params)
    return;

  p = camera_params_from_string (params);
  free (params);
  if (camera_params_get_size (p, "preview-size", &w, &h) && w > 0 && h > 0) {
    GST_DEBUG_OBJECT (src, "HAL preview size is %dx%d", w, h);
    gst_camera_buffer_pool_set_input (src->pool, w, h);
    gst_camera_buffer_pool_set_input (src->video_pool, w, h);
  }
  camera_params_free (p);
}

static gboolean
gst_droid_cam_src_set_camera_params (GstDroidCamSrc * src)
{
  int err;
  gchar *params;
  gboolean ret = TRUE;

  // TODO: locking

  GST_DEBUG_OBJECT (src, "set params");

  if (!src->dev || !src->camera_params) {
    /* applied when the camera opens */
    return TRUE;
  }

  GST_OBJECT_LOCK (src);
  params = camera_params_to_string (src->camera_params);
  GST_OBJECT_UNLOCK (src);

  dc_mutex_lock (&src->params_lock);
  err = droid_media_camera_set_parameters (src->dev, params) ? 0 : -1;
  free (params);
  dc_mutex_unlock (&src->params_lock);

  if (err != 0) {
    GST_ELEMENT_ERROR (src, LIBRARY, INIT,
        ("Could not set camera parameters: %d", err), (NULL));
    ret = FALSE;
  }

  return ret;
}

static gboolean
gst_droid_cam_src_open_segment (GstDroidCamSrc * src, GstPad * pad)
{
  GstEvent *event;

  GST_DEBUG_OBJECT (src, "open segment");

  event = gst_event_new_new_segment_full (FALSE,
      src->segment.rate, src->segment.applied_rate, src->segment.format,
      src->segment.start, src->segment.duration, src->segment.time);

  return gst_pad_push_event (pad, event);
}

static void
gst_droid_cam_src_update_segment (GstDroidCamSrc * src, GstBuffer * buffer)
{
  gint64 position;

  GST_LOG_OBJECT (src, "update segment");

  position = GST_BUFFER_TIMESTAMP (buffer) + GST_BUFFER_DURATION (buffer);

  GST_OBJECT_LOCK (src);
  gst_segment_set_last_stop (&src->segment, src->segment.format, position);
  GST_OBJECT_UNLOCK (src);
}

static GstStateChangeReturn
gst_droid_cam_src_change_state (GstElement * element, GstStateChange transition)
{
  GstDroidCamSrc *src = GST_DROID_CAM_SRC (element);
  GstStateChangeReturn ret = GST_STATE_CHANGE_SUCCESS;
  gboolean no_preroll = FALSE;

  GST_DEBUG_OBJECT (src, "State change: %s -> %s",
      gst_element_state_get_name (GST_STATE_TRANSITION_CURRENT (transition)),
      gst_element_state_get_name (GST_STATE_TRANSITION_NEXT (transition)));

  switch (transition) {
    case GST_STATE_CHANGE_NULL_TO_READY:
      if (!gst_droid_cam_src_probe_camera (src)) {
        ret = GST_STATE_CHANGE_FAILURE;
      }

      break;

    case GST_STATE_CHANGE_READY_TO_PAUSED:
      if (!gst_droid_cam_src_setup_pipeline (src)) {
        ret = GST_STATE_CHANGE_FAILURE;
      } else {
        no_preroll = TRUE;
      }

      break;

    case GST_STATE_CHANGE_PAUSED_TO_PLAYING:
      if (!gst_droid_cam_src_start_pipeline (src)) {
        ret = GST_STATE_CHANGE_FAILURE;
      }

      break;

    default:
      break;
  }

  if (ret == GST_STATE_CHANGE_FAILURE) {
    goto out;
  }

  ret = GST_ELEMENT_CLASS (parent_class)->change_state (element, transition);
  if (ret == GST_STATE_CHANGE_FAILURE) {
    /* We cannot exit here because we still need to handle state change below. */

    GST_DEBUG_OBJECT (src, "parent failed state transition");
  }

  switch (transition) {
    case GST_STATE_CHANGE_PLAYING_TO_PAUSED:
      dc_mutex_lock (&src->capturing_mutex);

      if (src->mode == MODE_VIDEO && src->capturing) {
        GST_WARNING_OBJECT (src, "video capture still running running");
        dc_mutex_unlock (&src->capturing_mutex);
        gst_droid_cam_src_stop_video_capture (src);
      } else {
        dc_mutex_unlock (&src->capturing_mutex);
      }

      gst_droid_cam_src_stop_pipeline (src);
      no_preroll = TRUE;
      break;

    case GST_STATE_CHANGE_PAUSED_TO_READY:
      src->image_renegotiate = TRUE;
      src->video_renegotiate = TRUE;
      /* TODO: is this the right thing to do? */
      /* TODO: do we need locking here? */
      src->capturing = FALSE;
      gst_segment_init (&src->segment, GST_FORMAT_TIME);
      /* reopened on READY->PAUSED, possibly as the other camera */
      gst_droid_cam_src_close_camera (src);
      break;

    case GST_STATE_CHANGE_READY_TO_NULL:
      gst_droid_cam_src_tear_down_pipeline (src);
      break;

    default:
      break;
  }

  if (no_preroll && ret == GST_STATE_CHANGE_SUCCESS) {
    ret = GST_STATE_CHANGE_NO_PREROLL;
  }

out:
  GST_DEBUG_OBJECT (src, "State_change return: %s",
      gst_element_state_change_return_get_name (ret));
  return ret;
}

static gboolean
gst_droid_cam_src_send_event (GstElement * element, GstEvent * event)
{
  GstDroidCamSrc *src = GST_DROID_CAM_SRC (element);
  gboolean ret = FALSE;

  GST_DEBUG_OBJECT (src, "send event (%p) %" GST_PTR_FORMAT, event, event);

  switch (GST_EVENT_TYPE (event)) {
    case GST_EVENT_FLUSH_START:
    case GST_EVENT_FLUSH_STOP:
    case GST_EVENT_NEWSEGMENT:
    case GST_EVENT_QOS:
    case GST_EVENT_NAVIGATION:
    case GST_EVENT_LATENCY:
    case GST_EVENT_SEEK:
    case GST_EVENT_STEP:
    case GST_EVENT_BUFFERSIZE:
    case GST_EVENT_SINK_MESSAGE:
      break;

    case GST_EVENT_EOS:
      GST_CAMERA_BUFFER_POOL_LOCK (src->pool);
      src->pool->flushing = TRUE;
      GST_CAMERA_BUFFER_POOL_UNLOCK (src->pool);

      gst_camera_buffer_pool_unlock_app_queue (src->pool);

      GST_PAD_STREAM_LOCK (src->vfsrc);
      gst_pad_pause_task (src->vfsrc);
      GST_PAD_STREAM_UNLOCK (src->vfsrc);

      ret = gst_pad_push_event (src->vfsrc, event);

      GST_DEBUG_OBJECT (src, "pushing event %p", event);

      event = NULL;
      ret = TRUE;

      break;

    case GST_EVENT_CUSTOM_UPSTREAM:{
      const GstStructure *s = gst_event_get_structure (event);
      if (s && gst_structure_has_name (s, "regions-of-interest")) {
        GST_INFO_OBJECT (src, "Got ROI event %p" GST_PTR_FORMAT, s);
        ret = gst_droid_cam_src_handle_roi_event (src, event);
        event = NULL;
        break;
      }
    }

    case GST_EVENT_CUSTOM_DOWNSTREAM:
    case GST_EVENT_UNKNOWN:
    case GST_EVENT_TAG:
    case GST_EVENT_CUSTOM_DOWNSTREAM_OOB:
    case GST_EVENT_CUSTOM_BOTH:
    case GST_EVENT_CUSTOM_BOTH_OOB:
      if (GST_EVENT_IS_UPSTREAM (event) && !GST_EVENT_IS_DOWNSTREAM (event)) {
        /* Drop upstream only events */
        break;
      } else if (GST_EVENT_IS_SERIALIZED (event)) {
        GST_DEBUG_OBJECT (src, "queueing event %p", event);

        GST_OBJECT_LOCK (src);
        src->events = g_list_append (src->events, event);
        GST_OBJECT_UNLOCK (src);
        event = NULL;

      } else {
        ret = gst_pad_push_event (src->vfsrc, event);
        GST_DEBUG_OBJECT (src, "pushing event %p", event);
        event = NULL;
      }

      ret = TRUE;
      break;
  }

  if (event) {
    GST_DEBUG_OBJECT (src, "dropping event %p", event);

    gst_event_unref (event);
  }

  GST_DEBUG_OBJECT (src, "send event returning %d", ret);
  return ret;
}

static const GstQueryType *
gst_droid_cam_src_get_query_types (GstElement * element)
{
  static const GstQueryType query_types[] = {
    GST_QUERY_LATENCY,
    GST_QUERY_FORMATS,
    0
  };

  GST_DEBUG_OBJECT (element, "query types");

  return query_types;
}

static gboolean
gst_droid_cam_src_query (GstElement * element, GstQuery * query)
{
  gboolean ret = TRUE;
  GstDroidCamSrc *src = GST_DROID_CAM_SRC (element);

  GST_DEBUG_OBJECT (src, "query");

  switch (GST_QUERY_TYPE (query)) {
    case GST_QUERY_LATENCY:
      if (!src->dev) {
        GST_WARNING_OBJECT (src, "Can't give latency since device isn't open");
        ret = FALSE;
        break;
      }

      GST_CAMERA_BUFFER_POOL_LOCK (src->pool);

      if (src->pool->buffer_duration == GST_CLOCK_TIME_NONE) {
        GST_CAMERA_BUFFER_POOL_UNLOCK (src->pool);

        GST_WARNING_OBJECT (src,
            "Can't give latency since frame duration isn't known");
        ret = FALSE;

        break;
      }

      GST_CAMERA_BUFFER_POOL_UNLOCK (src->pool);
      gst_query_set_latency (query, TRUE, src->pool->buffer_duration,
          src->pool->count * src->pool->buffer_duration);

      GST_DEBUG_OBJECT (src, "latency query result %" GST_PTR_FORMAT, query);

      ret = TRUE;
      break;

    case GST_QUERY_FORMATS:
      gst_query_set_formats (query, 1, GST_FORMAT_TIME, NULL);
      ret = TRUE;
      break;

    default:
      ret = FALSE;
      break;
  }

  return ret;
}

static gboolean
gst_droid_cam_src_start_pipeline (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "start pipeline");

  if (!droid_media_camera_start_preview (src->dev)) {
    GST_ELEMENT_ERROR (src, LIBRARY, INIT, ("Could not start camera"), (NULL));
    return FALSE;
  }

  gst_droid_cam_src_update_preview_size (src);
  gst_droid_cam_src_update_max_zoom (src);

  return TRUE;
}

static void
gst_droid_cam_src_stop_pipeline (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "stop pipeline");

  droid_media_camera_stop_preview (src->dev);
}

static void
gst_droid_cam_src_start_capture (GstDroidCamSrc * src)
{
  gboolean started;

  GST_DEBUG_OBJECT (src, "start capture");

  dc_mutex_lock (&src->capturing_mutex);

  if (src->capturing) {
    GST_WARNING_OBJECT (src, "Capturing already ongoing");

    dc_mutex_unlock (&src->capturing_mutex);

    /* notify camerabin2 that the capture failed */
    GST_ELEMENT_WARNING (src, RESOURCE, BUSY, (NULL), (NULL));

    return;
  }

  src->capturing = TRUE;
  g_object_notify (G_OBJECT (src), "ready-for-capture");

  switch (src->mode) {
    case MODE_IMAGE:
      started = gst_droid_cam_src_start_image_capture_unlocked (src);
      break;

    case MODE_VIDEO:
      started = gst_droid_cam_src_start_video_capture_unlocked (src);
      break;

    default:
      started = FALSE;
      break;
  }

  if (!started) {
    src->capturing = FALSE;
    g_object_notify (G_OBJECT (src), "ready-for-capture");

    dc_mutex_unlock (&src->capturing_mutex);

    /* notify camerabin2 that the capture failed */
    GST_ELEMENT_WARNING (src, RESOURCE, FAILED, (NULL), (NULL));

  } else {
    dc_mutex_unlock (&src->capturing_mutex);
  }
}

static void
gst_droid_cam_src_stop_capture (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "stop capture");

  if (src->mode == MODE_IMAGE) {
    GST_DEBUG_OBJECT (src, "stop capture not needed for image mode");
    return;
  } else if (src->mode == MODE_VIDEO) {
    dc_mutex_lock (&src->capturing_mutex);
    if (!src->capturing) {
      dc_mutex_unlock (&src->capturing_mutex);
      GST_WARNING_OBJECT (src, "video capture not running");
      return;
    }

    dc_mutex_unlock (&src->capturing_mutex);

    gst_droid_cam_src_stop_video_capture (src);

  } else {
    g_assert_not_reached ();
  }
}

static gboolean
gst_droid_cam_src_flush_buffers (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "flush buffers");

  /* unlock our pad */
  GST_CAMERA_BUFFER_POOL_LOCK (src->pool);
  src->pool->flushing = TRUE;
  GST_CAMERA_BUFFER_POOL_UNLOCK (src->pool);

  gst_camera_buffer_pool_unlock_app_queue (src->pool);

  /* task has been paused by now */
  GST_PAD_STREAM_LOCK (src->vfsrc);
  GST_PAD_STREAM_UNLOCK (src->vfsrc);

  gst_pad_stop_task (src->vfsrc);

  /* clear any pending events */
  GST_OBJECT_LOCK (src);
  g_list_free_full (src->events, (GDestroyNotify) gst_event_unref);
  src->events = NULL;
  GST_OBJECT_UNLOCK (src);

  gst_camera_buffer_pool_drain_app_queue (src->pool);

  return TRUE;
}

/* with capturing_lock */
static gboolean
gst_droid_cam_src_start_image_capture_unlocked (GstDroidCamSrc * src)
{

  GST_DEBUG_OBJECT (src, "start image capture unlocked");

  /* Do we need to renegotiate ? */
  if (src->image_renegotiate) {
    if (!gst_img_src_pad_renegotiate (src->imgsrc)) {
      GST_WARNING_OBJECT (src, "Failed to negotiate image capture caps");

      /* TODO: update max_zoom when we renegotiate */
      return FALSE;
    }

    src->image_renegotiate = FALSE;
  }

  /* First we need to flush the viewfinder branch of the pipeline: */
  if (!gst_droid_cam_src_flush_buffers (src)) {
    return FALSE;
  }

  /* reset those */
  src->capture_start_sent = FALSE;
  src->capture_end_sent = FALSE;

  /* start actual capturing */
  if (!droid_media_camera_take_picture (src->dev,
          src->c.CAMERA_MSG_SHUTTER | src->c.CAMERA_MSG_COMPRESSED_IMAGE)) {
    GST_WARNING_OBJECT (src, "failed to start image capture");
    return FALSE;
  }

  return TRUE;
}

/* with capturing_lock
 * Recording reuses the preview stream: each preview frame is also converted to the vidsrc
 * caps (no HAL recording, whose buffers cannot cross into this process). */
static gboolean
gst_droid_cam_src_start_video_capture_unlocked (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "start video capture unlocked");

  /* Do we need to renegotiate ? */
  if (src->video_renegotiate) {
    if (!gst_vid_src_pad_renegotiate (src->vidsrc)) {
      GST_WARNING_OBJECT (src, "Failed to negotiate video capture caps");

      return FALSE;
    }

    src->video_renegotiate = FALSE;
  }

  dc_mutex_lock (&src->num_video_frames_lock);
  src->num_video_frames = 0;
  dc_mutex_unlock (&src->num_video_frames_lock);

  GST_CAMERA_BUFFER_POOL_LOCK (src->video_pool);
  src->video_pool->buffer_duration = src->pool->buffer_duration;
  src->video_pool->flushing = FALSE;
  GST_CAMERA_BUFFER_POOL_UNLOCK (src->video_pool);

  dc_mutex_lock (&src->video_capture_status_lock);
  src->video_capture_status = VIDEO_CAPTURE_STARTING;
  dc_mutex_unlock (&src->video_capture_status_lock);

  /* We need to reset focus mode because default for video recording is continuous-video */
  gst_photo_iface_update_focus_mode (src);

  GST_DEBUG_OBJECT (src, "done");

  return TRUE;
}

static void
gst_droid_cam_src_stop_video_capture (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "stop video capture");

  GST_CAMERA_BUFFER_POOL_LOCK (src->video_pool);
  src->video_pool->flushing = TRUE;
  GST_CAMERA_BUFFER_POOL_UNLOCK (src->video_pool);

  /* Tell the vidsrc task, which sends EOS and reports STOPPED. */
  dc_mutex_lock (&src->video_lock);
  dc_mutex_lock (&src->video_capture_status_lock);
  if (src->video_capture_status != VIDEO_CAPTURE_STOPPED
      && src->video_capture_status != VIDEO_CAPTURE_ERROR)
    src->video_capture_status = VIDEO_CAPTURE_STOPPING;
  dc_mutex_unlock (&src->video_capture_status_lock);
  dc_cond_signal (&src->video_cond);
  dc_mutex_unlock (&src->video_lock);

  dc_mutex_lock (&src->video_capture_status_lock);
  while (src->video_capture_status != VIDEO_CAPTURE_STOPPED
      && src->video_capture_status != VIDEO_CAPTURE_ERROR) {
    dc_cond_wait (&src->video_capture_status_cond,
        &src->video_capture_status_lock);
  }

  GST_LOG_OBJECT (src, "video_capture_status is now %i",
      src->video_capture_status);
  dc_mutex_unlock (&src->video_capture_status_lock);

  /* Make sure the video queue is empty */
  dc_mutex_lock (&src->video_lock);
  while (src->video_queue->length > 0) {
    GstBuffer *buffer = g_queue_pop_head (src->video_queue);
    GST_DEBUG_OBJECT (src, "dropping buffer %p", buffer);
    gst_buffer_unref (buffer);
  }
  dc_mutex_unlock (&src->video_lock);

  /* And finally: */
  dc_mutex_lock (&src->capturing_mutex);

  src->capturing = FALSE;
  g_object_notify (G_OBJECT (src), "ready-for-capture");

  dc_mutex_unlock (&src->capturing_mutex);
}

static void
gst_droid_cam_src_handle_compressed_image (GstDroidCamSrc * src,
    DroidMediaData * mem)
{
  GstBuffer *buffer;
  void *data;
  int size;
  GstCaps *caps;
  GstClock *clock;
  GstClockTime timestamp;

  GST_DEBUG_OBJECT (src, "handle compressed image");

  data = mem ? mem->data : NULL;
  size = mem ? mem->size : 0;

  if (!data || size <= 0) {
    GST_ELEMENT_ERROR (src, LIBRARY, ENCODE, ("Empty data from camera HAL"),
        (NULL));
    goto stop;
  }

  buffer = gst_buffer_new_and_alloc (size);
  caps = gst_pad_get_negotiated_caps (src->imgsrc);
  if (!caps) {
    GST_WARNING_OBJECT (src, "No negotiated caps on imgsrc pad");
  } else {
    GST_LOG_OBJECT (src, "setting caps to %" GST_PTR_FORMAT, caps);
    gst_buffer_set_caps (buffer, caps);
    gst_caps_unref (caps);
  }

  memcpy (GST_BUFFER_DATA (buffer), data, size);
  GST_BUFFER_SIZE (buffer) = size;

  GST_OBJECT_LOCK (src);
  clock = GST_ELEMENT_CLOCK (src);

  if (clock) {
    timestamp = gst_clock_get_time (clock) - GST_ELEMENT (src)->base_time;
  } else {
    timestamp = GST_CLOCK_TIME_NONE;
  }

  GST_BUFFER_TIMESTAMP (buffer) = timestamp;

  GST_LOG_OBJECT (src, "buffer timestamp set to %" GST_TIME_FORMAT,
      GST_TIME_ARGS (timestamp));

  dc_mutex_lock (&src->img_lock);

  g_queue_push_tail (src->img_queue, buffer);
  dc_cond_signal (&src->img_cond);

  dc_mutex_unlock (&src->img_lock);

  GST_OBJECT_UNLOCK (src);
  goto invoke_finish;

stop:
  dc_mutex_lock (&src->img_lock);

  src->img_task_running = FALSE;
  dc_cond_signal (&src->img_cond);

  dc_mutex_unlock (&src->img_lock);

  gst_pad_stop_task (src->imgsrc);

  GST_DEBUG_OBJECT (src, "stopped imgsrc task");

invoke_finish:
  /*
   * TODO: If we ever discover that we cannot invoke gst_droid_cam_src_finish_capture()
   * from the data callback then we can use that.
   */
#if 0
  g_timeout_add_full (G_PRIORITY_HIGH, 0,
      (GSourceFunc) gst_droid_cam_src_finish_capture, src, NULL);
#endif
  gst_droid_cam_src_finish_capture (src);
}

static gboolean
gst_droid_cam_src_finish_capture (GstDroidCamSrc * src)
{
  gboolean started;

  GST_DEBUG_OBJECT (src, "finish capture");

  gst_camera_buffer_pool_clear (src->pool);

  /* Android stops the preview for a still capture */
  if (!droid_media_camera_start_preview (src->dev)) {
    GST_ELEMENT_ERROR (src, LIBRARY, INIT, ("Could not restart preview"),
        (NULL));
    goto out;
  }

  GST_DEBUG_OBJECT (src, "finish capture done");

  GST_CAMERA_BUFFER_POOL_LOCK (src->pool);
  src->pool->flushing = FALSE;
  GST_CAMERA_BUFFER_POOL_UNLOCK (src->pool);

  started = gst_vf_src_pad_start_task (src->vfsrc);

  if (!started) {
    GST_ERROR_OBJECT (src, "Failed to start task");
    GST_CAMERA_BUFFER_POOL_LOCK (src->pool);
    src->pool->flushing = TRUE;
    GST_CAMERA_BUFFER_POOL_UNLOCK (src->pool);
  }

out:
  dc_mutex_lock (&src->capturing_mutex);

  src->capturing = FALSE;
  g_object_notify (G_OBJECT (src), "ready-for-capture");

  dc_mutex_unlock (&src->capturing_mutex);

  return FALSE;                 /* Don't call us again */
}

/* droidmedia callbacks run on libdroidmedia-remote's dispatcher thread. */
static void
gst_droid_cam_src_compressed_image_cb (void *user, DroidMediaData * mem)
{
  GstDroidCamSrc *src = (GstDroidCamSrc *) user;

  GST_DEBUG_OBJECT (src, "compressed image");
  gst_droid_cam_src_send_capture_end (src);
  gst_droid_cam_src_handle_compressed_image (src, mem);
}

static void
gst_droid_cam_src_preview_frame_cb (void *user, DroidMediaData * mem)
{
  GstDroidCamSrc *src = (GstDroidCamSrc *) user;
  GstBuffer *buf;
  gboolean recording;

  if (!mem || !mem->data || mem->size <= 0)
    return;

  gst_camera_buffer_pool_push_frame (src->pool, mem->data, mem->size);

  dc_mutex_lock (&src->video_capture_status_lock);
  recording = src->video_capture_status == VIDEO_CAPTURE_STARTING
      || src->video_capture_status == VIDEO_CAPTURE_RUNNING;
  dc_mutex_unlock (&src->video_capture_status_lock);

  if (!recording)
    return;

  buf = gst_camera_buffer_pool_convert (src->video_pool, mem->data, mem->size);
  if (!buf)
    return;

  dc_mutex_lock (&src->num_video_frames_lock);
  GST_BUFFER_OFFSET (buf) = src->num_video_frames++;
  GST_BUFFER_OFFSET_END (buf) = src->num_video_frames;
  dc_cond_signal (&src->num_video_frames_cond);
  dc_mutex_unlock (&src->num_video_frames_lock);

  dc_mutex_lock (&src->video_lock);
  g_queue_push_tail (src->video_queue, buf);
  dc_cond_signal (&src->video_cond);
  dc_mutex_unlock (&src->video_lock);
}

static void
gst_droid_cam_src_shutter_cb (void *user)
{
  gst_droid_cam_src_send_capture_start ((GstDroidCamSrc *) user);
}

static void
gst_droid_cam_src_focus_cb (void *user, int arg)
{
  gst_droid_cam_src_send_message ((GstDroidCamSrc *) user,
      GST_PHOTOGRAPHY_AUTOFOCUS_DONE, arg ?
      GST_PHOTOGRAPHY_FOCUS_STATUS_SUCCESS : GST_PHOTOGRAPHY_FOCUS_STATUS_FAIL);
}

static void
gst_droid_cam_src_focus_move_cb (void *user, int arg)
{
  GST_LOG_OBJECT (user, "focus move message: %i", arg);
  gst_droid_cam_src_send_message ((GstDroidCamSrc *) user, "focus-move", arg);
}

static void
gst_droid_cam_src_error_cb (void *user, int arg)
{
  GstDroidCamSrc *src = (GstDroidCamSrc *) user;

  GST_ELEMENT_ERROR (src, LIBRARY, FAILED, ("Error 0x%x from HAL", arg),
      (NULL));
}

#if 0
static void
gst_droid_cam_src_set_recording_hint (GstDroidCamSrc * src, gboolean apply)
{
  GST_DEBUG_OBJECT (src, "set recording hint");

  GST_OBJECT_LOCK (src);

  if (!src->camera_params) {
    GST_OBJECT_UNLOCK (src);
    GST_DEBUG_OBJECT (src,
        "Not fully initialized. Deferring setting recording-hint");
    return;
  }

  switch (src->mode) {
    case MODE_IMAGE:
      camera_params_set (src->camera_params, "recording-hint", "false");
      break;
    case MODE_VIDEO:
      camera_params_set (src->camera_params, "recording-hint", "true");
      break;
    default:
      GST_OBJECT_UNLOCK (src);
      GST_WARNING_OBJECT (src, "Unknown camera mode %d", src->mode);
      return;
  }

  GST_OBJECT_UNLOCK (src);

  GST_DEBUG_OBJECT (src, "recording hint set for mode %d", src->mode);

  if (apply) {
    gst_droid_cam_src_set_camera_params (src);
  }
}
#endif

static void
gst_droid_cam_src_send_capture_start (GstDroidCamSrc * src)
{
  GstStructure *s;
  GstMessage *msg;

  if (src->capture_start_sent) {
    GST_DEBUG_OBJECT (src, "%s message already sent",
        GST_DROID_CAM_SRC_CAPTURE_START);
    return;
  }

  GST_DEBUG_OBJECT (src, "Sending %s message", GST_DROID_CAM_SRC_CAPTURE_START);

  s = gst_structure_new (GST_DROID_CAM_SRC_CAPTURE_START, NULL);
  msg = gst_message_new_element (GST_OBJECT (src), s);

  if (!gst_element_post_message (GST_ELEMENT (src), msg)) {
    GST_WARNING_OBJECT (src,
        "This element has no bus, therefore no message sent!");
  }

  GST_LOG_OBJECT (src, "%s message sent", GST_DROID_CAM_SRC_CAPTURE_START);

  src->capture_start_sent = TRUE;
}

static void
gst_droid_cam_src_send_capture_end (GstDroidCamSrc * src)
{
  GstStructure *s;
  GstMessage *msg;

  if (src->capture_end_sent) {
    GST_DEBUG_OBJECT (src, "%s message already sent",
        GST_DROID_CAM_SRC_CAPTURE_END);
    return;
  }

  GST_DEBUG_OBJECT (src, "Sending %s message", GST_DROID_CAM_SRC_CAPTURE_END);

  s = gst_structure_new (GST_DROID_CAM_SRC_CAPTURE_END, NULL);
  msg = gst_message_new_element (GST_OBJECT (src), s);

  if (!gst_element_post_message (GST_ELEMENT (src), msg)) {
    GST_WARNING_OBJECT (src,
        "This element has no bus, therefore no message sent!");
  }

  GST_LOG_OBJECT (src, "%s message sent", GST_DROID_CAM_SRC_CAPTURE_END);


  src->capture_end_sent = TRUE;
}

void
gst_droid_cam_src_start_autofocus (GstDroidCamSrc * src)
{

  GST_DEBUG_OBJECT (src, "start autofocus");

  if (!src->dev) {
    GST_WARNING_OBJECT (src, "camera device not opened");
    return;
  }

  if (!droid_media_camera_start_auto_focus (src->dev)) {
    GST_WARNING_OBJECT (src, "Error starting autofocus");
  }
}

void
gst_droid_cam_src_stop_autofocus (GstDroidCamSrc * src)
{

  GST_DEBUG_OBJECT (src, "stop autofocus");

  if (!src->dev) {
    GST_WARNING_OBJECT (src, "camera device not opened");
    return;
  }

  if (!droid_media_camera_cancel_auto_focus (src->dev)) {
    GST_WARNING_OBJECT (src, "Error stopping autofocus");
  }
}

static void
gst_droid_cam_src_send_message (GstDroidCamSrc * src,
    const gchar * msg_name, int status)
{
  GstStructure *s;
  GstMessage *msg;

  GST_DEBUG_OBJECT (src, "send message %s %d", msg_name, status);

  s = gst_structure_new (msg_name, "status", G_TYPE_INT, status, NULL);
  msg = gst_message_new_element (GST_OBJECT (src), s);

  if (!gst_element_post_message (GST_ELEMENT (src), msg)) {
    GST_WARNING_OBJECT (src,
        "This element has no bus, therefore no message sent!");
  }

  GST_LOG_OBJECT (src, "%s message sent", msg_name);
}

static void
gst_droid_cam_src_apply_image_noise_reduction (GstDroidCamSrc * src)
{
  GST_DEBUG_OBJECT (src, "apply image noise reduction %d in camera mode %d",
      src->image_noise_reduction, src->mode);

  if (!src->camera_params) {
    GST_WARNING_OBJECT (src, "Deferring image noise reduction setting");
    return;
  }

  if (src->camera_device != 0) {
    GST_WARNING_OBJECT (src,
        "Image noise reduction is only supported by primary camera");
    return;
  }

  GST_OBJECT_LOCK (src);

  if (src->mode != MODE_IMAGE) {
    GST_LOG_OBJECT (src, "Disabling image noise reduction in video mode");
    camera_params_set (src->camera_params, "denoise", "denoise-off");
  } else if (src->image_noise_reduction) {
    GST_LOG_OBJECT (src, "Enabling image noise reduction");
    camera_params_set (src->camera_params, "denoise", "denoise-on");
  } else {
    GST_LOG_OBJECT (src, "Disabling image noise reduction");
    camera_params_set (src->camera_params, "denoise", "denoise-off");
  }

  GST_OBJECT_UNLOCK (src);

  gst_droid_cam_src_set_camera_params (src);
}

static void
gst_droid_cam_src_update_max_zoom (GstDroidCamSrc * src)
{
  gchar *params;
  struct camera_params *camera_params;
  int max_zoom;
  GParamSpec *pspec;
  GParamSpecFloat *pspec_f;
  gboolean zoom_changed = FALSE;

  /* It's really bad how we get the value of max-zoom but at least it works. */
  GST_DEBUG_OBJECT (src, "update max zoom");

  if (!src->dev) {
    GST_DEBUG_OBJECT (src, "camera not open");
    return;
  }

  dc_mutex_lock (&src->params_lock);
  params = droid_media_camera_get_parameters (src->dev);
  dc_mutex_unlock (&src->params_lock);

  if (!params) {
    return;
  }

  camera_params = camera_params_from_string (params);
  free (params);

  /* 0  -> 1.0
   * 1  -> 1.1
   * 2  -> 1.2
   * 10 -> 2.0
   * 60 -> 7.0
   */
  max_zoom = camera_params_get_int (camera_params, "max-zoom");
  if (max_zoom + 10 != (int) (src->max_zoom * 10)) {
    GST_DEBUG_OBJECT (src, "setting max_zoom to %f", src->max_zoom);
    src->max_zoom = (max_zoom + 10) / 10.0;

    g_object_notify (G_OBJECT (src), "max-zoom");

    zoom_changed = TRUE;
  }

  camera_params_free (camera_params);

  if (!zoom_changed) {
    return;
  }

  /* update gobject param spec */
  pspec =
      g_object_class_find_property (G_OBJECT_CLASS (GST_DROID_CAM_SRC_GET_CLASS
          (src)), "zoom");
  if (pspec && (G_PARAM_SPEC_VALUE_TYPE (pspec) == G_TYPE_FLOAT)) {
    pspec_f = G_PARAM_SPEC_FLOAT (pspec);
    pspec_f->maximum = src->max_zoom;

    /* TODO: Check that the current zoom value is less than the maximum zoom value. */
  } else {
    GST_WARNING_OBJECT (src, "failed to update maximum zoom value");
  }
}

static void
gst_droid_cam_src_adjust_video_torch (GstDroidCamSrc * src)
{
  GstDroidCamSrcClass *klass = GST_DROID_CAM_SRC_GET_CLASS (src);

  GST_DEBUG_OBJECT (src, "adjust video torch");

  if (!src->camera_params) {
    GST_DEBUG_OBJECT (src,
        "Not fully initialized. Deferring video torch setting");
    return;
  }

  if (src->mode != MODE_VIDEO) {
    GST_DEBUG_OBJECT (src, "No video torch if not in video mode");
    return;
  }

  if (src->video_torch) {
    GST_OBJECT_LOCK (src);
    camera_params_set (src->camera_params, "flash-mode", "torch");
    GST_OBJECT_UNLOCK (src);
    if (!klass->set_camera_params (src)) {
      GST_WARNING_OBJECT (src, "Failed to set video torch");
      gst_photo_iface_update_flash_mode (src);
      src->video_torch = FALSE;
      g_object_notify (G_OBJECT (src), "video-torch");
    }
  } else {
    gst_photo_iface_update_flash_mode (src);
  }
}

static gboolean
gst_droid_cam_src_handle_roi_event (GstDroidCamSrc * src, GstEvent * event)
{
  guint width, height, objcount, i;
  guint supported_focus_regions, supported_metering_regions, supported_regions;
  const GValue *regions, *region;
  const GstStructure *rs;
  gboolean ret = FALSE;
  GArray *array = g_array_new (FALSE, FALSE, sizeof (RoiEntry));
  const GstStructure *s = gst_event_get_structure (event);
  gboolean reset = FALSE;
  gchar *focus_param = NULL, *metering_param = NULL;
  gfloat scaleX = 0.0, scaleY = 0.0;

  if (!gst_structure_get_uint (s, "frame-width", &width) ||
      !gst_structure_get_uint (s, "frame-height", &height)) {
    GST_WARNING_OBJECT (src, "missing frame width or height from ROI event");
    goto out;
  }

  scaleX = 2000.0 / width;
  scaleY = 2000.0 / height;

  GST_DEBUG_OBJECT (src, "X scale = %f, Y scale = %f", scaleX, scaleY);

  /* libqcamera sends regions before the camera is open */
  GST_OBJECT_LOCK (src);
  if (!src->camera_params) {
    GST_OBJECT_UNLOCK (src);
    GST_DEBUG_OBJECT (src, "camera not open, dropping ROI event");
    goto out;
  }
  GST_OBJECT_UNLOCK (src);

  regions = gst_structure_get_value (s, "regions");
  if (!regions) {
    GST_WARNING_OBJECT (src, "ROI event missing regions data");
    goto out;
  }

  GST_OBJECT_LOCK (src);
  supported_focus_regions =
      camera_params_get_int (src->camera_params, "max-num-focus-areas");
  supported_metering_regions =
      camera_params_get_int (src->camera_params, "max-num-focus-areas");
  GST_OBJECT_UNLOCK (src);

  objcount = gst_value_list_get_size (regions);
  supported_regions = supported_focus_regions > supported_metering_regions
          ? supported_focus_regions : supported_metering_regions;
  if (objcount > supported_regions) {
    GST_DEBUG_OBJECT (src, "HAL supports only %d regions out of %d sent",
        supported_regions, objcount);
    objcount = supported_regions;
  }

  for (i = 0; i < objcount; i++) {
    region = gst_value_list_get_value (regions, i);
    rs = gst_value_get_structure (region);

    guint x, y, w, h, p;
    if (!gst_structure_get_uint (rs, "region-x", &x) ||
        !gst_structure_get_uint (rs, "region-y", &y) ||
        !gst_structure_get_uint (rs, "region-w", &w) ||
        !gst_structure_get_uint (rs, "region-h", &h)) {
      GST_WARNING_OBJECT (src, "ROI %d has incomplete information", i);
      continue;
    }

    if (!gst_structure_get_uint (rs, "region-priority", &p)) {
      p = 1;
    }

    GST_DEBUG_OBJECT (src, "ROI %d info: x=%d, y=%d, w=%d, h=%d, p=%d", i, x, y,
        w, h, p);

    RoiEntry roi;
    roi.x = x;
    roi.y = y;
    roi.w = w;
    roi.h = h;
    roi.p = p;

    g_array_append_val (array, roi);
  }

  if (array->len == 0) {
    GST_INFO_OBJECT (src, "empty ROI array. Doing nothing");
    goto out;
  }

  /* If we have any entry with priority set to 0 then we reset. */
  for (i = 0; i < array->len; i++) {
    RoiEntry entry = g_array_index (array, RoiEntry, i);
    GST_INFO_OBJECT (src, "ROI entry %d has p = 0", i);
    if (entry.p == 0) {
      reset = TRUE;
      break;
    }
  }

  if (reset) {
    GST_INFO_OBJECT (src, "resetting roi");
    GST_OBJECT_LOCK (src);
    camera_params_set (src->camera_params, "focus-areas", "(0, 0, 0, 0, 0)");
    GST_OBJECT_UNLOCK (src);
    goto update_and_out;
  }

  for (i = 0; i < array->len; i++) {
    RoiEntry entry = g_array_index (array, RoiEntry, i);
    gint x = (scaleX * entry.x),
        y = (scaleY * entry.y),
        r = (entry.x + entry.w) * scaleX, b = (entry.y + entry.h) * scaleY;

    gchar *str =
        g_strdup_printf ("(%d, %d, %d, %d, %d)", x - 1000, y - 1000, r - 1000,
        b - 1000, entry.p);
    if (focus_param && i < supported_focus_regions) {
      gchar *old_param = focus_param;
      focus_param = g_strjoin (",", old_param, str, NULL);
      g_free (old_param);
    } else if (i < supported_focus_regions) {
      focus_param = strdup (str);
    }
    if (metering_param && i < supported_metering_regions) {
      gchar *old_param = metering_param;
      metering_param = g_strjoin (",", old_param, str, NULL);
      g_free (old_param);
    } else if (i < supported_metering_regions) {
      metering_param = strdup (str);
    }
    g_free (str);
  }

  GST_OBJECT_LOCK (src);
  if (focus_param) {
    GST_DEBUG_OBJECT (src, "Setting focus roi param %s", focus_param);
    camera_params_set (src->camera_params, "focus-areas", focus_param);
    g_free (focus_param);
  }
  if (metering_param) {
    GST_DEBUG_OBJECT (src, "Setting metering roi param %s", metering_param);
    camera_params_set (src->camera_params, "metering-areas", metering_param);
    g_free (metering_param);
  }
  GST_OBJECT_UNLOCK (src);

update_and_out:
  ret = gst_droid_cam_src_set_camera_params (src);

out:
  g_array_unref (array);
  gst_event_unref (event);
  return ret;
}
