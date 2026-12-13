#!/bin/bash
# qnx_run.sh - build score-aip for QNX OS 8.0, boot it in QEMU, run everything
#
# SPDX-License-Identifier: Apache-2.0
#
#   scripts/qnx_run.sh build     make qnx (x86_64) with the SDP environment
#   scripts/qnx_run.sh test      boot QEMU headless, run every demo and the
#                                benchmark, collect results/qnx-<date>/
#   scripts/qnx_run.sh live      boot QEMU with the console on this terminal and
#                                port 8080 forwarded: the live drive dashboard
#                                is served by QNX at http://localhost:8080
#   scripts/qnx_run.sh all       build + test
#
# Needs: QNX SDP 8.0 (qnxsdp-env.sh), qemu-system-x86_64, mtools, dosfstools,
# and a QNX QEMU image from:
#   mkqnximage --type=qemu --arch=x86_64 --build      (in $IMAGE_DIR/..)
# Environment: IMAGE_DIR (default /tmp/qimg/output), QNX_ENV (qnxsdp-env.sh),
# TIMEOUT_S (test mode, default 1500), PORT (live mode, default 8080).
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
IMAGE_DIR="${IMAGE_DIR:-/tmp/qimg/output}"
BUILD="build/qnx-x86_64"
EXTRA="${EXTRA:-/tmp/score-aip-payload.img}"
PORT="${PORT:-8080}"
STAMP=$(date +%Y%m%d-%H%M)

say()  { printf '\033[1m==> %s\033[0m\n' "$*"; }
die()  { printf '\033[31merror:\033[0m %s\n' "$*" >&2; exit 1; }

sdp() {
    [ -n "${QNX_TARGET:-}" ] && return 0
    for f in "${QNX_ENV:-}" "$HOME/qnx800/qnxsdp-env.sh" /root/qnx800/qnxsdp-env.sh; do
        # shellcheck disable=SC1090
        [ -n "$f" ] && [ -f "$f" ] && { . "$f" >/dev/null; return 0; }
    done
    die "QNX SDP 8.0 not found: source qnxsdp-env.sh or set QNX_ENV"
}

do_build() {
    sdp
    mkdir -p "$BUILD"
    say "building for QNX OS 8.0 x86_64"
    {
        echo "# QNX build of score-aip, $(date -u '+%Y-%m-%d %H:%M UTC'), commit $(git rev-parse --short HEAD 2>/dev/null)"
        echo "# QNX_HOST=${QNX_HOST:-?}  QNX_TARGET=${QNX_TARGET:-?}"
        echo "# qcc -V:"; qcc -V 2>&1 | sed 's/^/#   /'
    } > "$BUILD/build.log"
    make TARGET=qnx ARCH=x86_64 -j2 2>&1 | tee -a "$BUILD/build.log"
    [ "${PIPESTATUS[0]}" -eq 0 ] || die "QNX build failed (log: $BUILD/build.log)"
    file "$BUILD"/score-aip "$BUILD"/scoreai "$BUILD"/demo_* 2>/dev/null | tee "$BUILD/file.txt"
}

payload() {
    [ -x "$BUILD/score-aip" ] || die "$BUILD/score-aip missing: run '$0 build' first"
    [ -f "$IMAGE_DIR/ifs.bin" ] || die "$IMAGE_DIR/ifs.bin missing: mkqnximage --type=qemu --arch=x86_64 --build"
    command -v mcopy >/dev/null || die "mtools not installed"
    say "packing binaries, signed packages and scripts into $EXTRA"
    rm -f "$EXTRA"
    dd if=/dev/zero of="$EXTRA" bs=1M count=96 2>/dev/null
    /usr/sbin/mkfs.fat -F 16 -n SCOREAI "$EXTRA" >/dev/null || mkfs.fat -F 16 -n SCOREAI "$EXTRA" >/dev/null
    export MTOOLS_SKIP_CHECK=1
    mmd -i "$EXTRA" ::/bin ::/trust ::/results ::/lib
    for f in score-aip scoreai demo_deadline demo_mixed demo_lifecycle demo_secpol demo_shm demo_fuzz \
             demo_stress demo_priority demo_drive demo_budget demo_restart demo_async demo_safety_gate demo_death; do
        mcopy -i "$EXTRA" "$BUILD/$f" ::/bin/ || die "missing $BUILD/$f"
    done
    mcopy -i "$EXTRA" -s models/packages ::/packages
    mcopy -i "$EXTRA" models/trust/dev.pub ::/trust/
    # perception-xl for the timing admission (refused: too slow), if the host
    # can sign it (python3-cryptography); its key goes into the trust set
    rm -rf "$BUILD/xl"
    if python3 -c "import cryptography" 2>/dev/null &&
       python3 tools/make_xl_package.py "$BUILD/xl" > /dev/null 2>&1; then
        mmd -i "$EXTRA" ::/xl
        mcopy -i "$EXTRA" -s "$BUILD/xl/perception-xl-1.0.0" ::/xl/
        mcopy -i "$EXTRA" "$BUILD/xl/xl.pub" ::/trust/
    else
        say "python3-cryptography missing: the timing-admission refusal is skipped"
    fi
    mcopy -i "$EXTRA" models/deploy.conf scripts/guest/run_all.sh scripts/guest/live.sh scripts/guest/libs.sh ::/
    # the SDP's copies of the shared libraries we link beyond libc (used only
    # if the image lacks them; see scripts/guest/libs.sh)
    local lib d
    # tracelogger and traceprinter for the kernel trace, if the image lacks them
    local tool
    for tool in tracelogger traceprinter; do
        for d in usr/bin usr/sbin bin sbin; do
            [ -x "${QNX_TARGET:-/nonexistent}/x86_64/$d/$tool" ] || continue
            mcopy -i "$EXTRA" "$QNX_TARGET/x86_64/$d/$tool" ::/bin/ 2>/dev/null
            break
        done
    done
    for lib in libslog2 libsecpol libsocket libtraceparser; do
        for d in "${QNX_TARGET:-/nonexistent}/x86_64/usr/lib" "${QNX_TARGET:-/nonexistent}/x86_64/lib"; do
            ls "$d/$lib".so.* >/dev/null 2>&1 || continue
            mcopy -i "$EXTRA" "$d/$lib".so.* ::/lib/ 2>/dev/null
            break
        done
    done
    git rev-parse --short HEAD 2>/dev/null > /tmp/score-aip-commit.txt && mcopy -i "$EXTRA" /tmp/score-aip-commit.txt ::/commit.txt
}

