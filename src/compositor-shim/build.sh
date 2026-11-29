#!/bin/sh
# Builds compositor-shim for the armhf rootfs in buildvm's bookworm armhf
# chroot (needs libglib2.0-dev). Usage: build.sh <chroot>
set -e
C=${1:-$HOME/MeeGo/telephony/chroot-bookworm-armhf}
here=$(cd "$(dirname "$0")" && pwd)
out=$here/../../device-overlay/titan2-elite/usr/sbin
cd "$(dirname "$0")"
sudo mkdir -p "$C/build/compositor-shim"
sudo cp compositor_shim.c "$C/build/compositor-shim/"
sudo chroot "$C" sh -ec 'cd /build/compositor-shim
  gcc -O2 -Wall -Wextra -o compositor-shim compositor_shim.c $(pkg-config --cflags --libs gio-2.0)'
cp "$C/build/compositor-shim/compositor-shim" "$out/"
