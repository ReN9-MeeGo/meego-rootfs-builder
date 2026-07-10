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
      echo "Description: Shim for legacy MeeGo dep ($1) — Mesa/systemd-backed, not PowerVR"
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

# --- 2. dependency-stripped repacks (per repack-deps.json) ------------------
if [ -f "$REPACK" ] && [ -d "$DFLDIR" ]; then
    for p in applauncherd-launcher duicontrolpanel libtracker-sparql; do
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
