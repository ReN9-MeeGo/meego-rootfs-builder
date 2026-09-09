#!/bin/bash
#
# Fetch the Droidian/Halium bring-up packages used by the `device` flavor into
# packages-droidian/. They are overlaid into the same local repo as the MeeGo
# debs (see meego-rebuild.yaml), so apt resolves their Debian deps normally.
#
# Only packages that are Architecture: all, or whose armhf build actually runs
# on bookworm, are fetched here. Droidian's own archive is Debian forky/sid
# (glibc 2.42), so its armhf binaries generally need GLIBC/GLIBCXX symbols
# bookworm doesn't have -- those must be rebuilt instead (see NOT FETCHED).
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

# Pinned pool paths from the 2026-07-21 `next` snapshot. Refresh by grepping
# Filename: out of $BASE/dists/rolling/main/binary-{all,armhf}/Packages.gz.
DEBS=(
    # lxc-android: the Halium container itself -- lxc@android.service, the
    # container config, mount-android.sh and the udev rules. Architecture: all.
    "pool/d4/74/lxc-android_39+git20250906140358.64f9b2f.next.production_all.deb"
    # hybris-usb: usb-tethering.service + its dhcpd config. Architecture: all.
    "pool/7c/ee/hybris-usb_4.1.0-5+git20231203043535.5298f43.trixie.production_all.deb"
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
    # by lxc-android (>= 5). Its armhf build needs only GLIBC_2.34/2.4, so the
    # Droidian binary runs on bookworm as-is. CAVEAT: the one ELF it ships,
    # /usr/bin/waitforservice, links libhybris-common.so.1 and
    # libandroid-properties.so.1, which this rootfs does not have yet -- so
    # lxc-android-notify's boot-completed wait will fail until libhybris is
    # built for bookworm armhf. The container itself does not need it.
    "pool/96/6c/halium-wrappers_22+git20250120213942.b5ab6eb.next.production_armhf.deb"
)

# NOT FETCHED -- rebuilt for bookworm instead, kept in packages-droidian/:
#   parse-android-dynparts  Droidian's armhf build needs GLIBCXX_3.4.32 (gcc 14);
#     bookworm has 3.4.30. It is NOT initramfs-only -- mount-android.sh calls it
#     at runtime to map the `super` dynamic partition before mounting
#     vendor/system, so a working build is required. Rebuild:
#       ssh defaultuser@mind2 'distrobox enter --no-tty debian-armhf -- bash -lc "
#         cd ~/MeeGo && git clone https://github.com/droidian/parse-android-dynparts
#         cd parse-android-dynparts && <add debian/changelog> && dpkg-buildpackage -b -us -uc"'
#     The resulting .deb needs only GLIBCXX_3.4.21 / libssl3 / libc6 >= 2.34.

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
