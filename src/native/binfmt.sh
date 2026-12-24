# Register qemu-aarch64 in this container's own user namespace, so arm64
# code generators and maintainer scripts run without touching the host.
mkdir -p /run/binfmt && mount -t binfmt_misc binfmt_misc /run/binfmt
# Rootless containers share one user namespace: a parallel build may have done it.
[ -e /run/binfmt/qemu-aarch64 ] || printf '%s' ':qemu-aarch64:M::\x7fELF\x02\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\xb7\x00:\xff\xff\xff\xff\xff\xff\xff\x00\xff\xff\xff\xff\xff\xff\xff\xff\xfe\xff\xff\xff:/usr/bin/qemu-aarch64:F' > /run/binfmt/register || [ -e /run/binfmt/qemu-aarch64 ]
