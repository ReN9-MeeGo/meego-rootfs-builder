#!/bin/sh
# Run a command inside the debos MeeGo rootfs as the unprivileged rootfs user
# (uid 1000 = "user" in this rootfs; the Scratchbox chroot uses 29999 instead).
C=${CHROOT:-/home/droidian/meego-debos-chroot}
exec bwrap --unshare-user --bind "$C" / --tmpfs /tmp --dev /dev --proc /proc \
    --ro-bind /sys /sys --uid 1000 --gid 1000 -- /bin/sh -c "$*"
