#!/bin/sh
# Bookworm armhf only. The forky arm64 rootfs uses Xorg 21.1.26's own glamor,
# which already has the BGRA change; glamor-stale-oom.patch still applies to it
# and is not in the image yet.
# Builds Debian bookworm's libglamoregl.so with the patches below, in
# buildvm's bookworm armhf chroot. Usage: build.sh [chroot]
#
# glamor-stale-oom.patch: a failed glReadPixels/glTexSubImage on a buffer the
#   CPU cannot map leaves GL_OUT_OF_MEMORY pending; the next texture
#   allocation took it for its own, the pixmap lost its texture and could not
#   be exported, so mcompositor showed black windows in animations.
# glamor-gles-bgra.patch: 21.1.7 backs GLES pixmaps with GL_RGBA textures
#   holding X's BGRA bytes; exporting one (DRI3, compositing) into an ARGB8888
#   GBM bo swapped red and blue. The upstream 21.1.x change to GL_BGRA.
# Installs the stripped module into the Titan device overlay.
set -e
C=${1:-$HOME/MeeGo/telephony/chroot-bookworm-armhf}
V=2:21.1.7-3+deb12u12
here=$(cd "$(dirname "$0")" && pwd)
sudo mkdir -p "$C/build/glamor"
sudo cp "$here/glamor-stale-oom.patch" "$here/glamor-gles-bgra.patch" "$C/build/glamor/"
sudo chroot "$C" sh -ec "
cd /build/glamor
grep -q deb-src /etc/apt/sources.list /etc/apt/sources.list.d/* 2>/dev/null ||
    echo 'deb-src http://deb.debian.org/debian bookworm main' > /etc/apt/sources.list.d/src.list
apt-get update -qq
DEBIAN_FRONTEND=noninteractive apt-get build-dep -y -qq xorg-server=$V
rm -rf xorg-server-21.1.7
apt-get source -qq xorg-server=$V
cd xorg-server-21.1.7
patch -p1 < ../glamor-stale-oom.patch
patch -p1 < ../glamor-gles-bgra.patch
./configure -q --prefix=/usr --disable-static --enable-xorg --enable-glamor \
    --disable-xvfb --disable-xnest --disable-xephyr --disable-docs --disable-devel-docs
make -j\$(nproc) -C include
make -j\$(nproc) -C glamor
make -j\$(nproc) -C hw/xfree86/glamor_egl
strip --strip-unneeded hw/xfree86/glamor_egl/.libs/libglamoregl.so
"
out=$here/../../device-overlay/titan2-elite/usr/lib/xorg/modules
mkdir -p "$out"
cp "$C/build/glamor/xorg-server-21.1.7/hw/xfree86/glamor_egl/.libs/libglamoregl.so" "$out/"
echo "built $out/libglamoregl.so"
