#!/bin/sh
# Cross-build Qt 4.8.7 for arm64 from Debian's last qt4-x11 source (-20) in a
# forky amd64 container. GLES2 + EGL like Harmattan, so the MeeGo graphics
# system and QMeeGoGraphicsSystemHelper get built.
# Usage: build-forky.sh [configure|make|install|shell]   (default: all three)
# WORK (default ~/MeeGo/qt4-arm64) holds dl/, the unpacked src/, build/, install/.
set -e
here=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-$HOME/MeeGo/qt4-arm64}
V=4.8.7+dfsg-20
IMG=localhost/qt4-cross-forky
JOBS=${JOBS:-6}
steps=${*:-configure make install}
# Only the interactive shell step reads stdin; podman -i would swallow a caller's heredoc.
case "$steps" in shell) TTY=-it ;; *) TTY= ;; esac

podman image exists $IMG || podman build --arch amd64 -t $IMG -f "$here/Containerfile" "$here"

mkdir -p "$WORK/dl"
cd "$WORK/dl"
for f in 051d10326cb95eda77a6834eace7fc929dbe4676:qt4-x11_4.8.7+dfsg.orig.tar.xz \
         3d56d6377470bc961ab3256dceb0b98c445414c7:qt4-x11_$V.debian.tar.xz \
         c6b8eb13ae15b940df64e00f42f0722fd42273cb:qt4-x11_$V.dsc; do
    h=${f%%:*}; n=${f#*:}
    [ -f "$n" ] || curl -sfL -o "$n" "https://snapshot.debian.org/file/$h"
    echo "$h  $n" | sha1sum -c --quiet -
done

podman run --rm $TTY --arch amd64 -v "$here:/recipe:ro" -v "$WORK:/work" -w /work $IMG sh -ec "
# dpkg-source applies Debian's patch series; ours go on top once.
[ -d src ] || dpkg-source -x dl/qt4-x11_$V.dsc src >/dev/null
if [ ! -f src/.recipe-patched ]; then
    for p in \$(cat /recipe/patches/series); do patch -d src -p1 < /recipe/patches/\$p; done
    touch src/.recipe-patched
fi
for m in /recipe/mkspecs/*; do rm -rf src/mkspecs/\${m##*/}; cp -r \$m src/mkspecs/; done
ML=/usr/lib/aarch64-linux-gnu
mkdir -p build && cd build
for s in $steps; do case \$s in
configure)
    # Debian's include/ is stale; configure regenerates it with syncqt.
    rm -rf ../src/include
    ../src/configure -confirm-license -opensource -fast -verbose \
        -prefix /usr -bindir \$ML/qt4/bin -libdir \$ML -headerdir /usr/include/qt4 \
        -datadir /usr/share/qt4 -plugindir \$ML/qt4/plugins -importdir \$ML/qt4/imports \
        -translationdir /usr/share/qt4/translations -sysconfdir /etc/xdg \
        -platform linux-host-g++ -xplatform linux-aarch64-gnu-g++ -arch aarch64 -force-pkg-config \
        -opengl es2 -no-openvg -no-webkit -no-phonon -no-multimedia -no-audio-backend \
        -no-qt3support -no-javascript-jit -no-openssl -no-icu -no-gtkstyle -no-cups \
        -no-nis -no-pch -no-rpath -no-separate-debug-info -optimized-qmake \
        -script -scripttools -declarative -svg -xmlpatterns -dbus-linked -glib \
        -system-zlib -system-libpng -system-libjpeg -system-libtiff -system-sqlite \
        -plugin-sql-sqlite -no-sql-mysql -no-sql-psql -no-sql-odbc -no-sql-tds \
        -no-sql-ibase -no-sql-sqlite2 \
        -make libs -make tools \
        2>&1 | tee configure.log ;;
make) make -j$JOBS 2>&1 | tee make.log | grep -E 'error|Error|^make.*Leaving' | grep -v Wno-error | tail -200 ;;
install) rm -rf /work/install; make install INSTALL_ROOT=/work/install >/dev/null ;;
shell) exec bash ;;
esac; done
"
