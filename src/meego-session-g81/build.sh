#!/bin/sh
# Builds the meego-session-g81 package. The shims come prebuilt from the overlays.
# Usage: build.sh [OUTDIR]
set -e
out=$(realpath "${1:-.}")
cd "$(dirname "$0")"
repo=../..
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
chmod 755 "$t"
cp -r root/. "$t"
install -d "$t/usr/sbin"
install -m755 $repo/ut-overlay/usr/sbin/audio-shim $repo/ut-overlay/usr/sbin/bme-shim \
    $repo/device-overlay/g81/usr/sbin/compositor-shim "$t/usr/sbin/"
install -m644 $repo/ut-overlay/usr/lib/libcredsstub.so $repo/ut-overlay/usr/lib/libmorientationcompat.so "$t/usr/lib/"
dpkg-deb --root-owner-group -Zgzip -b "$t" "$out"
