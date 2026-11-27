#!/bin/sh
# Packs the ngfd install tree into packages-extra's ngfd deb. 1.4.0 > the
# DFL's 0.59, so apt takes this one; it carries the N9 event files itself,
# hence Replaces/Conflicts ngf-settings-rx71.
# Usage: make-deb.sh <stage> <out-dir> <version>
set -e
S=$1
V=$3
P=$(mktemp -d)
cp -a "$S"/. "$P"/
rm -rf "$P"/usr/include "$P"/usr/lib/pkgconfig
find "$P" -name '*.la' -delete
rm -f "$P"/usr/lib/ngf/libngfd_fake.so "$P"/usr/lib/ngf/libngfd_null.so
mkdir -p "$P"/DEBIAN
cat > "$P"/DEBIAN/control <<CTL
Package: ngfd
Version: $V
Architecture: armhf
Maintainer: MeeGo rootfs builder <nobody@localhost>
Depends: libc6, libglib2.0-0, libdbus-1-3, libpulse0, libpulse-mainloop-glib0, libcanberra0, libprofile0, libgstreamer1.0-0, gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, gstreamer1.0-pulseaudio
Replaces: ngf-settings-rx71
Conflicts: ngf-settings-rx71
Provides: ngf-settings-rx71
Description: Non-graphic feedback daemon (Sailfish OS ngfd, N9 events)
 Sailfish OS ngfd $V built for the MeeGo rootfs, with the N9's
 ngf-settings-rx71 event definitions (src/ngfd in rootfs-builder-debos).
CTL
echo /etc/dbus-1/system.d/ngfd.conf > "$P"/DEBIAN/conffiles
dpkg-deb --root-owner-group -Zxz -b "$P" "$2/ngfd_${V}_armhf.deb"
rm -rf "$P"
[ -n "$SUDO_UID" ] && chown "$SUDO_UID:$SUDO_GID" "$2/ngfd_${V}_armhf.deb"
