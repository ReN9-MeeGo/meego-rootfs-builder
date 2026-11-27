#!/bin/sh
#
# Boot configuration for the `device` flavor (Droidian/Halium target), in place
# of setup-boot.sh's qemu-virt setup. Deliberately does NOT touch fstab, the
# kernel cmdline or the initramfs: on a Halium device the boot image already
# mounts the rootfs before systemd starts.
#
# Runs in the chroot, after the Droidian bring-up packages are installed.

set -e

echo "I: set root password (root:root)"
echo "root:root" | chpasswd

echo "I: hostname"
echo "meego-device" > /etc/hostname
printf '127.0.0.1\tlocalhost\n127.0.1.1\tmeego-device\n' > /etc/hosts

# lxc-android's postinst enables android-mount + the boot-completed units, but
# lxc@android.service is a template instance living in /etc/systemd/system, so
# nothing enables it -- on Droidian the image builder does. Without this the
# Android container never starts.
echo "I: enable lxc@android.service"
mkdir -p /etc/systemd/system/multi-user.target.wants
ln -sf /etc/systemd/system/lxc@android.service \
    /etc/systemd/system/multi-user.target.wants/lxc@android.service

# hybris-usb brings up rndis0/usb0 at 10.15.19.82 and serves DHCP to the host,
# so sshd on that address is the only way into the device early on. Same
# credentials as the qemu flavor (root:root, user:user) -- this is a dev rootfs.
echo "I: allow root login over ssh (dev rootfs, USB-only network)"
mkdir -p /etc/ssh/sshd_config.d
cat > /etc/ssh/sshd_config.d/10-meego-device.conf <<'EOF'
PermitRootLogin yes
PasswordAuthentication yes
EOF

# Droidian's initramfs remounts the rootfs read-only unless this marker exists
# at its root (scripts/halium, "image developer mode"). Droidian ships it as the
# droidian-quirks-writable-image package; we just create it.
echo "I: mark rootfs writable for the Halium initramfs"
touch /.writable_image

# Keep the journal on the rootfs: a failed boot can then be read from
# another OS that mounts the image or partition.
echo "I: persistent journal"
mkdir -p /var/log/journal

echo "I: device reachable at 10.15.19.82 once usb-tethering.service is up"
