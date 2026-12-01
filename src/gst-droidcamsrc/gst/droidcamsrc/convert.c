/* NV21 -> UYVY/YUY2/I420/NV21 with nearest-neighbour scaling, for the viewfinder and
 * video pads. GStreamer 0.10 rounds I420 strides up to 4 bytes (gst_video_format_*). */
#include <string.h>
#include <gst/video/video.h>

#include "convert.h"

gsize
droidcamsrc_frame_size (guint32 fourcc, gint w, gint h)
{
  switch (fourcc) {
    case GST_MAKE_FOURCC ('U', 'Y', 'V', 'Y'):
    case GST_MAKE_FOURCC ('Y', 'U', 'Y', '2'):
      return gst_video_format_get_size (fourcc == GST_MAKE_FOURCC ('U', 'Y',
              'V', 'Y') ? GST_VIDEO_FORMAT_UYVY : GST_VIDEO_FORMAT_YUY2, w, h);
    case GST_MAKE_FOURCC ('I', '4', '2', '0'):
      return gst_video_format_get_size (GST_VIDEO_FORMAT_I420, w, h);
    case GST_MAKE_FOURCC ('N', 'V', '2', '1'):
      return gst_video_format_get_size (GST_VIDEO_FORMAT_NV21, w, h);
    default:
      return 0;
  }
}

/* Source column of each output x, for luma and for chroma pairs. */
static gint *
make_xmap (gint in_w, gint out_w)
{
  gint *map = g_new (gint, out_w);
  gint x;
  for (x = 0; x < out_w; x++)
    map[x] = (gint) ((gint64) x * in_w / out_w);
  return map;
}

gboolean
droidcamsrc_convert_nv21 (const guint8 * in, gint in_w, gint in_h,
    guint8 * out, guint32 fourcc, gint out_w, gint out_h)
{
  const guint8 *in_y = in;
  const guint8 *in_vu = in + in_w * in_h;
  gint *xmap;
  gint x, y;

  if (in_w <= 0 || in_h <= 0 || out_w <= 0 || out_h <= 0)
    return FALSE;

  /* same size NV21: plain copy */
  if (fourcc == GST_MAKE_FOURCC ('N', 'V', '2', '1') && in_w == out_w
      && in_h == out_h && (in_w % 4) == 0) {
    memcpy (out, in, in_w * in_h * 3 / 2);
    return TRUE;
  }

  xmap = make_xmap (in_w, out_w);

  switch (fourcc) {
    case GST_MAKE_FOURCC ('U', 'Y', 'V', 'Y'):
    case GST_MAKE_FOURCC ('Y', 'U', 'Y', '2'):{
      gboolean uyvy = fourcc == GST_MAKE_FOURCC ('U', 'Y', 'V', 'Y');
      gint stride = gst_video_format_get_row_stride (uyvy ?
          GST_VIDEO_FORMAT_UYVY : GST_VIDEO_FORMAT_YUY2, 0, out_w);
      for (y = 0; y < out_h; y++) {
        gint sy = (gint) ((gint64) y * in_h / out_h);
        const guint8 *ly = in_y + sy * in_w;
        const guint8 *lc = in_vu + (sy / 2) * in_w;
        guint8 *o = out + y * stride;
        for (x = 0; x + 1 < out_w; x += 2) {
          gint c = xmap[x] & ~1;
          guint8 v = lc[c], u = lc[c + 1];
          if (uyvy) {
            o[0] = u; o[1] = ly[xmap[x]]; o[2] = v; o[3] = ly[xmap[x + 1]];
          } else {
            o[0] = ly[xmap[x]]; o[1] = u; o[2] = ly[xmap[x + 1]]; o[3] = v;
          }
          o += 4;
        }
      }
      break;
    }
    case GST_MAKE_FOURCC ('I', '4', '2', '0'):
    case GST_MAKE_FOURCC ('N', 'V', '2', '1'):{
      gboolean i420 = fourcc == GST_MAKE_FOURCC ('I', '4', '2', '0');
      GstVideoFormat f = i420 ? GST_VIDEO_FORMAT_I420 : GST_VIDEO_FORMAT_NV21;
      gint ys = gst_video_format_get_row_stride (f, 0, out_w);
      gint cs = gst_video_format_get_row_stride (f, 1, out_w);
      guint8 *oy = out + gst_video_format_get_component_offset (f, 0, out_w,
          out_h);
      guint8 *ou = out + gst_video_format_get_component_offset (f, 1, out_w,
          out_h);
      guint8 *ov = out + gst_video_format_get_component_offset (f, 2, out_w,
          out_h);
      gint cw = (out_w + 1) / 2, ch = (out_h + 1) / 2;
      for (y = 0; y < out_h; y++) {
        const guint8 *ly = in_y + ((gint64) y * in_h / out_h) * in_w;
        guint8 *o = oy + y * ys;
        for (x = 0; x < out_w; x++)
          o[x] = ly[xmap[x]];
      }
      for (y = 0; y < ch; y++) {
        gint sy = (gint) ((gint64) (2 * y) * in_h / out_h);
        const guint8 *lc = in_vu + (sy / 2) * in_w;
        for (x = 0; x < cw; x++) {
          gint c = xmap[MIN (2 * x, out_w - 1)] & ~1;
          if (i420) {
            ou[y * cs + x] = lc[c + 1];
            ov[y * cs + x] = lc[c];
          } else {
            /* NV21: interleaved V,U; offset of component 2 (V) is the plane start */
            guint8 *p = ov + y * cs + 2 * x;
            p[0] = lc[c];
            p[1] = lc[c + 1];
          }
        }
      }
      (void) ou;
      break;
    }
    default:
      g_free (xmap);
      return FALSE;
  }

  g_free (xmap);
  return TRUE;
}
