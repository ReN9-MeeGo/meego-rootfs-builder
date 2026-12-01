/* Fake droidmedia-host for testing droidcamsrc without a phone: Titan 2 Elite parameters,
 * a moving NV21 gradient as preview, a fixed JPEG on take_picture. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/un.h>
#include <time.h>
#include <signal.h>
#include "protocol.h"
#include "droidmediaconstants.h"

#define SLOTS 4
static char params[8192] =
  "preview-size=640x480;preview-size-values=2560x1440,1920x1440,1920x1088,1920x1080,1560x720,1440x1440,1440x1088,1440x1080,1440x720,1280x960,1280x720,1200x1080,1152x720,1080x720,960x720,800x720,720x720,720x480,640x480,352x288,320x240,192x144,176x144;"
  "picture-size=640x480;picture-size-values=4096x3072,4096x2304,4032x3024,3840x2160,3264x2448,2560x1920,1920x1080,1280x720,640x480;"
  "preview-format=yuv420sp;preview-format-values=yuv420sp,yuv420p;preview-frame-rate=30;preview-frame-rate-values=15,24,30;"
  "flash-mode=off;flash-mode-values=off,auto,on,torch;focus-mode=auto;focus-mode-values=auto,macro,continuous-video,continuous-picture;"
  "scene-mode=auto;scene-mode-values=auto,action,portrait,landscape,night,night-portrait,theatre,beach,snow,sunset,steadyphoto,fireworks,sports,party;"
  "whitebalance=auto;whitebalance-values=auto,incandescent,fluorescent,warm-fluorescent,daylight,cloudy-daylight,twilight,shade;"
  "effect=none;effect-values=none,mono,negative,sepia;max-zoom=10;zoom=0;min-exposure-compensation=-4;max-exposure-compensation=4;exposure-compensation=0";

static int sock, previewing, gen;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static const char *jpeg_path;

static void ev(uint32_t op, int a, int b, int c, const void *p, uint32_t len, int fd)
{
  pthread_mutex_lock(&lock);
  dmr_send(sock, op, a, b, c, p, len, fd);
  pthread_mutex_unlock(&lock);
}

static int get_size(const char *key, int *w, int *h)
{
  char *p = strstr(params, key);
  return p && sscanf(p + strlen(key), "=%dx%d", w, h) == 2;
}

static void set_params(const char *s)
{
  /* keep it simple: the client always sends the whole set back */
  if (strlen(s) < sizeof params)
    strcpy(params, s);
}

static void *preview(void *arg)
{
  int w = 0, h = 0, slot = 0, frame = 0, ring = -1;
  size_t size = 0;
  unsigned char *map = NULL;
  for (;;) {
    usleep(33000);
    if (!previewing)
      continue;
    int nw, nh;
    if (!get_size(";preview-size", &nw, &nh) && !get_size("preview-size", &nw, &nh))
      continue;
    if (nw != w || nh != h || ring < 0) {
      if (map) munmap(map, size * SLOTS);
      if (ring >= 0) close(ring);
      w = nw; h = nh; size = (size_t)w * h * 3 / 2;
      ring = memfd_create("ring", 0);
      ftruncate(ring, size * SLOTS);
      map = mmap(NULL, size * SLOTS, PROT_READ | PROT_WRITE, MAP_SHARED, ring, 0);
      ev(DMR_EV_PREVIEW_RING, ++gen, SLOTS, size, NULL, 0, ring);
      fprintf(stderr, "fakehost: ring %dx%d\n", w, h);
    }
    unsigned char *f = map + slot * size;
    for (int y = 0; y < h; y++)
      memset(f + y * w, (y + frame * 4) & 0xff, w);
    memset(f + w * h, 128, w * h / 2);
    ev(DMR_EV_PREVIEW_FRAME, gen, slot, size, NULL, 0, -1);
    slot = (slot + 1) % SLOTS;
    frame++;
  }
  return arg;
}

static void picture(void)
{
  FILE *f = fopen(jpeg_path, "rb");
  if (!f) { ev(DMR_EV_ERROR, 1, 0, 0, NULL, 0, -1); return; }
  char buf[1 << 16];
  int fd = memfd_create("jpeg", 0);
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0)
    write(fd, buf, n);
  fclose(f);
  previewing = 0;
  ev(DMR_EV_SHUTTER, 0, 0, 0, NULL, 0, -1);
  ev(DMR_EV_COMPRESSED_IMAGE, 0, 0, 0, NULL, 0, fd);
  close(fd);
  fprintf(stderr, "fakehost: picture sent\n");
}

