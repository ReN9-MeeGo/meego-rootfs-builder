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

#include "cameraparams.h"
#include <string>
#include <iostream>
#include <sstream>
#include <map>
#include <vector>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include "gstdroidcamsrc.h"

G_BEGIN_DECLS;

struct camera_params
{
  std::map < std::string, std::vector < std::string > >items;
};

static bool
camera_params_get_fps_list (struct camera_params *params, GValue& output)
{
  std::map < std::string, std::vector < std::string > >::iterator fps_iter =
    params->items.find ("preview-frame-rate-values");

  if (fps_iter == params->items.end()) {
    return false;
  }

  for (std::vector < std::string >::iterator fps = fps_iter->second.begin ();
       fps != fps_iter->second.end (); fps++) {

    int f = atoi ((*fps).c_str ());

    if (!f) {
      continue;
    }

    GValue val = G_VALUE_INIT;
    g_value_init (&val, GST_TYPE_FRACTION);
    gst_value_set_fraction (&val, f, 1);
    gst_value_list_append_value (&output, &val);
  }

  return true;
}

struct camera_params *
camera_params_from_string (const char *str)
{
  struct camera_params *params = new struct camera_params;

  camera_params_update (params, str);

  return params;
}

void
camera_params_update (struct camera_params *params, const char *str)
{
  std::string s (str);

  std::stringstream stream;
  stream.str (s);
  std::string item;
  std::map < std::string, std::vector < std::string > >items;

  while (getline (stream, item, ';')) {
    std::string key, value;
    std::vector < std::string > values;
    std::stringstream i (item);

    if (!getline (i, key, '=')) {
      continue;
    }

    while (getline (i, value, ',')) {
      values.push_back (value);
    }

    if (values.size () == 0) {
      continue;
    }

    items.insert (std::pair < std::string, std::vector < std::string > >(key,
            values));
  }

  params->items = items;
}

void
camera_params_free (struct camera_params *params)
{
  delete params;
}

void
to_stream (struct camera_params *params, std::stringstream & stream, char sep)
{
  std::map < std::string, std::vector < std::string > >::iterator end =
      params->items.end ();
  --end;

  for (std::map < std::string, std::vector < std::string > >::iterator iter =
      params->items.begin (); iter != params->items.end (); iter++) {

    stream << iter->first << "=";

    for (unsigned x = 0; x < iter->second.size (); x++) {
      if (x != 0) {
        stream << ",";
      }

      stream << iter->second[x];
    }

    if (iter != end) {
      stream << sep;
    }
  }
}

char *
camera_params_to_string (struct camera_params *params)
{
  std::stringstream s;

  to_stream (params, s, ';');

  return strdup (s.str ().c_str ());
}

void
camera_params_dump (struct camera_params *params)
{
  std::stringstream s;

  to_stream (params, s, '\n');

  std::cout << s.str () << std::endl;
}

void
camera_params_set (struct camera_params *params, const char *key,
    const char *val)
{
  std::vector < std::string > values;

  values.push_back (val);

  std::map < std::string, std::vector < std::string > >::iterator iter =
      params->items.find (key);
  if (iter != params->items.end ()) {
    params->items.erase (iter);
  }

  params->items.insert (std::pair < std::string,
      std::vector < std::string > >(key, values));
}

