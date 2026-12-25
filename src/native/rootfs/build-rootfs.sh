#!/bin/bash
# Turn the forky image (arm64 base, armhf MeeGo) into one with the native home
# app, compositor, swipe plugin and theme daemon. Output: $WORK/rootfs/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/../../.." && pwd)
WORK=${WORK:-$HOME/MeeGo/meego-arm64-home}
BASE=${BASE:-$HOME/MeeGo/rootfs-builder-multilib/output/debian-meego-forky-arm64-titan2-elite.tar.gz}
out=$WORK/rootfs; mkdir -p "$out/debs"
podman image exists localhost/meego-forky-base || podman import --arch arm64 "$BASE" localhost/meego-forky-base
for f in "$WORK"/debs/*.deb; do
    case $f in *dbgsym*|*-dev_*|*cross-tools*|*/meegotouchhome-qt48_*) ;; *) cp -u "$f" "$out/debs/" ;; esac
done
# kbase Mesa with X11 for both architectures (src/native/README.md), optional.
mkdir -p "$WORK/mesa"
podman run --rm --arch amd64 --cap-add SYS_ADMIN -v "$here/../binfmt.sh:/binfmt.sh:ro" -v "$here:/s:ro" \
    -v "$out/debs:/native:ro" -v "$top:/top:ro" -v "$WORK/mesa:/mesa:ro" -v "$out:/out" \
    --mount type=image,src=localhost/meego-forky-base,dst=/r,rw=true localhost/meego-test-forky bash /s/build-inner.sh
