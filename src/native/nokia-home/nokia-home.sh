#!/bin/bash
# Compile the reconstructed Nokia home app for arm64, or start it under qemu + Xvfb.
# Usage: nokia-home.sh compile|run   (works on a copy, results in $WORK/nokia-home)
set -e
here=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-$HOME/MeeGo/meego-arm64-home}
SRC=${SRC:-$HOME/MeeGo/meegotouchhome-nokia-match}
QT4=${QT4:-$HOME/MeeGo/qt4-arm64}
DFL=${DFL:-$(echo "$HOME"/MeeGo/DFL61*_debs)}
out=$WORK/nokia-home; mkdir -p "$out/run"
common=(--rm --arch amd64 --cap-add SYS_ADMIN -v "$here/../binfmt.sh:/binfmt.sh:ro" -v "$here/$1-inner.sh:/inner.sh:ro"
        -v "$WORK/debs:/debs:ro" -v "$here/../../../packages-sailfish:/sailfish:ro")
case $1 in
compile)
    rm -rf "$out/app"; mkdir "$out/app"; cp -r "$SRC"/{src,include,tools} "$out/app/"
    # libthumbnailer-dev has the real header.
    rm -f "$out/app/include/compat/thumbnailer.h"
    podman run "${common[@]}" -v "$out/app:/app" -v "$QT4/install:/qt4:ro" localhost/meego-cross-forky bash /inner.sh ;;
run)
    timeout 260 podman run "${common[@]}" --shm-size 512m -v "$DFL:/dfl:ro" -v "$out/app/out:/app:ro" -v "$out/run:/out" \
        localhost/meego-test-forky bash /inner.sh ;;
esac
