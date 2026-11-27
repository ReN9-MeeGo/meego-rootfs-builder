#!/bin/sh
#
# Build init_boot_b.img for the Titan 2 Elite from a dump of UT's init_boot_a:
# same ramdisk, with halium-meego-slotb.patch applied to the scripts/halium
# that actually runs (the device overlay's copy, the second of the two
# concatenated cpio archives). See notes/titan2-elite-native.md.
#
# Needs unpack_bootimg, mkbootimg, avbtool, lz4, patch, python3.
#   make-init-boot-b.sh init_boot_a.img [init_boot_b.img]

set -e
IN=$(readlink -f "$1")
OUT=$(readlink -f "${2:-init_boot_b.img}")
HERE=$(dirname "$(readlink -f "$0")")
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

unpack_bootimg --boot_img "$IN" --out "$W/unpacked" >/dev/null
lz4 -dc "$W/unpacked/ramdisk" > "$W/ramdisk.cpio"

python3 -I "$HERE/cpio-replace.py" "$W/ramdisk.cpio" --extract scripts/halium > "$W/halium"
patch -s -d "$W" halium < "$HERE/halium-meego-slotb.patch"
python3 -I "$HERE/cpio-replace.py" "$W/ramdisk.cpio" "$W/ramdisk-b.cpio" scripts/halium="$W/halium"

# The kernel only takes legacy-format lz4 here, like the original.
lz4 -l -12 -q -f "$W/ramdisk-b.cpio" "$W/ramdisk-b.lz4"
mkbootimg --header_version 4 --ramdisk "$W/ramdisk-b.lz4" -o "$OUT"
# Same unsigned hash footer as UT's own init_boot (vbmeta is not enforced on
# the unlocked bootloader, but the layout matches what it expects).
avbtool add_hash_footer --image "$OUT" --partition_name init_boot \
    --partition_size "$(stat -c %s "$IN")"
echo "wrote $OUT"
