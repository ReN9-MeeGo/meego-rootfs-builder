# droidmedia-remote

The droidmedia camera API for the 32-bit MeeGo container, served from the 64-bit UT host.

droidmedia keeps the preview BufferQueue in the calling process, so that process must map
gralloc buffers. The Titan's vendor partition has no 32-bit libraries (no gralloc mapper),
so droidmedia cannot run in the armhf container. Instead:

- `droidmedia-host` (arm64, on the UT host) loads /system/lib64/libdroidmedia.so through
  libhybris and serves it on a unix socket. It re-executes itself with the libhybris linker
  preloaded (static TLS).
- `libdroidmedia-remote.so` (armhf, in the container) exports the droid_media_camera_* API
  and forwards it. Preview frames (NV21) arrive through preview_frame_cb from a 4-slot memfd
  ring; images (JPEG) through one memfd each. The buffer-queue calls are stubs.

Protocol: protocol.h. Socket: `$DROIDMEDIA_REMOTE_SOCKET`, default
/tmp/droidmedia-remote.sock in the container (= ~/.cache/meego/tmp on the host).

    make HOST_CC=aarch64-linux-gnu-gcc CONTAINER_CC="<Madde or armhf gcc>"
    droidmedia-host ~/.cache/meego/tmp/droidmedia-remote.sock

Status (2026-12-01, Titan 2 Elite): the droidmedia test from libqcamera-match's
port/droidmedia-test, run in the container through this library, gets both cameras, the
parameters, 1920x1080 preview at about 9 fps and a 4096x3072 JPEG. Recording is not
served yet.
