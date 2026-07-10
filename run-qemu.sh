#!/bin/bash
#
# Boot the Approach-A rootfs tarball under mainline qemu-system-arm -M virt.
#
# It unpacks the tarball and builds a bare ext4 image populated from it
# (mkfs.ext4 -d, so /dev/vda *is* the filesystem -> root=/dev/vda), pulls the
# kernel + initrd out of /boot, and launches qemu with a serial console.
#
# Unpack + mkfs run under fakeroot, so root ownership inside the image is
# preserved without needing real root / a sudo password.
#
# Usage: ./run-qemu.sh [path/to/rootfs.tar.gz]
#   IMG_SIZE=8G ./run-qemu.sh        # override image size (default 6G)
#   MEM=2048 SMP=4 ./run-qemu.sh     # override guest RAM (MiB) / vCPUs
#   BUILD_ONLY=1 ./run-qemu.sh       # build the ext4 image + extract kernel, do not boot
#   FORCE_REBUILD=1 ./run-qemu.sh    # rebuild the image even if it already exists

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
TARBALL="${1:-$HERE/output/debian-meego-bookworm-armhf.tar.gz}"
WORK="${WORK:-$HERE/build-qemu-work}"
IMG_SIZE="${IMG_SIZE:-6G}"
MEM="${MEM:-1024}"
SMP="${SMP:-2}"

ROOTFS="$WORK/rootfs"
IMG="$WORK/rootfs.ext4"
KDIR="$WORK/boot"
KERNEL="$KDIR/vmlinuz"
INITRD="$KDIR/initrd.img"

if ! command -v qemu-system-arm >/dev/null 2>&1; then
    echo "error: qemu-system-arm not installed. Run: sudo pacman -S qemu-system-arm" >&2
    exit 1
fi
if [ ! -f "$TARBALL" ]; then
    echo "error: rootfs tarball not found: $TARBALL (build it first with ./build.sh)" >&2
    exit 1
fi
if ! command -v fakeroot >/dev/null 2>&1; then
    echo "error: fakeroot not installed. Run: sudo pacman -S fakeroot" >&2
    exit 1
fi

if [ -n "${FORCE_REBUILD:-}" ] || [ ! -f "$IMG" ] || [ ! -f "$KERNEL" ] || [ ! -f "$INITRD" ]; then
    echo ">> Building boot image from $TARBALL"
    rm -rf "$ROOTFS" "$KDIR"; mkdir -p "$ROOTFS" "$KDIR"
    rm -f "$IMG"; truncate -s "$IMG_SIZE" "$IMG"
    # Everything that must see root-owned files runs in ONE fakeroot session, so
    # the faked ownership recorded during unpack is still visible to mkfs.ext4.
    fakeroot -- bash -euc '
        ROOTFS="$1"; TARBALL="$2"; KDIR="$3"; IMG="$4"
        echo "   unpack (fakeroot)"; tar --numeric-owner -xpf "$TARBALL" -C "$ROOTFS"
        k=$(ls "$ROOTFS"/boot/vmlinuz-*    2>/dev/null | sort -V | tail -1)
        i=$(ls "$ROOTFS"/boot/initrd.img-* 2>/dev/null | sort -V | tail -1)
        [ -n "$k" ] && [ -n "$i" ] || { echo "error: no kernel/initrd in rootfs /boot" >&2; exit 1; }
        cp "$k" "$KDIR/vmlinuz"; cp "$i" "$KDIR/initrd.img"
        echo "   mkfs.ext4 -d (fakeroot)"; mkfs.ext4 -q -F -L rootfs -d "$ROOTFS" "$IMG"
    ' _ "$ROOTFS" "$TARBALL" "$KDIR" "$IMG"
    # kernel/initrd copies are owned by us on disk; make sure they are readable
    chmod u+r "$KERNEL" "$INITRD"
    echo ">> Boot image ready: $IMG"