int main(int argc, char **argv)
{
  if (argc < 3) { fprintf(stderr, "usage: fakehost SOCKET JPEG\n"); return 1; }
  jpeg_path = argv[2];
  int l = socket(AF_UNIX, SOCK_SEQPACKET, 0);
  struct sockaddr_un a = { .sun_family = AF_UNIX };
  strncpy(a.sun_path, argv[1], sizeof a.sun_path - 1);
  unlink(argv[1]);
  if (bind(l, (void *)&a, sizeof a) || listen(l, 1)) { perror("bind"); return 1; }
  signal(SIGCHLD, SIG_IGN);
  for (;;) {
    sock = accept(l, NULL, NULL);
    if (sock < 0) continue;
    if (fork() == 0) break;   /* child serves this connection */
    close(sock);
  }
  close(l);
  pthread_t t;
  pthread_create(&t, NULL, preview, NULL);

  struct dmr_msg h;
  char *buf = malloc(DMR_MAX_PAYLOAD + 1);
  int fd;
  while (dmr_recv(sock, &h, buf, &fd) == 0) {
    int ra = 1, rb = 0, rc = 0;
    const void *p = NULL;
    uint32_t len = 0;
    DroidMediaCameraConstants k;
    if (fd >= 0) close(fd);
    switch (h.op) {
    case DMR_FRAME_DONE: continue;
    case DMR_GET_NUMBER_OF_CAMERAS: ra = 2; break;
    case DMR_GET_INFO: rb = h.a == 0; rc = h.a == 0 ? 90 : 270; break;
    case DMR_CAMERA_CONSTANTS:
      memset(&k, 0, sizeof k);
      k.CAMERA_FRAME_CALLBACK_FLAG_ENABLE_MASK = 1;
      k.CAMERA_FRAME_CALLBACK_FLAG_ONE_SHOT_MASK = 2;
      k.CAMERA_FRAME_CALLBACK_FLAG_COPY_OUT_MASK = 4;
      k.CAMERA_FRAME_CALLBACK_FLAG_CAMCORDER = 5;
      k.CAMERA_FRAME_CALLBACK_FLAG_CAMERA = 5;
      k.CAMERA_FRAME_CALLBACK_FLAG_BARCODE_SCANNER = 7;
      k.CAMERA_MSG_ERROR = 0x1; k.CAMERA_MSG_SHUTTER = 0x2; k.CAMERA_MSG_FOCUS = 0x4;
      k.CAMERA_MSG_ZOOM = 0x8; k.CAMERA_MSG_PREVIEW_FRAME = 0x10;
      k.CAMERA_MSG_VIDEO_FRAME = 0x20; k.CAMERA_MSG_POSTVIEW_FRAME = 0x40;
      k.CAMERA_MSG_RAW_IMAGE = 0x80; k.CAMERA_MSG_COMPRESSED_IMAGE = 0x100;
      k.CAMERA_MSG_RAW_IMAGE_NOTIFY = 0x200; k.CAMERA_MSG_PREVIEW_METADATA = 0x400;
      k.CAMERA_MSG_FOCUS_MOVE = 0x800; k.CAMERA_MSG_ALL_MSGS = 0xffff;
      p = &k; len = sizeof k;
      break;
    case DMR_START_PREVIEW: previewing = 1; break;
    case DMR_STOP_PREVIEW: previewing = 0; break;
    case DMR_SET_PARAMETERS: buf[h.len] = 0; set_params(buf); break;
    case DMR_GET_PARAMETERS: p = params; len = strlen(params) + 1; break;
    case DMR_TAKE_PICTURE: picture(); break;
    case DMR_START_AUTO_FOCUS: ev(DMR_EV_FOCUS, 1, 0, 0, NULL, 0, -1); break;
    }
    fprintf(stderr, "fakehost: op %u -> %d\n", h.op, ra);
    ev(h.op | DMR_REPLY, ra, rb, rc, p, len, -1);
  }
  fprintf(stderr, "fakehost: client gone\n");
  return 0;
}
