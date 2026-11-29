#!/bin/sh
#
# Install MeeGo on the Titan 2 Elite's slot b, from Ubuntu Touch on slot a.
# UT keeps slot a untouched. See notes/titan2-elite-native.md.
#
#   install-slotb.sh rootfs TARBALL    build /userdata/meego/rootfs.img
#   install-slotb.sh boot INIT_BOOT_B  boot_b, vendor_boot_b, tee_b := slot a's;
#                                      init_boot_b := INIT_BOOT_B
#   install-slotb.sh activate [TRIES]  boot slot b next, once: the image's
#                                      watchdog makes slot a active again early
#                                      in that boot
#   install-slotb.sh restore           put the saved _b partitions back and
#                                      make slot a active
#
# Run as phablet on UT; uses sudo.

set -e

M=/userdata/meego
IMG=$M/rootfs.img
BACKUP=$M/backup-b
PARTS=/dev/disk/by-partlabel
HERE=$(dirname "$(readlink -f "$0")")
BOOTCTL=$HERE/meego-bootctl
[ -f "$BOOTCTL" ] || BOOTCTL=$HERE/../../device-overlay/titan2-elite/usr/local/sbin/meego-bootctl

die() { echo "install-slotb: $*" >&2; exit 1; }
log() { echo "install-slotb: $*"; }

slot() { sed -n 's/^androidboot\.slot_suffix = "\(..\)"$/\1/p' /proc/bootconfig; }
[ "$(slot)" = "_a" ] || die "run this from Ubuntu Touch on slot a (current: $(slot))"

# Copy into a partition and read it back.
put() {  # put SRC PART
    src=$1 dev=$PARTS/$2
    size=$(sudo blockdev --getsize64 "$dev")
    [ "$(sudo stat -L -c %s "$src")" -le "$size" ] || die "$src does not fit $2"
    sudo dd if="$src" of="$dev" bs=4M conv=fsync status=none
    sudo cmp -n "$(sudo stat -L -c %s "$src")" "$src" "$dev" || die "readback of $2 differs"
    log "wrote $2 from $src"
}

do_rootfs() {
    tarball=$(readlink -f "$1")
    [ -f "$tarball" ] || die "no tarball $1"
    kv=$(uname -r)
    sudo mkdir -p $M
    new=$IMG.new
    mnt=$(mktemp -d)
    trap 'sudo umount "$mnt" 2>/dev/null; rmdir "$mnt"' EXIT
    sudo rm -f $new
    sudo truncate -s "${MEEGO_IMG_SIZE:-8G}" $new
    sudo mkfs.ext4 -q -L meego $new
    sudo mount -o loop $new "$mnt"
    log "unpacking $tarball"
    sudo tar --numeric-owner --xattrs --xattrs-include='*' -xpzf "$tarball" -C "$mnt"
    [ -f "$mnt/etc/default/meego-device" ] && grep -q Titan2Elite "$mnt/etc/default/meego-device" ||
        die "not a titan2-elite build (no /etc/default/meego-device for it)"

    # What UT itself runs the hardware with: the 6.18 module tree and its
    # load/modprobe setup, and the Halium Android image for the container.
    log "adding UT's $kv modules, modprobe setup and android-rootfs.img"
    sudo mkdir -p "$mnt/lib/modules" "$mnt/etc/modprobe.d" "$mnt/etc/modules-load.d" \
        "$mnt/usr/local/sbin" "$mnt/var/lib/lxc/android"
    sudo cp -a /lib/modules/$kv "$mnt/lib/modules/"
    sudo cp -a /etc/modprobe.d/titan2elite-test-gki.conf "$mnt/etc/modprobe.d/"
    sudo cp -a /etc/modules-load.d/zz-titan2elite-618.conf "$mnt/etc/modules-load.d/"
    sudo cp -a /usr/local/sbin/dlkm-insmod "$mnt/usr/local/sbin/"
    # The main module list lives in /usr/lib; without it the modem starts
    # before ccci_dpmaif/ccif and faults (DEVAPC BUG).
    sudo mkdir -p "$mnt/usr/lib/modules-load.d" "$mnt/usr/lib/modprobe.d"
    sudo cp -a /usr/lib/modules-load.d/titan2elite.conf \
        /usr/lib/modules-load.d/bluebinder-vhci.conf "$mnt/usr/lib/modules-load.d/"
    sudo cp -a /usr/lib/modprobe.d/titan2elite-stock.conf "$mnt/usr/lib/modprobe.d/"
    sudo cp /var/lib/lxc/android/android-rootfs.img "$mnt/var/lib/lxc/android/"
    # UT's fixes for the Android side (vndservicemanager without SELinux, ...);
    # meego-halium-overlay.service mounts them as UT does.
    sudo mkdir -p "$mnt/usr/share"
    sudo cp -a /usr/share/halium-overlay "$mnt/usr/share/"
    # armhf runs natively here, so the image's own kmod can index the tree.
    sudo chroot "$mnt" /sbin/depmod -a "$kv" || log "WARNING: depmod failed, keeping UT's indexes"

    for f in .writable_image sbin/init usr/bin/meego-session-device \
             usr/local/sbin/meego-bootctl lib/modules/$kv/modules.dep \
             usr/lib/modules-load.d/titan2elite.conf usr/share/halium-overlay; do
        # -L too: sbin/init is an absolute link, which -e would resolve on UT.
        [ -e "$mnt/$f" ] || [ -L "$mnt/$f" ] || die "image lacks /$f"
    done
    sudo umount "$mnt"
    trap - EXIT
    rmdir "$mnt"
    sudo e2fsck -fn $new >/dev/null || die "fsck of $new failed"
    sudo mv $new $IMG
    log "ready: $IMG"
}

do_boot() {
    ib=$(readlink -f "$1")
    [ -f "$ib" ] || die "no init_boot image $1"
    [ "$(head -c 8 "$ib")" = "ANDROID!" ] || die "$ib is not a boot image"
    sudo mkdir -p $BACKUP
    for p in boot_b init_boot_b vendor_boot_b tee_b; do
        if [ ! -f $BACKUP/$p.img ]; then
            sudo dd if=$PARTS/$p of=$BACKUP/$p.img bs=4M status=none
            log "saved $p to $BACKUP/$p.img"
        fi
    done
    for p in boot vendor_boot tee; do
        put $PARTS/${p}_a ${p}_b
    done
    put "$ib" init_boot_b
    log "slot b ready; slot a untouched"
}

do_activate() {
    [ -f $IMG ] || die "no $IMG: run 'rootfs' first (without it slot b boots UT)"
    sudo python3 -I "$BOOTCTL" set-active b -t "${1:-3}"
    log "slot b boots next; reboot when ready"
}

do_restore() {
    for p in boot_b init_boot_b vendor_boot_b tee_b; do
        [ -f $BACKUP/$p.img ] && put $BACKUP/$p.img $p
    done
    sudo python3 -I "$BOOTCTL" set-active a
}

case "$1" in
rootfs)   [ -n "$2" ] || die "usage: $0 rootfs TARBALL"; do_rootfs "$2" ;;
boot)     [ -n "$2" ] || die "usage: $0 boot INIT_BOOT_B"; do_boot "$2" ;;
activate) do_activate "$2" ;;
restore)  do_restore ;;
status)   sudo python3 -I "$BOOTCTL"; ls -la $M 2>/dev/null ;;
*)        sed -n '3,17p' "$0"; exit 2 ;;
esac
