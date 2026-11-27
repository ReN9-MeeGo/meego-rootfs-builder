#!/bin/sh
# Builds audio-shim for the armhf rootfs in buildvm's bookworm armhf chroot
# (needs libpulse-dev, libglib2.0-dev). Usage: build.sh <chroot>
set -e
C=${1:-$HOME/MeeGo/telephony/chroot-bookworm-armhf}
cd "$(dirname "$0")"
sudo mkdir -p "$C/build/audio-shim"
sudo cp audio_shim.c "$C/build/audio-shim/"
sudo chroot "$C" sh -ec 'cd /build/audio-shim
  gcc -O2 -Wall -Wextra -o audio-shim audio_shim.c \
    $(pkg-config --cflags --libs gio-2.0 libpulse libpulse-mainloop-glib)'
cp "$C/build/audio-shim/audio-shim" .
