#!/bin/bash
# qemu_test.sh — boot QNX 8.0 in QEMU (software emulation, no KVM needed),
# copy the built binaries in, start the service and run the given demos.
#
# SPDX-License-Identifier: Apache-2.0
#
# Usage: scripts/qemu_test.sh [demo ...]
#        (default: every demo)
# Exit status is 0 only if every demo ran and exited 0.
# Needs: qemu-system-x86_64, dosfstools, mtools, a QNX image from
#        `mkqnximage --type=qemu --arch=x86_64 --build` in $IMAGE_DIR.
set -u
IMAGE_DIR="${IMAGE_DIR:-/tmp/qimg/output}"
BUILD="${BUILD:-build/x86_64}"
LOG="${LOG:-/tmp/qnx_test.log}"
[ $# -gt 0 ] || set -- demo_deadline demo_priority demo_fuzz demo_shm demo_secpol
DEMOS=("$@")
EXTRA=/tmp/score-aip-extra.img

rm -f "$EXTRA"; dd if=/dev/zero of="$EXTRA" bs=1M count=16 2>/dev/null
/usr/sbin/mkfs.fat -F 16 "$EXTRA" >/dev/null
export MTOOLS_SKIP_CHECK=1
for f in score-aip demo_deadline demo_secpol demo_priority demo_fuzz demo_shm; do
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

{
  sleep 2
  echo "mount -t dos /dev/hd1t6 /mnt 2>/dev/null || mount -t dos /dev/hd1 /mnt"; sleep 3
  echo "mkdir -p /data/bin && cp /mnt/score-aip /mnt/demo_* /data/bin/ && chmod 755 /data/bin/*"; sleep 3
  echo "/data/bin/score-aip -b stub -v &"; sleep 5
  for d in "${DEMOS[@]}"; do
      # The quoted "" keeps the echoed command line from matching the markers.
      echo "/data/bin/$d && echo ==OK\"\"== $d || echo ==FAIL\"\"== $d"
      # wait for its verdict (DEMO_WAIT seconds at most; TCG is slow)
      for _ in $(seq 1 "${DEMO_WAIT:-90}"); do
          tr -d '\r' < "$LOG" | grep -qE "^==(OK|FAIL)== $d\$" && break
          sleep 1
      done
  done
  echo "echo ===TESTS_DONE==="; sleep 3
} > "$FIFO"

sed -n '/score-aip: starting/,$p' <(tr -d '\r' < "$LOG")
kill $QPID 2>/dev/null

status=0
for d in "${DEMOS[@]}"; do
    if tr -d '\r' < "$LOG" | grep -q "^==OK== $d\$"; then
        echo "[qemu_test] $d: ok"
    else
        echo "[qemu_test] $d: FAILED or did not finish"
        status=1
    fi
done
exit $status
