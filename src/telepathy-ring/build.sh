#!/bin/sh
# Builds Sailfish's ofono telepathy-ring for the armhf container, against
# bookworm's telepathy-glib/dbus-glib (what the rootfs has), in an armhf
# chroot (needs sudo, mmdebstrap and qemu-arm binfmt).
# Output: ../../ut-overlay/usr/lib/telepathy/telepathy-ring and
# ../../ut-overlay/usr/share/telepathy/managers/ring.manager.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-$HOME/telepathy-ring-build}
C=$WORK/chroot-bookworm-armhf
REV=53a2452  # github.com/sailfishos/telepathy-ring master, 2026-03
mkdir -p "$WORK"
[ -d "$C" ] || sudo mmdebstrap --arch=armhf --variant=buildd \
    --include=build-essential,autoconf,automake,libtool,pkgconf,libglib2.0-dev,libdbus-1-dev,libdbus-glib-1-dev,libtelepathy-glib-dev,uuid-dev,check,xsltproc,python3,libmission-control-plugins-dev,git,ca-certificates \
    bookworm "$C" http://deb.debian.org/debian
sudo rm -rf "$C/build"
sudo mkdir -p "$C/build"
sudo git clone -q https://github.com/sailfishos/telepathy-ring.git "$C/build/telepathy-ring"
sudo git -C "$C/build/telepathy-ring" checkout -q $REV
for p in "$HERE"/*.patch; do sudo git -C "$C/build/telepathy-ring" apply "$p"; done
sudo chroot "$C" /bin/sh -ec 'cd /build/telepathy-ring
  ./autogen.sh >/build/autogen.log 2>&1
  ./configure --prefix=/usr --libexecdir=/usr/lib/telepathy >/build/configure.log 2>&1
  make -j"$(nproc)" >/build/make.log 2>&1
  make install DESTDIR=/build/stage >/build/install.log 2>&1'
O=$HERE/../../ut-overlay
install -D -m755 "$C/build/stage/usr/lib/telepathy/telepathy-ring" "$O/usr/lib/telepathy/telepathy-ring"
install -D -m644 "$C/build/stage/usr/share/telepathy/managers/ring.manager" "$O/usr/share/telepathy/managers/ring.manager"
