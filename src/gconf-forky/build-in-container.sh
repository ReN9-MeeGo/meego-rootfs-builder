#!/bin/bash
set -e
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential devscripts equivs >/dev/null
cd /work && rm -rf src
# dpkg-source applies the quilt patches; then swap in the forky packaging.
dpkg-source --no-check -x gconf_3.2.6-8.dsc src
rm -f src/debian/compat
cp debian/control debian/rules debian/changelog debian/libgconf2-dev.install src/debian/
cd src && mk-build-deps -i -r -t "apt-get -y -qq --no-install-recommends" debian/control >/dev/null
dpkg-buildpackage -b -uc -us -j$(nproc)
