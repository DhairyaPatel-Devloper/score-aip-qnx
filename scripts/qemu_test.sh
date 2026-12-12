#!/bin/bash
# qemu_test.sh — boot QNX 8.0 in QEMU (software emulation, no KVM needed),
# copy the built binaries in, start the service and run the given demos.
#
# SPDX-License-Identifier: Apache-2.0
#
# Usage: scripts/qemu_test.sh [demo ...]     (default: demo_deadline)
# Needs: qemu-system-x86_64, dosfstools, mtools, a QNX image from
#        `mkqnximage --type=qemu --arch=x86_64 --build` in $IMAGE_DIR.
set -u
IMAGE_DIR="${IMAGE_DIR:-/tmp/qimg/output}"
BUILD="${BUILD:-build/x86_64}"
LOG="${LOG:-/tmp/qnx_test.log}"
DEMOS=("${@:-demo_deadline demo_fuzz}")
EXTRA=/tmp/score-aip-extra.img

rm -f "$EXTRA"; dd if=/dev/zero of="$EXTRA" bs=1M count=16 2>/dev/null
/usr/sbin/mkfs.fat -F 16 "$EXTRA" >/dev/null
export MTOOLS_SKIP_CHECK=1
for f in score-aip demo_deadline demo_secpol demo_priority demo_fuzz demo_shm demo_stress; do
    mcopy -i "$EXTRA" "$BUILD/$f" ::/
done

FIFO=/tmp/qnx_in; rm -f "$FIFO"; mkfifo "$FIFO"
: > "$LOG"
( cat "$FIFO"; sleep 600 ) | timeout 600 qemu-system-x86_64 \
    -machine pc -cpu max -smp 2 -m 1G -accel tcg -nographic -serial stdio \
    -monitor none -kernel "$IMAGE_DIR/ifs.bin" \
    -drive file="$IMAGE_DIR/disk-qemu",format=raw,if=ide \
    -drive file="$EXTRA",format=raw,if=ide \
    -nic user,model=e1000 -rtc base=utc > "$LOG" 2>&1 &
QPID=$!

for i in $(seq 1 60); do grep -q "Startup complete" "$LOG" && break; sleep 3; done
grep -q "Startup complete" "$LOG" || { echo "boot failed"; kill $QPID; exit 1; }

send() { echo "$1" > "$FIFO.cmd"; }
{
  sleep 2
  echo "mount -t dos /dev/hd1t6 /mnt 2>/dev/null || mount -t dos /dev/hd1 /mnt"; sleep 3
  echo "mkdir -p /data/bin && cp /mnt/score-aip /mnt/demo_* /data/bin/ && chmod 755 /data/bin/*"; sleep 3
  echo "/data/bin/score-aip -b stub -v &"; sleep 5
  for d in "${DEMOS[@]}"; do echo "/data/bin/$d"; sleep "${DEMO_WAIT:-20}"; done
  echo "echo ===TESTS_DONE==="; sleep 3
} > "$FIFO"

sed -n '/score-aip: starting/,$p' <(tr -d '\r' < "$LOG")
kill $QPID 2>/dev/null; pkill -f qemu-system-x86_64 2>/dev/null; exit 0
