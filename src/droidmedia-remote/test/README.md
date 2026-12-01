# Testing droidcamsrc without a phone

`fakehost` speaks the droidmedia-remote protocol on x86: Titan 2 Elite camera parameters, a
moving NV21 gradient as preview, and a given JPEG for every take_picture. The ARM side runs
under qemu-user against the built container rootfs.

    gcc -I.. -I../droidmedia -o fakehost fakehost.c -lpthread
    ./fakehost /tmp/dm.sock some.jpg &

Build `st.c` / `cb.c` with the Madde gcc (`-lgstreamer-0.10 -lgobject-2.0 -lglib-2.0`, plus
`-lgstpbutils-0.10` for cb), then:

    R=.../output/debian-meego-bookworm
    DROIDMEDIA_REMOTE_SOCKET=/tmp/dm.sock GST_DROIDCAMSRC_CONF=.../data/gstdroidcamsrc.conf \
    GST_REGISTRY_FORK=no GST_PLUGIN_SYSTEM_PATH=$R/usr/lib/gstreamer-0.10 \
    LD_LIBRARY_PATH=<dir with libdroidmedia-remote.so> \
    qemu-arm-static -L $R ./cb libgstdroidcamsrc.so libgstmultifile.so libgstjpeg.so libgstmatroska.so

Load plugins by file as above; under qemu they are not picked up from GST_PLUGIN_PATH.
multifile, jpeg and matroska come from the N9 chroot (`arm-qemu-rm680-chroot`).
