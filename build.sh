#!/bin/bash

# Build script for MeeGo rootfs rebuild using debos
# Run this script from the rootfs-builder-debos directory

set -e

# Default values
ARCHITECTURE="arm64"
SUITE="forky"
MIRROR="http://deb.debian.org/debian"
OUTPUT_DIR="output"
IMAGE_NAME="meego-rebuild-rootfs"
# qemu   = self-contained bootable image for qemu-system-arm -M virt (kernel +
#          initramfs + autostarted X session)
# device = Halium phone target: no kernel/initramfs (the boot image provides
#          them), plus the Droidian bring-up layer (lxc-android, hybris-usb)
FLAVOR="qemu"
# device flavor only: which device-overlay/<name> to build for
DEVICE="zinwa-q25"

# Parse command line arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        -a|--architecture)
            ARCHITECTURE="$2"
            shift 2
            ;;
        -s|--suite)
            SUITE="$2"
            shift 2
            ;;
        -m|--mirror)
            MIRROR="$2"
            shift 2
            ;;
        -o|--output)
            OUTPUT_DIR="$2"
            shift 2
            ;;
        -n|--name)
            IMAGE_NAME="$2"
            shift 2
            ;;
        -f|--flavor)
            FLAVOR="$2"
            shift 2
            ;;
        -d|--device)
            DEVICE="$2"
            shift 2
            ;;
        -h|--help)
            echo "Usage: $0 [OPTIONS]"
            echo ""
            echo "Options:"
            echo "  -a, --architecture    Native architecture (default: arm64; MeeGo itself stays armhf)"
            echo "  -s, --suite          Debian suite (default: forky)"
            echo "  -m, --mirror         Debian mirror (default: http://deb.debian.org/debian)"
            echo "  -o, --output         Output directory (default: output)"
            echo "  -n, --name           Image name (default: meego-rebuild-rootfs)"
            echo "  -f, --flavor         qemu (default) or device (Halium phone)"
            echo "  -d, --device         device flavor target: zinwa-q25 (default), titan2-elite"
            echo "  -h, --help           Show this help message"
            echo ""
            echo "Examples:"
            echo "  $0 --flavor device       # + lxc-android / hybris-usb, no kernel"
            echo "  $0 --flavor device --device titan2-elite"
            exit 0
            ;;
        *)
            echo "Unknown option: $1"
            echo "Use -h or --help for usage information"
            exit 1
            ;;
    esac
done

# Check if the MeeGo packages directory exists
if [ ! -d "../DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs" ]; then
    echo "Error: MeeGo packages directory not found!"
    echo "Expected: ../DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs"
    exit 1
fi

case "$FLAVOR" in
    qemu) ;;
    device)
        # The Droidian bring-up debs are committed, but refresh any that are
        # missing so a fresh checkout builds without a manual step.
        "$(dirname "$0")/scripts/fetch-droidian-debs.sh"
        [ -d "device-overlay/$DEVICE" ] || { echo "Error: no device-overlay/$DEVICE"; exit 1; }
        # The Titan's CSF Mesa is built out of tree and too big for git.
        # Both arches: armhf for MeeGo, arm64 for Xorg.
        if [ "$DEVICE" = titan2-elite ] && {
           ! ls input/titan2-elite/mesa-kbase-csf/lib/libgallium-*.so >/dev/null 2>&1 ||
           ! ls input/titan2-elite/mesa-kbase-csf/lib/aarch64-linux-gnu/libgallium-*.so >/dev/null 2>&1; }; then
            echo "Error: no CSF Mesa in input/titan2-elite/mesa-kbase-csf/lib{,/aarch64-linux-gnu}"
            echo "  (see notes/titan2-elite-native.md, \"Build and install\")"
            exit 1
        fi
        ;;
    *)
        echo "Error: unknown flavor '$FLAVOR' (expected: qemu, device)"
        exit 1
        ;;
esac

# Create output directory
mkdir -p "$OUTPUT_DIR"

echo "Building MeeGo rootfs with the following parameters:"
echo "  Architecture: $ARCHITECTURE"
echo "  Suite: $SUITE"
echo "  Mirror: $MIRROR"
echo "  Flavor: $FLAVOR"
[ "$FLAVOR" = device ] && echo "  Device: $DEVICE"
echo "  Output: $OUTPUT_DIR"
echo "  Image name: $IMAGE_NAME"
echo ""

# Use apt-cacher-ng if it's running on the host: caches every .deb so rebuilds
# don't re-download, and the numeric proxy IP also sidesteps the podman/nspawn
# DNS problem. Falls back to direct downloads (--dns) when it's not up.
PROXY_ARGS=()
if (exec 3<>/dev/tcp/127.0.0.1/3142) 2>/dev/null; then
    echo "apt-cacher-ng detected on :3142 -> using proxy http://172.17.0.1:3142"
    PROXY_ARGS=(-e "http_proxy=http://172.17.0.1:3142")
else
    echo "apt-cacher-ng not running on :3142 -> direct downloads (start it with: sudo systemctl enable --now apt-cacher-ng)"
fi

# Hosts here run either podman-docker (which provides /usr/bin/docker) or plain
# podman; fall back so a box with only podman still builds.
DOCKER="$(command -v docker || command -v podman)"
if [ -z "$DOCKER" ]; then
    echo "Error: neither docker nor podman found"
    exit 1
fi

# BUILD_HOST_NET=1: host networking, for hosts where podman cannot create its
# bridge ("netavark: create bridge: Operation not supported").
NET_ARGS=(--dns=1.1.1.1 --dns=8.8.8.8)
[ -n "$BUILD_HOST_NET" ] && NET_ARGS=(--network=host)

# Run debos
echo "Starting debos build (runtime: $DOCKER)..."
"$DOCKER" run --rm --interactive --tty "${NET_ARGS[@]}" "${PROXY_ARGS[@]}" --device /dev/kvm --privileged --cgroupns=host --workdir /recipes --mount "type=bind,source=$(pwd),destination=/recipes" --mount "type=bind,source=$(pwd)/../DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs,destination=/DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs" --security-opt label=disable godebos/debos \
    --template-var architecture:"$ARCHITECTURE" \
    --template-var suite:"$SUITE" \
    --template-var mirror:"$MIRROR" \
    --template-var flavor:"$FLAVOR" \
    --template-var device:"$DEVICE" \
    --artifactdir="$OUTPUT_DIR" \
    --disable-fakemachine \
    meego-rebuild.yaml

echo ""
echo "Build completed successfully!"
echo "Output files are in: $OUTPUT_DIR"
echo ""
echo "To use the rootfs:"
echo "  1. Extract or mount the generated rootfs"
echo "  2. Chroot into it or run it in a container/VM"
echo "  3. Use 'list-meego-packages' to see available packages"
echo "  4. Use 'install-meego-package <package>' to install MeeGo components"
