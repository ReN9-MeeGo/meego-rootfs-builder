#!/bin/sh

# Make the rootfs bootable + loginable under mainline qemu-system-arm -M virt.
# Runs in the chroot (after systemd + kernel are installed).

set -e

echo "I: set root password (root:root)"
echo "root:root" | chpasswd

echo "I: enable serial console getty on ttyAMA0 (virt board UART)"
mkdir -p /etc/systemd/system/getty.target.wants
ln -sf /lib/systemd/system/serial-getty@.service \
    /etc/systemd/system/getty.target.wants/serial-getty@ttyAMA0.service

echo "I: fstab (root fs is labelled 'rootfs' by run-qemu.sh)"
cat > /etc/fstab <<'EOF'
LABEL=rootfs  /  ext4  defaults  0  1
EOF

echo "I: hostname"
echo "meego-qemu" > /etc/hostname
printf '127.0.0.1\tlocalhost\n127.0.1.1\tmeego-qemu\n' > /etc/hosts

echo "I: bring up eth0 via DHCP (qemu user-net) if ifupdown is present"
if [ -d /etc/network ]; then
    cat > /etc/network/interfaces <<'EOF'
auto lo
iface lo inet loopback

allow-hotplug eth0
iface eth0 inet dhcp
EOF
fi
