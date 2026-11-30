#!/bin/sh
# Fix up the local repo's MeeGo debs for a forky arm64 rootfs. Usage: $0 <repo dir>
#  - "Architecture: all" becomes armhf: as all they would count as arm64 and
#    their unqualified deps on MeeGo libraries (armhf only) could never be met.
#  - Prelinked ARM ELFs get their RELA tables turned back into REL, which
#    glibc after 2.36 requires on ARM (see arm-rela2rel.py).
set -e
here=$(cd "$(dirname "$0")" && pwd)
cd "$1"
na=0; np=0
for d in *.deb; do
    t=$(mktemp -d)
    dpkg-deb -R "$d" "$t/x"
    out="$d"
    if grep -q '^Architecture: all$' "$t/x/DEBIAN/control"; then
        sed -i 's/^Architecture: all$/Architecture: armhf/' "$t/x/DEBIAN/control"
        out="${d%_all.deb}_armhf.deb"
        na=$((na + 1))
    fi
    changed=$(python3 "$here/arm-rela2rel.py" "$t/x" | sed -n "s|^$t/x/\(.*\): .*|\1|p")
    if [ -n "$changed" ]; then
        np=$((np + 1))
        if [ -f "$t/x/DEBIAN/md5sums" ]; then
            for f in $changed; do
                sum=$(md5sum "$t/x/$f" | cut -d' ' -f1)
                sed -i "s|^[0-9a-f]*  $f\$|$sum  $f|" "$t/x/DEBIAN/md5sums"
            done
        fi
    fi
    if [ "$out" != "$d" ] || [ -n "$changed" ]; then
        chmod 0755 "$t/x/DEBIAN"
        dpkg-deb -Zxz -b "$t/x" "$t/out.deb" >/dev/null
        # rm first: never write through a hardlink into the source tree.
        rm -f "$d"
        mv "$t/out.deb" "$out"
    fi
    rm -rf "$t"
done
echo "dfl-fixup: $na all debs made armhf, $np debs un-prelinked"
