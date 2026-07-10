#!/bin/sh
#
# Shrink the initramfs to just what qemu-system-arm -M virt needs to reach the
# ext4 root on virtio-blk. Debian's default MODULES=most copies hundreds of
# modules, which is glacial under qemu-user emulation (~11 min); MODULES=list
# with an explicit short list brings it down to seconds.
#
# Must run BEFORE linux-image-armmp is installed so the postinst-triggered
# update-initramfs already uses this config (and only generates once, minimally).

set -e

mkdir -p /etc/initramfs-tools/conf.d

cat > /etc/initramfs-tools/conf.d/qemu-virt <<'EOF'
# Only the modules needed to mount the ext4 root on virtio-blk under qemu virt.
MODULES=list
COMPRESS=gzip
EOF

cat >> /etc/initramfs-tools/modules <<'EOF'
# qemu virt root path (bus + block + rootfs); ext4 pulls jbd2/crc32c/mbcache as deps
virtio_mmio
virtio_pci
virtio_blk
ext4
EOF

echo "I: initramfs restricted to MODULES=list (virtio_mmio/pci/blk + ext4)"
