#ifndef __DROIDCAMSRC_CONVERT_H__
#define __DROIDCAMSRC_CONVERT_H__

#include <gst/gst.h>

G_BEGIN_DECLS

/* Raw formats the source can produce from the HAL's NV21 preview frames. */
#define DROIDCAMSRC_RAW_FORMATS "{ (fourcc)UYVY, (fourcc)YUY2, (fourcc)I420, (fourcc)NV21 }"

/* Bytes of one out_w x out_h frame in fourcc, 0 if unsupported. */
gsize droidcamsrc_frame_size (guint32 fourcc, gint w, gint h);

/* Scales (nearest neighbour) and converts one NV21 frame (in_w x in_h, tightly packed as
 * the HAL delivers it to preview callbacks) into out. */
gboolean droidcamsrc_convert_nv21 (const guint8 * in, gint in_w, gint in_h,
    guint8 * out, guint32 fourcc, gint out_w, gint out_h);

G_END_DECLS

#endif
