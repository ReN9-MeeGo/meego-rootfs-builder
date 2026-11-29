#!/bin/sh
# Builds Debian bookworm's libglamoregl.so with glamor-gles-bgra.patch, in
# buildvm's bookworm armhf chroot. Usage: build.sh [chroot]
#
# 21.1.7 backs GLES pixmaps with GL_RGBA textures that hold X's BGRA bytes.
# Exporting one (DRI3, compositor) copies it into a real ARGB8888 GBM bo, which
# swaps red and blue. The patch is the 21.1.x upstream change to GL_BGRA.
# Installs the stripped module into the Titan device overlay.
set -e
C=${1:-$HOME/MeeGo/telephony/chroot-bookworm-armhf}
V=2:21.1.7-3+deb12u12
here=$(cd "$(dirname "$0")" && pwd)
sudo mkdir -p "$C/build/glamor"
sudo cp "$here/glamor-gles-bgra.patch" "$C/build/glamor/"
sudo chroot "$C" sh -ec "
cd /build/glamor
grep -q deb-src /etc/apt/sources.list /etc/apt/sources.list.d/* 2>/dev/null ||
    echo 'deb-src http://deb.debian.org/debian bookworm main' > /etc/apt/sources.list.d/src.list
apt-get update -qq
DEBIAN_FRONTEND=noninteractive apt-get build-dep -y -qq xorg-server=$V
rm -rf xorg-server-21.1.7
apt-get source -qq xorg-server=$V
cd xorg-server-21.1.7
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
