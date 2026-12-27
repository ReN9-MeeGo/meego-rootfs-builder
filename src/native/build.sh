#!/bin/bash
# Cross-build MeeGo packages for arm64 on top of our Qt 4.8.7 (see README.md).
# Usage: build.sh [-k] PKG...   -k keeps the previous build tree (incremental).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-$HOME/MeeGo/meego-arm64}
QT4=${QT4:-$HOME/MeeGo/qt4-arm64}
IMG=localhost/meego-cross-forky
JOBS=${JOBS:-4}
keep=; [ "${1:-}" = -k ] && { keep=1; shift; }
mkdir -p "$WORK"/{src,build,debs}

podman image exists $IMG || podman build --arch amd64 -t $IMG -f "$here/Containerfile" "$here"

# pkg_git PKG: clone the sources of PKG if needed and print where they are.
pkg_git() {
    ( . "$here/pkgs/$1/source"; s=$WORK/src/$1
    [ -d "$s" ] || git clone -q "$URL" "$s"
    git -C "$s" cat-file -e "$REV^{commit}" 2>/dev/null || git -C "$s" fetch -q "$URL" '+refs/heads/*:refs/remotes/origin/*'
    echo "$s" )
}
# pkg_files PKG PATH...: tar of files from the pinned sources of another package.
pkg_files() { ( s=$(pkg_git "$1"); . "$here/pkgs/$1/source"; shift; git -C "$s" archive "$REV" "$@" ) }

for p; do
    d=$here/pkgs/$p b=$WORK/build/$p
    unset URL REV TARBALL DVD SHA1
    [ -f "$d/source" ] && . "$d/source"
    if [ -z "$keep" ] || [ ! -d "$b/src" ]; then
        rm -rf "$b"; mkdir -p "$b/src"
        if [ -n "${URL:-}" ]; then
            git -C "$(pkg_git "$p")" archive "$REV" | tar x -C "$b/src"
            if [ -n "${TARBALL:-}" ]; then
                mkdir "$b/up"; tar xf "$b/src/$TARBALL" --strip-components=1 -C "$b/up"
                rm -rf "$b/src"; mv "$b/up" "$b/src"
            fi
        fi
        if [ -n "${DVD:-}" ]; then
            [ -f "$WORK/src/$DVD" ] || python3 -I "$here/dvd-get.py" "$DVD" "$WORK/src"
            echo "$SHA1  $WORK/src/$DVD" | sha1sum -c --quiet
            tar xzf "$WORK/src/$DVD" --strip-components=1 -C "$b/src"
        fi
        rm -rf "$b/src/debian"
        [ ! -f "$d/prepare.sh" ] || (cd "$b" && . "$d/prepare.sh")
        if [ -f "$d/patches/series" ]; then
            while read -r f; do patch -s -d "$b/src" -p1 < "$d/patches/$f"; done < "$d/patches/series"
        fi
    fi
    # -Werror is hopeless with a compiler 15 years newer than the code.
    find "$b/src" -name '*.pr[iof]' -exec sed -i 's/ -Werror\b//' {} +
    mkdir -p "$b/src/debian"; cp -rL "$d/debian/." "$b/src/debian/"
    # With this stamp debhelper skips the build, also when sources changed.
    rm -f "$b"/*.deb "$b/src/debian/debhelper-build-stamp"
    podman run --rm --arch amd64 --cap-add SYS_ADMIN -v "$here/binfmt.sh:/binfmt.sh:ro" -v "$b:/b" -v "$WORK/debs:/debs" -v "$here/../../packages-sailfish:/sailfish:ro" -v "$QT4/install:/qt4:ro" \
 -e JOBS="$JOBS" -w /b/src $IMG bash -ec '
        . /binfmt.sh
        export DEBIAN_FRONTEND=noninteractive
        mkdir /repo && cp /debs/*.deb /sailfish/{mce-dev,usb-moded-dev}_*.deb /sailfish/lib{dsme,iphb}*_arm64.deb /repo/ && cd /repo && apt-ftparchive packages . > Packages && cd /b/src
        echo "deb [trusted=yes] file:/repo ./" > /etc/apt/sources.list.d/local.list
        apt-get update -qq
        apt-get build-dep -y -qq --no-install-recommends -aarm64 ./ >/tmp/apt.log 2>&1 || { tail -40 /tmp/apt.log; exit 1; }
        export PATH=/usr/lib/aarch64-linux-gnu/qt4/bin:$PATH
        export PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig
        export DEB_BUILD_OPTIONS="nocheck parallel=$JOBS"
        dpkg-buildpackage -aarm64 -b -uc -us -nc
        ' > "$b/build.log" 2>&1 || { echo "FAILED $p, see $b/build.log"; grep -nE '(error|\*\*\*)[: ]' "$b/build.log" | head -30; tail -15 "$b/build.log"; exit 1; }
    for f in "$b"/*.deb; do n=$(basename "$f"); rm -f "$WORK/debs/${n%%_*}"_*; cp "$f" "$WORK/debs/"; echo "built $n"; done
done
