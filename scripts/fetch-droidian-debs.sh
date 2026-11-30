#!/bin/bash
#
# Fetch the Droidian/Halium bring-up packages used by the `device` flavor into
# packages-droidian/. They are overlaid into the same local repo as the MeeGo
# debs (see meego-rebuild.yaml), so apt resolves their Debian deps normally.
#
# Droidian's archive is Debian forky like this rootfs, so its arm64 builds
# install as-is.
#
# Droidian's `droidian+http` apt transport is not needed: it only resolves the
# snapshot name, and the underlying archive is plain HTTP at
#   $BASE/dists/rolling/main/binary-<arch>/Packages.gz
# Indexes are .gz, not .xz. The plain /dists/... path (without /snapshots/<ver>)
# returns 403.
#
# Usage: scripts/fetch-droidian-debs.sh

set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/packages-droidian"
BASE="http://releases.droidian.org/snapshots/next"

mkdir -p "$OUT"

# Pinned pool paths from the `next` snapshot (checked 2026-11-30). Refresh by grepping
# Filename: out of $BASE/dists/rolling/main/binary-{all,arm64}/Packages.gz.
# The rootfs is forky arm64 (armhf only for MeeGo), so arm64 builds run as-is.
DEBS=(
    # lxc-android: the Halium container itself -- lxc@android.service, the
    # container config, mount-android.sh and the udev rules. Architecture: all.
    "pool/d4/74/lxc-android_39+git20250906140358.64f9b2f.next.production_all.deb"
    # hybris-usb: usb-tethering.service + its udhcpd config. 5.x, because forky
    # dropped isc-dhcp-server. Architecture: all.
    "pool/4e/02/hybris-usb_5.0.0+git20260814234006.bf224a5.next.production_all.deb"
    # /android, /vendor -> /android/vendor etc. mount points and symlinks that
    # mount-android.sh and the container config expect. Architecture: all.
    "pool/64/be/android-base-files_11+git20240823200557.5b0eb62.next.production_all.deb"
    # Android uid/gid allocations as a sysusers.d fragment. Architecture: all.
    # NOTE: this one has a Pre-Depends (not Depends) on runonce (>= 2), so
    # runonce must be fetched too or the apt action fails with
    # "PreDepends: runonce (>= 2) but it is not installable".
    "pool/af/ae/android-base-passwd_11+git20240823200557.5b0eb62.next.production_all.deb"
    # runonce: first-boot script runner, pulled in by android-base-passwd's
    # Pre-Depends. Pure shell + systemd units, Depends: systemd. Architecture: all.
    "pool/05/92/runonce_5+git20241110162603.e0f704d.next.production_all.deb"
    # halium-wrappers: android-service@.service + the lxc-exec helpers, required
    # by lxc-android (>= 5). /usr/bin/waitforservice links libhybris, which
    # this rootfs does not have yet; the container itself does not need it.
    "pool/d8/30/halium-wrappers_22+git20250120213942.b5ab6eb.next.production_arm64.deb"
    # parse-android-dynparts: mount-android.sh calls it at runtime to map the
    # `super` dynamic partition before mounting vendor/system.
    "pool/ca/b2/parse-android-dynparts_0.0.0+git20210414-5+z1+git20240101144557.b776ff2.next.production_arm64.deb"
)

for f in "${DEBS[@]}"; do
    name="$(basename "$f")"
    if [ -f "$OUT/$name" ]; then
        echo "  have  $name"
        continue
    fi
    echo "  fetch $name"
    curl -fsSL -o "$OUT/$name" "$BASE/$f"
done

echo "Done -> $OUT"
