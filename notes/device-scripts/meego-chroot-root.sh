#!/bin/sh
# Run a command inside the debos MeeGo rootfs as REAL root (for dpkg/apt).
# Real root is required: a single-uid user namespace cannot chown to arbitrary
# uid/gid, which dpkg does for packages such as man-db.
# Password goes straight into this sudo (timestamps are tty-ticketed and do not
# survive a non-interactive ssh command).
C=${CHROOT:-/home/droidian/meego-debos-chroot}
echo "${SUDOPW:-1234}" | exec sudo -S bwrap --bind "$C" / --tmpfs /tmp --dev /dev \
    --proc /proc --ro-bind /sys /sys --ro-bind /etc/resolv.conf /etc/resolv.conf \
    --uid 0 --gid 0 -- /bin/bash -c "$*"
