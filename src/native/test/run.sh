#!/bin/bash
# Start the arm64 packages under qemu + Xvfb and take screenshots.
# Usage: run.sh app|comp|home   (results in $WORK/test/<mode>)
here=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-$HOME/MeeGo/meego-arm64}
DFL=${DFL:-$(echo "$HOME"/MeeGo/DFL61*_debs)}
out=$WORK/test/$1; rm -rf "$out"; mkdir -p "$out"
exec timeout ${T:-100} podman run --rm --arch amd64 --cap-add SYS_ADMIN --shm-size 512m \
    -v "$here:/t:ro" -v "$here/../binfmt.sh:/binfmt.sh:ro" -v "$WORK/debs:/debs:ro" -v "$DFL:/dfl:ro" \
    -v "$here/../../../packages-sailfish:/sailfish:ro" -v "$out:/out" \
    -e MODE="$1" localhost/meego-test-forky bash /t/inner.sh > "$out/run.log" 2>&1
