#!/bin/sh
# Builds ../../packages-extra/ngfd_<ver>_armhf.deb: Sailfish OS ngfd for the
# armhf rootfs, with the N9's event definitions (assemble-config.sh) and the
# front D-Bus name that ohm used to own (0001). In an armhf chroot (needs
# sudo, mmdebstrap and qemu-arm binfmt), like src/telepathy-ring.
#
# libprofile: profiled's header against Harmattan's libprofile.so.0 (same
# API, no Harmattan dev package). ohm-ext/route.h is header-only and needed by
# the stream-restore plugin. No mce/callstate plugins: nothing serves them.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
DFL=${DFL:-$HERE/../../dfl-debs}
WORK=${WORK:-$HOME/ngfd-build}
C=$WORK/chroot-bookworm-armhf
NGFD_REV=3372625b3a221fdbdcc3dbb225e93df34ac307c0      # sailfishos/ngfd 1.4.13
PROFILED_REV=34e886a41715ce2409c0750e71887d010280fa8f  # sailfishos/profiled
OHM_REV=56a3057bed520c16a1d4be8631f67f8c7ebe9d0d       # sailfishos/ohm-plugins-misc
VER=1.4.13+meego1

mkdir -p "$WORK"
[ -d "$C" ] || sudo mmdebstrap --arch=armhf --variant=buildd \
    --include=build-essential,autoconf,automake,libtool,libtool-bin,pkgconf,git,ca-certificates,libglib2.0-dev,libdbus-1-dev,libpulse-dev,libgstreamer1.0-dev,libcanberra-dev,check \
    bookworm "$C" http://deb.debian.org/debian

B=$C/build
sudo rm -rf "$B/ngfd" "$B/stage" "$B/dep"
sudo mkdir -p "$B/dep/include/profiled" "$B/dep/include/ohm/ohm-ext"
sudo git clone -q https://github.com/sailfishos/ngfd.git "$B/ngfd"
sudo git -C "$B/ngfd" checkout -q $NGFD_REV
sudo git -C "$B/ngfd" submodule -q update --init
for p in "$HERE"/0*.patch; do sudo git -C "$B/ngfd" apply "$p"; done

T=$(mktemp -d)
git clone -q https://github.com/sailfishos/profiled.git "$T/profiled"
git -C "$T/profiled" checkout -q $PROFILED_REV
git clone -q https://github.com/sailfishos/ohm-plugins-misc.git "$T/ohm"
git -C "$T/ohm" checkout -q $OHM_REV
sudo cp "$T/profiled/libprofile.h" "$T/profiled/profileval.h" "$B/dep/include/profiled/"
sudo cp "$T/ohm/plugins/route/ohm-ext/route.h" "$B/dep/include/ohm/ohm-ext/"
rm -rf "$T"
sudo dpkg-deb -x "$DFL"/libprofile0_0.43.0-1+0m6_armhf.deb "$B/dep"
sudo ln -sf libprofile.so.0 "$B/dep/usr/lib/libprofile.so"
printf 'Name: profile\nDescription: Harmattan libprofile\nVersion: 0.43.0\nCflags: -I/build/dep/include\nLibs: -L/build/dep/usr/lib -lprofile\n' |
    sudo tee "$B/dep/profile.pc" >/dev/null
printf 'Name: ohm-ext-route\nDescription: OHM route extension header\nVersion: 2\nCflags: -I/build/dep/include/ohm\n' |
    sudo tee "$B/dep/ohm-ext-route.pc" >/dev/null

# Docs need doxygen and the tests are not run, so skip both.
sudo chroot "$C" /bin/sh -ec 'cd /build/ngfd
  sed -i "s/^SUBDIRS = .*/SUBDIRS = \$(ENABLE_DBUS) src data/" Makefile.am
  autoreconf -fi >/build/autogen.log 2>&1
  PKG_CONFIG_PATH=/build/dep ./configure --prefix=/usr --sysconfdir=/etc \
    --disable-systemd >/build/configure.log 2>&1
  make -j"$(nproc)" >/build/make.log 2>&1
  make install DESTDIR=/build/stage >/build/install.log 2>&1'

sudo "$HERE/assemble-config.sh" "$B/stage" "$DFL"/ngf-settings-rx71_0.33+0m7_armhf.deb
sudo "$HERE/make-deb.sh" "$B/stage" "$HERE/../../packages-extra" "$VER"
