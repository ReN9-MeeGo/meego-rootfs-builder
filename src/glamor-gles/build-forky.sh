#!/bin/sh
# Forky arm64 counterpart of build.sh: Debian's Xorg 21.1.26 already has the
# GL_BGRA change, so only glamor-stale-oom.patch is applied. Runs in an arm64
# forky container (qemu on an x86 host) and installs the stripped module into
# the Titan device overlay. The version must match the image's
# xserver-xorg-core. Usage: build-forky.sh [version]
set -e
V=${1:-2:21.1.26-1}
here=$(cd "$(dirname "$0")" && pwd)
out=$here/../../device-overlay/titan2-elite/usr/lib/xorg/modules
mkdir -p "$out"
podman run --rm --arch arm64 -v "$here:/src:ro" -v "$out:/out" docker.io/library/debian:forky sh -ec "
sed -i 's/^Types: deb\$/Types: deb deb-src/' /etc/apt/sources.list.d/debian.sources 2>/dev/null || true
apt-get update -qq
DEBIAN_FRONTEND=noninteractive apt-get build-dep -y -qq xorg-server=$V >/dev/null
DEBIAN_FRONTEND=noninteractive apt-get install -y -qq dpkg-dev >/dev/null
mkdir -p /build && cd /build
apt-get source -qq xorg-server=$V
cd xorg-server-*/
patch -p1 < /src/glamor-stale-oom.patch
./configure -q --prefix=/usr --disable-static --enable-xorg --enable-glamor \
    --disable-xvfb --disable-xnest --disable-xephyr --disable-docs --disable-devel-docs
make -j\$(nproc) -C include >/dev/null
make -j\$(nproc) -C glamor >/dev/null
make -j\$(nproc) -C hw/xfree86/glamor_egl >/dev/null
strip --strip-unneeded hw/xfree86/glamor_egl/.libs/libglamoregl.so
rm -f /out/libglamoregl.so
cp hw/xfree86/glamor_egl/.libs/libglamoregl.so /out/
"
echo "built $out/libglamoregl.so"
