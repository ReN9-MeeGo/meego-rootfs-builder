# Unpack Debian's gconf 3.2.6-8 into src/; build.sh then overlays our packaging.
D=${GCONF_SRC:-$HOME/MeeGo/multilib-forky/gconf}
tar xf "$D/gconf_3.2.6.orig.tar.xz" --strip-components=1 -C src
tar xf "$D/gconf_3.2.6-8.debian.tar.xz" -C src
rm -f src/debian/compat
grep -v '^#' src/debian/patches/series | while read -r p; do [ -z "$p" ] || patch -s -d src -p1 < "src/debian/patches/$p"; done
rm -rf src/debian/patches
