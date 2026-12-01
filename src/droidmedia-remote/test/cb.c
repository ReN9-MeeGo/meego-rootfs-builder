/* camerabin2 with droidcamsrc as libqcamera sets it up: two stills, then 3 s of video.
 * Usage: cb PLUGIN.so... (plugins the rootfs lacks: droidcamsrc, multifile, jpeg, matroska) */
#include <gst/gst.h>
#include <stdio.h>
#include <gst/pbutils/encoding-profile.h>
static int vf, vf_bad, done;
static GMainLoop *loop;
static void handoff(GstElement *e, GstBuffer *b, GstPad *p, gpointer d)
{
  if (GST_BUFFER_SIZE(b) != 848 * 480 * 2) vf_bad++;
  if (vf++ == 0) g_print("vf caps %s\n", gst_caps_to_string(GST_BUFFER_CAPS(b)));
}
static gboolean bus(GstBus *bus, GstMessage *m, gpointer d)
{
  const GstStructure *s = gst_message_get_structure(m);
  if (GST_MESSAGE_TYPE(m) == GST_MESSAGE_ERROR) {
    GError *e; gchar *dbg; gst_message_parse_error(m, &e, &dbg);
    g_print("ERROR %s: %s (%s)\n", GST_OBJECT_NAME(m->src), e->message, dbg);
    g_main_loop_quit(loop);
  } else if (GST_MESSAGE_TYPE(m) == GST_MESSAGE_WARNING) {
    GError *e; gchar *dbg; gst_message_parse_warning(m, &e, &dbg);
    g_print("WARNING %s: %s (%s)\n", GST_OBJECT_NAME(m->src), e->message, dbg);
  } else if (s && GST_MESSAGE_TYPE(m) == GST_MESSAGE_ELEMENT) {
    g_print("message %s from %s\n", gst_structure_get_name(s), GST_OBJECT_NAME(m->src));
    if (gst_structure_has_name(s, "image-done") || gst_structure_has_name(s, "video-done")) done++;
  }
  return TRUE;
}
static GstElement *cb;
static gboolean step(gpointer d)
{
  static int n;
  n++;
  g_print("t=%d vf=%d bad=%d done=%d\n", n, vf, vf_bad, done);
  if (n == 3 || n == 6) g_signal_emit_by_name(cb, "start-capture", NULL);
  if (n == 8) { g_object_set(cb, "mode", 2, "location", "/tmp/dcs-test/vid%d.mkv", NULL); }
  if (n == 10) g_signal_emit_by_name(cb, "start-capture", NULL);
  if (n == 13) g_signal_emit_by_name(cb, "stop-capture", NULL);
  if (n == 16) g_main_loop_quit(loop);
  return TRUE;
}
int main(int argc, char **argv)
{
  gst_init(&argc, &argv);
  for (int i = 1; i < argc; i++) { GError *le = NULL; if (!gst_plugin_load_file(argv[i], &le)) { g_print("load: %s\n", le->message); return 1; } }
  loop = g_main_loop_new(NULL, FALSE);
  cb = gst_element_factory_make("camerabin2", NULL);
  GstElement *src = gst_element_factory_make("droidcamsrc", NULL);
  GstElement *sink = gst_element_factory_make("fakesink", NULL);
  GstElement *enc = gst_element_factory_make("identity", NULL);
  if (!cb || !src || !sink || !enc) { g_print("missing element %p %p %p %p\n", cb, src, sink, enc); return 1; }
  g_object_set(sink, "signal-handoffs", TRUE, "sync", FALSE, NULL);
  g_signal_connect(sink, "handoff", G_CALLBACK(handoff), NULL);
  g_object_set(cb, "camera-source", src, "viewfinder-sink", sink, "flags", 8,
      "location", "/tmp/dcs-test/img%d.jpg", "post-previews", FALSE, NULL);
  g_object_set(cb, "viewfinder-caps", gst_caps_from_string(
      "video/x-raw-yuv, format=(fourcc)UYVY, width=848, height=480, framerate=(fraction)[29/1,31/1]"), NULL);
  g_object_set(cb, "image-capture-caps", gst_caps_from_string("image/jpeg, width=3264, height=2448"), NULL);
  g_object_set(src, "scene-mode", 6, "colour-tone-mode", 1, "flash-mode", 0, "white-balance-mode", 0, NULL);
  GstEncodingContainerProfile *vp = gst_encoding_container_profile_new("mkv", NULL,
      gst_caps_from_string("video/x-matroska"), NULL);
  gst_encoding_container_profile_add_profile(vp, (GstEncodingProfile *)
      gst_encoding_video_profile_new(gst_caps_from_string("image/jpeg"), NULL, NULL, 0));
  g_object_set(cb, "video-profile", vp, NULL);
  GstEncodingProfile *ip = NULL; g_object_get(cb, "image-profile", &ip, NULL);
  if (ip) g_print("image-profile %s\n", gst_caps_to_string(gst_encoding_profile_get_format(ip)));
  gst_bus_add_watch(gst_element_get_bus(cb), bus, NULL);
  g_print("READY: %s\n", gst_element_state_change_return_get_name(gst_element_set_state(cb, GST_STATE_READY)));
  g_print("PAUSED: %s\n", gst_element_state_change_return_get_name(gst_element_set_state(cb, GST_STATE_PAUSED)));
  g_print("PLAYING: %s\n", gst_element_state_change_return_get_name(gst_element_set_state(cb, GST_STATE_PLAYING)));
  g_timeout_add(1000, step, NULL);
  g_main_loop_run(loop);
  gst_element_set_state(cb, GST_STATE_NULL);
  g_print("final vf=%d bad=%d done=%d\n", vf, vf_bad, done);
  return 0;
}
