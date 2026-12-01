/* droidcamsrc alone: viewfinder into fakesink for 3 s. Usage: st PLUGIN.so */
#include <gst/gst.h>
static int n;
static void handoff(GstElement *e, GstBuffer *b, GstPad *p, gpointer d) { if (!n++) g_print("first buffer %u bytes\n", GST_BUFFER_SIZE(b)); }
int main(int argc, char **argv)
{
  gst_init(&argc, &argv);
  GError *e = NULL;
  gst_plugin_load_file(argv[1], NULL);
  GstElement *p = gst_parse_launch("droidcamsrc name=s s.vfsrc ! video/x-raw-yuv,format=(fourcc)UYVY,width=848,height=480 ! fakesink name=f signal-handoffs=true sync=false", &e);
  if (!p) { g_print("parse: %s\n", e->message); return 1; }
  g_signal_connect(gst_bin_get_by_name(GST_BIN(p), "f"), "handoff", G_CALLBACK(handoff), NULL);
  g_print("PAUSED: %s\n", gst_element_state_change_return_get_name(gst_element_set_state(p, GST_STATE_PAUSED)));
  g_print("PLAYING: %s\n", gst_element_state_change_return_get_name(gst_element_set_state(p, GST_STATE_PLAYING)));
  g_usleep(3000000);
  g_print("buffers %d\n", n);
  gst_element_set_state(p, GST_STATE_NULL);
  g_print("NULL done\n");
  return 0;
}