GstCaps *
camera_params_get_viewfinder_caps (struct camera_params *params)
{
  GValue fps_list = G_VALUE_INIT;
  g_value_init (&fps_list, GST_TYPE_LIST);

  std::map < std::string, std::vector < std::string > >::iterator sizes =
      params->items.find ("preview-size-values");

  if (sizes == params->items.end () || !camera_params_get_fps_list (params, fps_list)) {
    return gst_caps_new_empty ();
  }

  GstCaps *caps = gst_caps_new_empty ();

  for (std::vector < std::string >::iterator size = sizes->second.begin ();
      size != sizes->second.end (); size++) {
    std::stringstream stream;
    stream.str (*size);
    std::vector < std::string > d;
    std::string item;

    while (getline (stream, item, 'x')) {
      d.push_back (item);
    }

    if (d.size () != 2) {
      continue;
    }

    int width = atoi (d[0].c_str ());
    int height = atoi (d[1].c_str ());

    if (!width || !height) {
      continue;
    }

    // TODO: hardcoded
    GstStructure *s = gst_structure_new ("video/x-android-buffer",
					 "width", G_TYPE_INT, width,
					 "height", G_TYPE_INT, height,
					 NULL);

    gst_structure_set_value (s, "framerate", &fps_list);
    gst_caps_append_structure (caps, s);
  }

  return caps;
}

GstCaps *
camera_params_get_capture_caps (struct camera_params * params)
{
  std::map < std::string, std::vector < std::string > >::iterator sizes =
      params->items.find ("picture-size-values");

  if (sizes == params->items.end ()) {
    return gst_caps_new_empty ();
  }

  GstCaps *caps = gst_caps_new_empty ();

  for (std::vector < std::string >::iterator size = sizes->second.begin ();
      size != sizes->second.end (); size++) {
    std::stringstream stream;
    stream.str (*size);
    std::vector < std::string > d;
    std::string item;

    while (getline (stream, item, 'x')) {
      d.push_back (item);
    }

    if (d.size () != 2) {
      continue;
    }

    int width = atoi (d[0].c_str ());
    int height = atoi (d[1].c_str ());

    if (!width || !height) {
      continue;
    }
    // TODO: hardcoded structure name
    // TODO: what to set framerate to ?
    GstStructure *s = gst_structure_new ("image/jpeg",
        "width", G_TYPE_INT, width,
        "height", G_TYPE_INT, height,
        "framerate", GST_TYPE_FRACTION, 30, 1,
        NULL);

    gst_caps_append_structure (caps, s);
  }

  gst_caps_do_simplify (caps);

  return caps;
}

void
camera_params_set_viewfinder_size (struct camera_params *params, int width,
    int height)
{
  std::stringstream stream;
  stream << width << "x" << height;

  camera_params_set (params, "preview-size", stream.str ().c_str ());
}

void
camera_params_set_capture_size (struct camera_params *params, int width,
    int height)
{
  std::stringstream stream;
  stream << width << "x" << height;

  camera_params_set (params, "picture-size", stream.str ().c_str ());
}

void
camera_params_set_viewfinder_fps (struct camera_params *params, int fps)
{
  std::stringstream stream;
  stream << fps;
  camera_params_set (params, "preview-frame-rate", stream.str ().c_str ());
}

GstCaps *
camera_params_get_video_caps (struct camera_params *params)
{
  GValue fps_list = G_VALUE_INIT;
  g_value_init (&fps_list, GST_TYPE_LIST);

  std::map < std::string, std::vector < std::string > >::iterator sizes =
      params->items.find ("video-size-values");

  if (sizes == params->items.end () || !camera_params_get_fps_list (params, fps_list)) {
    return gst_caps_new_empty ();
  }

  GstCaps *caps = gst_caps_new_empty ();

  for (std::vector < std::string >::iterator size = sizes->second.begin ();
      size != sizes->second.end (); size++) {
    std::stringstream stream;
    stream.str (*size);
    std::vector < std::string > d;
    std::string item;

    while (getline (stream, item, 'x')) {
      d.push_back (item);
    }

    if (d.size () != 2) {
      continue;
    }

    int width = atoi (d[0].c_str ());
    int height = atoi (d[1].c_str ());

    if (!width || !height) {
      continue;
    }

    GstStructure *s = gst_structure_new (GST_DROID_CAM_SRC_VIDEO_CAPS_NAME,
					 "width", G_TYPE_INT, width,
					 "height", G_TYPE_INT, height,
					 NULL);
    gst_structure_set_value (s, "framerate", &fps_list);
    gst_caps_append_structure (caps, s);
  }

  return caps;
}

