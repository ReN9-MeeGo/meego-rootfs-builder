#!/bin/sh
# Builds Sailfish OS mce and dsme (plus their libraries) for the forky image in
# a podman forky container: everything for arm64, and libiphb0 for armhf too,
# since the M-A:same library must have the same version on both arches.
# Output goes to packages-sailfish/. Usage: build-forky.sh [arm64|armhf]...
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$here/../../packages-sailfish
mkdir -p "$out"
for arch in ${@:-arm64 armhf}; do
    case $arch in
    arm64) pkgs="libdsme mce-dev libngf usb-moded libiphb dsme mce"; keep='*' ;;
    armhf) pkgs="libdsme mce-dev libiphb"; keep='libiphb0_*' ;;
    esac
    podman run --rm --arch "$arch" -v "$here:/src:ro" -v "$out:/out" \
        docker.io/library/debian:forky sh -ec "
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential devscripts equivs git ca-certificates >/dev/null
for p in $pkgs; do
    set -- \$(grep \"^\$p \" /src/sources)
    echo \"== \$p \$2 ($arch)\"
    git clone -q --depth 1 --recurse-submodules --shallow-submodules -b \"\$2\" \"\$3\" /b/\$p 2>/dev/null
    rm -rf /b/\$p/debian /b/\$p/.git
    cp -a /src/packaging/\$p/debian /b/\$p/
    for q in /src/packaging/\$p/patches/*.patch; do
        [ -e \"\$q\" ] && patch -s -d /b/\$p -p1 < \"\$q\"
    done
    cd /b/\$p
    mk-build-deps -i -r -t 'apt-get -y -qq --no-install-recommends' debian/control >/dev/null
    dpkg-buildpackage -b -us -uc -j\$(nproc) > /b/\$p.log 2>&1 || { tail -40 /b/\$p.log; exit 1; }
    cd /b
    debs=\$(ls *.deb | grep -v -e -dbgsym_ -e -build-deps_)
    apt-get install -y -qq --allow-downgrades \$(echo \$debs | sed 's#\([^ ]*\)#./\1#g') >/dev/null
    for d in \$debs; do case \$d in $keep) cp \$d /out/ ;; esac; done
    rm -f *.deb *.buildinfo *.changes
done
"
done
ls -1 "$out"
