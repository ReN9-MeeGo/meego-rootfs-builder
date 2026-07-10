#!/bin/bash

# Build script for MeeGo rootfs rebuild using debos
# Run this script from the rootfs-builder-debos directory

set -e

# Default values
ARCHITECTURE="armhf"
SUITE="bookworm"
MIRROR="http://deb.debian.org/debian"
OUTPUT_DIR="output"
IMAGE_NAME="meego-rebuild-rootfs"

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
        -h|--help)
            echo "Usage: $0 [OPTIONS]"
            echo ""
            echo "Options:"
            echo "  -a, --architecture    Target architecture (default: armhf)"
            echo "  -s, --suite          Debian suite (default: bookworm)"
            echo "  -m, --mirror         Debian mirror (default: http://deb.debian.org/debian)"
            echo "  -o, --output         Output directory (default: output)"
            echo "  -n, --name           Image name (default: meego-rebuild-rootfs)"
            echo "  -h, --help           Show this help message"
            echo ""
            echo "Example:"
            echo "  $0 --architecture armhf --suite bookworm"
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

# Create output directory
mkdir -p "$OUTPUT_DIR"

echo "Building MeeGo rootfs with the following parameters:"
echo "  Architecture: $ARCHITECTURE"
echo "  Suite: $SUITE"
echo "  Mirror: $MIRROR"
echo "  Output: $OUTPUT_DIR"
echo "  Image name: $IMAGE_NAME"
echo ""

# Run debos
echo "Starting debos build..."
docker run --rm --interactive --tty --device /dev/kvm --privileged --cgroupns=host --workdir /recipes --mount "type=bind,source=$(pwd),destination=/recipes" --mount "type=bind,source=$(pwd)/../DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs,destination=/DFL61_HARMATTAN_40.2012.21-3_PR_LEGACY_001-OEM1-958_ARM_debs" --security-opt label=disable -e 'http_proxy=http://172.17.0.1:3142' godebos/debos \
    --template-var architecture:"$ARCHITECTURE" \
    --template-var suite:"$SUITE" \
    --template-var mirror:"$MIRROR" \
    --artifactdir="$OUTPUT_DIR" \
    --disable-fakemachine \
    meego-qemu-rootfs.yaml

echo ""
echo "Build completed successfully!"
echo "Output files are in: $OUTPUT_DIR"
echo ""
echo "To use the rootfs:"
echo "  1. Extract or mount the generated rootfs"
echo "  2. Chroot into it or run it in a container/VM"
echo "  3. Use 'list-meego-packages' to see available packages"
echo "  4. Use 'install-meego-package <package>' to install MeeGo components"