qemu() {    # $1: extra -nic options
    exec_args=(-machine pc -cpu max -smp 2 -m 1G -accel tcg -nographic -monitor none
               -kernel "$IMAGE_DIR/ifs.bin"
               -drive file="$IMAGE_DIR/disk-qemu",format=raw,if=ide
               -drive file="$EXTRA",format=raw,if=ide
               -nic "user,model=e1000$1" -rtc base=utc)
}

do_test() {
    payload
    local log="/tmp/score-aip-qnx-$STAMP.log" fifo=/tmp/score-aip-qnx.in
    rm -f "$fifo"; mkfifo "$fifo"; : > "$log"
    qemu ""
    say "booting QNX in QEMU (TCG, 2 vCPUs); console log: $log"
    ( cat "$fifo"; sleep "${TIMEOUT_S:-1500}" ) | timeout "${TIMEOUT_S:-1500}" \
        qemu-system-x86_64 "${exec_args[@]}" -serial stdio > "$log" 2>&1 &
    local qpid=$!
    for _ in $(seq 1 100); do grep -q "Startup complete" "$log" && break; sleep 3; done
    grep -q "Startup complete" "$log" || { kill $qpid; die "QNX did not boot (see $log)"; }
    say "QNX is up; running scripts/guest/run_all.sh on the target (about 5 minutes)"
    {
        sleep 2
        echo "mount -t dos /dev/hd1t6 /mnt 2>/dev/null || mount -t dos /dev/hd1 /mnt"
        sleep 3
        echo "sh /mnt/run_all.sh"
        sleep "${TIMEOUT_S:-1500}"
    } > "$fifo" &
    local feeder=$!
    local t=0
    while ! grep -q "===ALL_DONE===" "$log"; do
        sleep 5; t=$((t + 5))
        [ $t -ge "${TIMEOUT_S:-1500}" ] && { echo "timed out"; break; }
        tr -d '\r' < "$log" | grep -E "^== " | tail -1 | sed 's/^/   /' | uniq
    done | uniq
    sleep 3
    kill $feeder $qpid 2>/dev/null; wait $qpid 2>/dev/null
    local out="results/qnx-$STAMP"
    mkdir -p "$out"
    MTOOLS_SKIP_CHECK=1 mcopy -i "$EXTRA" -s -n ::/results/* "$out/" 2>/dev/null
    tr -d '\r' < "$log" > "$out/console.log"
    cp "$BUILD/build.log" "$BUILD/file.txt" "$out/" 2>/dev/null   # the qcc build that produced these binaries
    [ -f "$out/drive.txt" ] && grep -E '^(\{|RESULT)' "$out/drive.txt" > "$out/drive_trace.jsonl"
    if [ -s "$out/kernel_trace.txt" ] && command -v python3 >/dev/null 2>&1; then
        say "what the kernel trace shows (kernel_trace.md, kernel_trace.svg)"
        python3 tools/kernel_trace.py "$out/kernel_trace.txt" --out "$out" --results "$out/results.txt" || true
        gzip -9f "$out/kernel_trace.txt"      # kept for review; the .kev opens in Momentics
    fi
    if [ -s "$out/drive_trace.jsonl" ] && command -v python3 >/dev/null 2>&1; then
        say "checking the QNX drive trace"
        python3 tests/check_drive.py "$out/drive_trace.jsonl" --strict-rt | tee "$out/check_drive.txt" || true
        say "QNX next to the Linux reference"
        python3 tools/compare_results.py results/linux-20261213 "$out" | tee "$out/compare.md" || true
    fi
    say "results in $out"
    [ -f "$out/summary.txt" ] && cat "$out/summary.txt"
    [ -f "$out/results.txt" ] && cat "$out/results.txt"
    grep -q "===ALL_DONE===" "$log" || die "the run did not finish; see $out/console.log"
}

do_live() {
    payload
    qemu ",hostfwd=tcp::$PORT-:8080"
    say "booting QNX with the console here. When the shell prompt appears, type:"
    echo
    echo "    mount -t dos /dev/hd1t6 /mnt || mount -t dos /dev/hd1 /mnt; sh /mnt/live.sh"
    echo
    say "then open http://localhost:$PORT in a browser on this machine. Quit QEMU: Ctrl-A x"
    exec qemu-system-x86_64 "${exec_args[@]}" -serial mon:stdio
}

case "${1:-all}" in
    build) do_build ;;
    test)  do_test ;;
    live)  do_live ;;
    all)   do_build && do_test ;;
    *)     sed -n '3,20p' "$0"; exit 2 ;;
esac
