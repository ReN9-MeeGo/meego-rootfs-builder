#!/bin/bash
#
# Regenerate packages-extra/ — the local-repo overlay of dummy shims and
# dependency-stripped repacks that make the legacy MeeGo debs installable on
# Debian. Overlaid over the DFL debs before dpkg-scanpackages (see
# meego-rebuild.yaml), so a repacked deb with the SAME filename overwrites the
# DFL original.
#
# Two kinds of packages are produced:
#   1. Dummy SHIMS for device packages that don't exist on Debian — satisfy the
#      dependency without dragging in device-only cruft; runtime GL/EGL/GLES
#      comes from Mesa via VirGL, not the PowerVR SGX blobs.
#   2. deb_repack.py copies of DFL debs with truly-unsatisfiable deps stripped
#      (per repack-deps.json), keeping the original filename+version.
#
# Usage: scripts/build-packages-extra.sh [DFL_DEBS_DIR] [DEB_REPACK_PY]

set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
DFLDIR="${1:-$HERE/../DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs}"
REPACK="${2:-$HERE/../deb_repack.py}"
OUT="$HERE/packages-extra"
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
mkdir -p "$OUT"

# --- 1. dummy shims (control-only debs) ------------------------------------
# mkshim <name> <arch> <version> [depends]
mkshim() {
    local d="$TMP/shim_$1"; mkdir -p "$d/DEBIAN"
    { echo "Package: $1"; echo "Version: $3"; echo "Architecture: $2"
      echo "Maintainer: meego-rebuild <root@localhost>"; echo "Provides: $1"
      [ -n "${4:-}" ] && echo "Depends: $4"
      echo "Section: misc"; echo "Priority: optional"
      echo "Description: ${5:-Shim for legacy MeeGo dep ($1) — Mesa/systemd-backed, not PowerVR}"
    } > "$d/DEBIAN/control"
    dpkg-deb --build --root-owner-group "$d" "$OUT/$1_$(echo "$3" | tr ':' '_')_$2.deb" >/dev/null
    echo "  shim  $1 ($3)"
}
# Qt4 MeeGo graphics system GLES -> backed by Mesa libgles2 (not in DFL repo)
mkshim libgles2-sgx-img        armhf "1.4.288+0m8+shim1" "libgles2"
mkshim libgles1-sgx-img        armhf "1.4.288+0m8+shim1"
# epoch 2: to OVERRIDE the real PowerVR opengles-sgx-img-common in the DFL repo
mkshim opengles-sgx-img-common armhf "2:1.4.288+0m8+shim1"
# maemo meta/virtual packages; kernel version high enough for `kernel (>= 2.6.32)`
mkshim system-services         all   "1.0+0m8"
mkshim kernel                  all   "6.1.170+0m8"
mkshim tzdata-calendar         all   "2012b.meego1+0m8" "tzdata"
# aegis EXCLUDED — inert same-version shims replace the real aegis-install (its
# preinst dpkg-diverts /usr/bin/dpkg -> would wreck the build) and aegis-enabler
# (validator-init; Pre-Dep of libaegis-crypto1, itself needed by applauncherd-
# invoker, so it must be shimmed not dropped). No maintainer scripts -> inert.
mkshim aegis-install           armhf "1.3.23+0m8" "" "Inert shim — aegis excluded (no dpkg-divert)"
mkshim aegis-enabler           armhf "0.0.32+0m8" "" "Inert shim — aegis excluded (no validator-init)"
# Harmattan's GConf 2.16 client can't talk to Debian's gconfd, and its
# /usr/lib/libgconf-2.so.4 wins over Debian's for every binary with RPATH
# /usr/lib (call-ui, call-history): they then miss /meegotouch/target/name and
# fall back to the N9 Default target. Same version, so it replaces the DFL deb.
mkshim libgconf2-6             armhf "2.16.0-2osso22+0m6" "libgconf-2-4" "Shim — Harmattan GConf client replaced by Debian libgconf-2-4"

# t64 bridges (forky): Debian renamed these libs to <name>t64 and the new
# packages Break the old name. The DFL debs still depend on the old name, so an
# empty armhf <name> points at <name>t64. Epoch 5 beats Harmattan's own builds
# of the same name in the DFL repo. Only libs the image took from Debian;
# none of the symbols MeeGo imports from them changed with t64.
for b in libasound2 libglib2.0-0 libmagic1 libmission-control-plugins0 \
         liborc-0.4-0 libssl3 libtelepathy-glib0; do
    mkshim "$b" armhf "5:0+t64bridge1" "${b}t64" "t64 bridge: $b -> ${b}t64"
done

# applauncherd metapackage ships ONLY directories, so dpkg "disappears" it under
# force-overwrite (all its dirs owned by other packages). Harmless until an app
# that Depends: applauncherd (camera-ui, music-suite, calc, accounts-ui -> the
# whole contacts cascade) is configured in a LATER apt action and fails. This
# replacement carries a marker file so it can never disappear; same version +
# same real dep on applauncherd-invoker.
mkapplauncherd() {
    local d="$TMP/applauncherd"; mkdir -p "$d/DEBIAN" "$d/usr/share/applauncherd-meta"
    echo "Keeps the applauncherd metapackage from being disappeared by dpkg force-overwrite (upstream ships only directories)." \
        > "$d/usr/share/applauncherd-meta/keep"
    { echo "Package: applauncherd"; echo "Version: 3.0.3+0m8"; echo "Architecture: armhf"
      echo "Maintainer: meego-rebuild <root@localhost>"; echo "Installed-Size: 48"
      echo "Depends: applauncherd-invoker (= 3.0.3+0m8)"
      echo "Section: admin"; echo "Priority: important"
      echo "Description: Meta package for applauncherd and invoker"
      echo " meego-rebuild: carries a marker file so force-overwrite does not disappear it."
    } > "$d/DEBIAN/control"
    dpkg-deb --build --root-owner-group "$d" "$OUT/applauncherd_3.0.3+0m8_armhf.deb" >/dev/null
    echo "  meta  applauncherd (marker file, non-disappearing)"
}
mkapplauncherd

# --- 2. dependency-stripped repacks (per repack-deps.json) ------------------
# devicelock (drop aegis+tracker+commhistory), ohm-plugins-misc (drop telepathy/
# osso-mission-control), sysinfod (drop libbb5/aegis), timed (drop libcellular-qt1
# -> whole csd telephony stack), gstreamer0.10-plugins-good (drop libsoup2.4-1,
# gone in forky; only souphttpsrc used it). See repack-deps.json.
if [ -f "$REPACK" ] && [ -d "$DFLDIR" ]; then
    mkdir -p "$TMP/repacked"
    for p in applauncherd-launcher duicontrolpanel libtracker-sparql tracker \
             devicelock ohm-plugins-misc sysinfod timed \
             gstreamer0.10-plugins-good; do
        src="$(ls "$DFLDIR/${p}_"*.deb 2>/dev/null | head -1 || true)"
        [ -n "$src" ] || { echo "  WARN: $p not found in $DFLDIR, skipping"; continue; }
        python3 "$REPACK" -i "$src" -o "$TMP/repacked" -c "$HERE/repack-deps.json" >/dev/null
        cp "$(ls "$TMP/repacked/${p}_"*.deb | head -1)" "$OUT/$(basename "$src")"
        echo "  repack $(basename "$src") (deps stripped)"
    done
else
    echo "  NOTE: deb_repack.py or DFL debs dir not found — skipping repacks."
    echo "        (shims built; repacked debs already in packages-extra are kept)"
fi
echo "Done -> $OUT"