void
camera_params_set_video_size (struct camera_params *params, int width,
    int height)
{
  std::stringstream stream;
  stream << width << "x" << height;

  camera_params_set (params, "video-size", stream.str ().c_str ());
}

int
camera_params_get_int (struct camera_params *params, const char *key)
{
  if (!params)
    return 0;

  std::map < std::string, std::vector < std::string > >::iterator iter =
      params->items.find (key);
  if (iter == params->items.end () || iter->second.size () == 0) {
    return 0;
  }

  return atoi (iter->second[0].c_str ());
}

void
camera_params_set_int (struct camera_params *params, const char *key, int val)
{
  std::stringstream stream;
  stream << val;

  camera_params_set (params, key, stream.str ().c_str ());
}

/* Of the sizes listed under key, the smallest one with the requested aspect ratio
 * that covers width x height; else the smallest that covers it; else the largest.
 * Leaves out_w/out_h at the request when the HAL lists nothing. */
void
camera_params_pick_size (struct camera_params *params, const char *key,
    int width, int height, int *out_w, int *out_h)
{
  std::map < std::string, std::vector < std::string > >::iterator sizes =
      params->items.find (key);
  long best[3] = { 0, 0, 0 };
  int bw[3] = { 0, 0, 0 }, bh[3] = { 0, 0, 0 };

  *out_w = width;
  *out_h = height;
  if (sizes == params->items.end () || width <= 0 || height <= 0)
    return;

  for (std::vector < std::string >::iterator size = sizes->second.begin ();
      size != sizes->second.end (); size++) {
    int w = 0, h = 0;
    if (sscanf (size->c_str (), "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0)
      continue;

    long area = (long) w * h;
    bool covers = w >= width && h >= height;
    /* aspect within 2% */
    bool aspect = labs ((long) w * height - (long) h * width) * 50 <
        (long) h * width;

    if (covers && aspect && (!best[0] || area < best[0])) {
      best[0] = area; bw[0] = w; bh[0] = h;
    }
    if (covers && (!best[1] || area < best[1])) {
      best[1] = area; bw[1] = w; bh[1] = h;
    }
    if (area > best[2]) {
      best[2] = area; bw[2] = w; bh[2] = h;
    }
  }

  for (int i = 0; i < 3; i++) {
    if (best[i]) {
      *out_w = bw[i];
      *out_h = bh[i];
      return;
    }
  }
}

/* "WxH" value of key, FALSE when missing. */
gboolean
camera_params_get_size (struct camera_params *params, const char *key,
    int *width, int *height)
{
  std::map < std::string, std::vector < std::string > >::iterator iter =
      params->items.find (key);
  if (iter == params->items.end () || iter->second.size () == 0)
    return FALSE;
  return sscanf (iter->second[0].c_str (), "%dx%d", width, height) == 2;
}

/* TRUE when key lists val among its values. */
gboolean
camera_params_has_value (struct camera_params *params, const char *key,
    const char *val)
{
  std::map < std::string, std::vector < std::string > >::iterator iter =
      params->items.find (key);
  if (iter == params->items.end ())
    return FALSE;
  for (unsigned x = 0; x < iter->second.size (); x++)
    if (iter->second[x] == val)
      return TRUE;
  return FALSE;
}

/* Sets key unless "<key>-values" exists and lacks val: the HAL rejects the whole
 * parameter set over one value it does not list. */
gboolean
camera_params_set_listed (struct camera_params *params, const char *key,
    const char *val)
{
  std::string values = std::string (key) + "-values";

  if (params->items.find (values) != params->items.end ()
      && !camera_params_has_value (params, values.c_str (), val)) {
    g_warning ("camera HAL does not list %s=%s", key, val);
    return FALSE;
  }

  camera_params_set (params, key, val);
  return TRUE;
}

G_END_DECLS;
