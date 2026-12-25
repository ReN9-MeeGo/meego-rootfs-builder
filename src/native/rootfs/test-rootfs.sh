#!/bin/bash
# Boot the packed rootfs under qemu + Xvfb. Results in $WORK/rootfs/test.
# KEEP=SECS NAME=x keeps the session up for "podman exec x"; T is the time limit.
here=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-$HOME/MeeGo/meego-arm64-home}
out=$WORK/rootfs; mkdir -p "$out/test"
exec timeout ${T:-120} podman run --rm --arch amd64 --cap-add SYS_ADMIN --shm-size 512m -e BOOT -e APP -e KEEP ${NAME:+--name $NAME} \
    -v "$here/../binfmt.sh:/binfmt.sh:ro" -v "$here:/s:ro" -v "$out/test:/out" \
    -v "$out/meego-arm64-home-titan2-elite.tar.gz:/rootfs.tar.gz:ro" localhost/meego-test-forky bash /s/test-inner.sh
