#!/bin/sh
# run_qemu.sh — Boot QNX 8.0 with score-aip in QEMU
#
# SPDX-License-Identifier: Apache-2.0
#
# Usage: ./scripts/run_qemu.sh [image_dir]
#
# Prerequisites:
#   - QNX SDP 8.0 installed (source qnxsdp-env.sh)
#   - QEMU installed (qemu-system-x86_64)
#   - Project built (make)

set -e

IMAGE_DIR="${1:-/tmp/qimg/output}"
BUILD_DIR="build/x86_64"

if [ ! -f "$IMAGE_DIR/ifs.bin" ]; then
    echo "Error: $IMAGE_DIR/ifs.bin not found"
    echo "Build the QNX image first: mkqnximage --type=qemu --arch=x86_64 --build"
    exit 1
fi

if [ ! -f "$BUILD_DIR/score-aip" ]; then
    echo "Error: $BUILD_DIR/score-aip not found. Run 'make' first."
    exit 1
fi

echo "=== Booting QNX 8.0 with score-aip-qnx ==="
echo "Image: $IMAGE_DIR"
echo "Binaries: $BUILD_DIR"
echo ""

# Create a FAT image with our binaries to pass into the guest
EXTRA_IMG="/tmp/score-aip-extra.img"
dd if=/dev/zero of="$EXTRA_IMG" bs=1M count=8 2>/dev/null
mkfs.fat "$EXTRA_IMG" >/dev/null 2>&1
mkdir -p /tmp/score-aip-mnt

# Copy binaries using mtools (no mount needed)
mcopy -i "$EXTRA_IMG" "$BUILD_DIR/score-aip" ::/score-aip
mcopy -i "$EXTRA_IMG" "$BUILD_DIR/demo_deadline" ::/demo_deadline
for d in demo_priority demo_fuzz demo_shm demo_secpol; do
    mcopy -i "$EXTRA_IMG" "$BUILD_DIR/$d" "::/$d"
done
mcopy -i "$EXTRA_IMG" "$BUILD_DIR/libscoreai.a" ::/libscoreai.a

echo "Binaries packed into $EXTRA_IMG"
echo "In the QNX guest, mount and run:"
echo "  mount -t dos /dev/hd1 /mnt"
echo "  /mnt/score-aip -b stub -v &"
echo "  /mnt/demo_deadline"
echo ""

exec qemu-system-x86_64 \
    -machine pc \
    -cpu max \
    -smp 2 \
    -m 1G \
    -accel tcg \
    -nographic \
    -serial stdio \
    -monitor none \
    -kernel "$IMAGE_DIR/ifs.bin" \
    -drive file="$IMAGE_DIR/disk-qemu",format=raw,if=ide \
    -drive file="$EXTRA_IMG",format=raw,if=ide \
    -nic user,model=e1000 \
    -rtc base=utc