else
    echo ">> Reusing existing image ($IMG). FORCE_REBUILD=1 to rebuild."
fi

if [ -n "${BUILD_ONLY:-}" ]; then
    echo ">> BUILD_ONLY set, not booting."
    exit 0
fi

args=(
    # highmem=off: this is a 32-bit armhf guest; the virt board's default high
    # PCIe MMIO window is unaddressable by a 32-bit kernel and makes the PCIe
    # host bridge fail to probe (ECAM conflict) -> no GPU. Disabling it fixes it.
    -M virt,highmem=off -cpu cortex-a15 -smp "$SMP" -m "$MEM"
    -kernel "$KERNEL" -initrd "$INITRD"
    -append 'root=/dev/vda rw rootwait console=ttyAMA0'
    -drive "file=$IMG,if=none,id=hd,format=raw"
    -device virtio-blk-device,drive=hd
    -netdev user,id=net0 -device virtio-net-device,netdev=net0
)

# Display resolution advertised to the guest (virtio-gpu EDID preferred mode).
# Default mimics the Nokia N9 in portrait (854x480 panel -> 480x854 portrait UI)
# so we can work on Harmattan scaling/rotation. Override with XRES=1280 YRES=800
# for the old desktop-sized default, or set your own.
XRES="${XRES:-480}"; YRES="${YRES:-854}"

# GPU: default to VirGL (virtio-gpu-gl + host virglrenderer) so the guest gets
# real host-accelerated GL/GLES via EGL — this lets MeeGo run its GL path
# (mcompositor GL compositing, -graphicssystem meego) instead of llvmpipe.
# Set SOFTGPU=1 to fall back to plain virtio-gpu + Mesa llvmpipe (software).
if [ -n "${SOFTGPU:-}" ]; then
    GPU_DEV="virtio-gpu-pci";    GUI_DISPLAY="${DISPLAY_BACKEND:-gtk}"; HL_DISPLAY="none"
else
    GPU_DEV="virtio-gpu-gl-pci"; GUI_DISPLAY="${DISPLAY_BACKEND:-gtk,gl=on}"; HL_DISPLAY="egl-headless"
fi
GPU_DEV="$GPU_DEV,xres=$XRES,yres=$YRES"

if [ -n "${GUI:-}" ]; then
    # Interactive graphical session on the virtio-gpu display; kernel/systemd
    # console still goes to serial (captured to a file). X autostarts on tty1.
    echo ">> Booting GUI ($GPU_DEV, display=$GUI_DISPLAY; serial -> $WORK/serial.log; close window to quit)"
    args+=(
        -device "$GPU_DEV"
        -device virtio-keyboard-pci -device virtio-tablet-pci
        -display "$GUI_DISPLAY"
        -serial "file:$WORK/serial.log"
    )
elif [ -n "${HEADLESS_GPU:-}" ]; then
    # Headless GPU. VirGL needs a real host GL context, so use egl-headless
    # (renders on the host renderD128). QMP screendump can't read a GL scanout
    # ("no surface"), so ALSO run a VNC server — capture with:
    #   gvnccapture 127.0.0.1:${VNC_DISP:-0} out.png
    echo ">> Booting headless+GPU ($GPU_DEV, display=$HL_DISPLAY; VNC 127.0.0.1:${VNC_DISP:-0}; serial -> $WORK/serial.log)"
    args+=(
        -device "$GPU_DEV"
        -device virtio-keyboard-pci -device virtio-tablet-pci
        -display "$HL_DISPLAY"
        -vnc "127.0.0.1:${VNC_DISP:-0}"
        -serial "file:$WORK/serial.log"
        -qmp "unix:$WORK/qmp.sock,server,nowait"
    )
else
    echo ">> Booting serial console (login: root/root or user/user; quit with Ctrl-A then X)"
    args+=(-nographic)
fi

exec qemu-system-arm "${args[@]}"
