#!/bin/bash
# qnx_run.sh - build score-aip for QNX OS 8.0, boot it in QEMU, run everything
#
# SPDX-License-Identifier: Apache-2.0
#
#   scripts/qnx_run.sh doctor    check this computer first: SDP, qcc, the
#                                libraries we link, QEMU, KVM, the image
#   scripts/qnx_run.sh build     make qnx (x86_64) with the SDP environment
#   scripts/qnx_run.sh test      boot QEMU headless, run every demo and the
#                                benchmark, collect results/qnx-<date>/
#   scripts/qnx_run.sh live      boot QEMU with the console on this terminal and
#                                port 8080 forwarded: the live drive dashboard
#                                is served by QNX at http://localhost:8080
#   scripts/qnx_run.sh all       build + test
#   scripts/qnx_run.sh demo      the live demo in one step: boot QEMU without
#                                a console, start the service and the drive
#                                on QNX, open http://localhost:8080; Ctrl-C stops
#   scripts/qnx_run.sh image     make the QNX QEMU image (mkqnximage) if missing
#   scripts/qnx_run.sh stage DIR copy what a target needs into DIR (for
#                                scripts/qnx_install.sh, which copies it over ssh)
#   scripts/qnx_run.sh results DIR
#                                redo the steps on this computer for a results
#                                folder: check the drive trace, put it next to
#                                the Linux reference, fill the video storyboard
#
# Needs: QNX SDP 8.0 (qnxsdp-env.sh), qemu-system-x86_64, mtools, dosfstools,
# and a QNX QEMU image from:
#   mkqnximage --type=qemu --arch=x86_64 --build      (in $IMAGE_DIR/..)
# The usual way in is ./twinlane qnx, which runs doctor, image, build and demo.
# Environment: IMAGE_DIR (default ~/qimg/output if it exists, else
# /tmp/qimg/output), QNX_ENV (qnxsdp-env.sh), ARCH (build and stage only:
# x86_64, the default, or aarch64le),
# TIMEOUT_S (test mode, default 1500), PORT (live mode, default 8080),
# ACCEL (tcg, the default, runs anywhere; kvm, where /dev/kvm is usable,
# runs the guest on the real CPU, so its timings are close to hardware).
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
if [ -z "${IMAGE_DIR:-}" ]; then
    if [ -f "$HOME/qimg/output/ifs.bin" ]; then IMAGE_DIR="$HOME/qimg/output"; else IMAGE_DIR=/tmp/qimg/output; fi
fi
ARCH="${ARCH:-x86_64}"
BUILD="build/qnx-$ARCH"
EXTRA="${EXTRA:-/tmp/score-aip-payload.img}"
PORT="${PORT:-8080}"
ACCEL="${ACCEL:-tcg}"
STAMP=$(date +%Y%m%d-%H%M)

say()  { printf '\033[1m==> %s\033[0m\n' "$*"; }
die()  { printf '\033[31merror:\033[0m %s\n' "$*" >&2; exit 1; }

# Stop a process and everything it started, children first. Killing only a
# backgrounded subshell leaves its running 'sleep' behind, still holding the
# console fifo open, and 'wait' then blocks until that sleep ends.
kill_tree() {
    local c
    for c in $(pgrep -P "$1" 2>/dev/null); do kill_tree "$c"; done
    kill "$1" 2>/dev/null
}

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
    say "building for QNX OS 8.0 $ARCH"
    {
        echo "# QNX build of score-aip, $(date -u '+%Y-%m-%d %H:%M UTC'), commit $(git rev-parse --short HEAD 2>/dev/null)"
        echo "# QNX_HOST=${QNX_HOST:-?}  QNX_TARGET=${QNX_TARGET:-?}"
        echo "# qcc -V:"; qcc -V 2>&1 | sed 's/^/#   /'
    } > "$BUILD/build.log"
    make TARGET=qnx ARCH="$ARCH" -j2 2>&1 | tee -a "$BUILD/build.log"
    [ "${PIPESTATUS[0]}" -eq 0 ] || die "QNX build failed (log: $BUILD/build.log)"
    file "$BUILD"/score-aip "$BUILD"/scoreai "$BUILD"/demo_* 2>/dev/null | tee "$BUILD/file.txt"
}

payload() {
    [ "$ARCH" = x86_64 ] || die "QEMU runs the x86_64 build; ARCH=$ARCH is for scripts/qnx_install.sh"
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
             demo_stress demo_priority demo_drive demo_budget demo_restart demo_async demo_safety_gate demo_death demo_odd; do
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
    echo "$ACCEL" > /tmp/score-aip-accel.txt && mcopy -i "$EXTRA" /tmp/score-aip-accel.txt ::/accel.txt
}

qemu() {    # $1: extra -nic options
    exec_args=(-machine pc -cpu max -smp 2 -m 1G -accel "$ACCEL" -nographic -monitor none
               -kernel "$IMAGE_DIR/ifs.bin"
               -drive file="$IMAGE_DIR/disk-qemu",format=raw,if=ide
               -drive file="$EXTRA",format=raw,if=ide
               -nic "user,model=virtio-net-pci$1" -rtc base=utc)
}

# What the run does on this computer once the guest is done; `results DIR`
# runs it again on a folder (after a fix, or if python3 was missing then).
host_checks() {
    local out=$1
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
    if [ -s "$out/results.txt" ] && command -v python3 >/dev/null 2>&1; then
        say "the video storyboard with this run's numbers ($out/VIDEO_SCRIPT.md)"
        python3 tools/video_numbers.py --results "$out" --write "$out/VIDEO_SCRIPT.md" || true
    fi
}

do_results() {
    local out=${1%/}
    [ -n "$out" ] && [ -d "$out" ] || die "no results folder ${out:-(none given)}"
    host_checks "$out"
    say "done; to use these numbers in the video: cp $out/VIDEO_SCRIPT.md docs/VIDEO_SCRIPT.md"
}

do_test() {
    payload
    local log="/tmp/score-aip-qnx-$STAMP.log" fifo=/tmp/score-aip-qnx.in
    rm -f "$fifo"; mkfifo "$fifo"; : > "$log"
    qemu ""
    say "booting QNX in QEMU ($ACCEL, 2 vCPUs); console log: $log"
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
    # Everything this run left in the background: the feeder, QEMU under
    # timeout, and the (cat fifo; sleep) side of QEMU's pipeline.
    local c
    for c in $feeder $(pgrep -P $$ 2>/dev/null); do kill_tree "$c"; done
    wait $qpid 2>/dev/null
    local out="results/qnx-$STAMP"
    mkdir -p "$out"
    MTOOLS_SKIP_CHECK=1 mcopy -i "$EXTRA" -s -n ::/results/* "$out/" 2>/dev/null
    tr -d '\r' < "$log" > "$out/console.log"
    cp "$BUILD/build.log" "$BUILD/file.txt" "$out/" 2>/dev/null   # the qcc build that produced these binaries
    [ -f "$out/drive.txt" ] && grep -E '^(\{|RESULT)' "$out/drive.txt" > "$out/drive_trace.jsonl"
    host_checks "$out"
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
    echo "    mount -t dos /dev/hd1t6 /mnt || mount -t dos /dev/hd1 /mnt; . /mnt/live.sh"
    echo
    say "then open http://localhost:$PORT in a browser on this machine. Quit QEMU: Ctrl-A x"
    exec qemu-system-x86_64 "${exec_args[@]}" -serial mon:stdio
}

# The QNX QEMU image, made once with the SDP's mkqnximage.
do_image() {
    [ -f "$IMAGE_DIR/ifs.bin" ] && { say "QNX image: $IMAGE_DIR"; return 0; }
    sdp
    command -v mkqnximage >/dev/null || die "mkqnximage not found in the SDP"
    mkdir -p "$(dirname "$IMAGE_DIR")"
    say "making the QNX QEMU image in $(dirname "$IMAGE_DIR") (mkqnximage, a minute or two)"
    (cd "$(dirname "$IMAGE_DIR")" && mkqnximage --type=qemu --arch=x86_64 --build) || die "mkqnximage failed"
    [ -f "$IMAGE_DIR/ifs.bin" ] || die "mkqnximage made no $IMAGE_DIR/ifs.bin"
}

open_url() {    # best effort: WSL, Linux desktops, macOS
    { command -v wslview && wslview "$1"; } >/dev/null 2>&1 && return
    { command -v explorer.exe && explorer.exe "$1"; } >/dev/null 2>&1 && return
    { command -v xdg-open && xdg-open "$1"; } >/dev/null 2>&1 && return
    { command -v open && open "$1"; } >/dev/null 2>&1 && return
    return 0
}

# The live demo in one step: like test, the console is fed from a fifo, but
# what runs is live.sh (the service and the drive with its dashboard), and
# QNX keeps running until Ctrl-C.
do_demo() {
    payload
    local log="/tmp/score-aip-qnx-demo.log" fifo=/tmp/score-aip-qnx-demo.in url="http://localhost:$PORT"
    rm -f "$fifo"; mkfifo "$fifo"; : > "$log"
    qemu ",hostfwd=tcp::$PORT-:8080"
    say "booting QNX OS 8.0 in QEMU ($ACCEL, 2 vCPUs); console log: $log"
    ( cat "$fifo"; sleep 86400 ) | qemu-system-x86_64 "${exec_args[@]}" -serial stdio > "$log" 2>&1 &
    local qpid=$!
    # shellcheck disable=SC2064
    trap "for c in \$(pgrep -P $$ 2>/dev/null); do kill_tree \$c; done; rm -f '$fifo'; echo; say 'QNX stopped'; exit 0" INT TERM
    for _ in $(seq 1 100); do grep -q "Startup complete" "$log" && break; sleep 3; done
    grep -q "Startup complete" "$log" || { kill_tree $qpid; die "QNX did not boot (see $log)"; }
    say "QNX is up: installing Twinlane on it and starting the drive"
    {
        sleep 2
        echo "mount -t dos /dev/hd1t6 /mnt 2>/dev/null || mount -t dos /dev/hd1 /mnt"
        sleep 3
        echo ". /mnt/live.sh"
        sleep 86400
    } > "$fifo" &
    local t=0
    until tr -d '\r' < "$log" | grep -q "^dashboard:"; do
        sleep 1; t=$((t + 1)); [ $t -ge 120 ] && { kill_tree $qpid; die "the demo did not start on QNX (see $log)"; }
    done
    for _ in $(seq 1 30); do curl -fsS -o /dev/null "$url" 2>/dev/null && break; sleep 1; done
    tr -d '\r' < "$log" | sed -n '/^score-aip [0-9]/,/^dashboard:/p' | head -12 | sed 's/^/   /'
    echo
    say "Twinlane is running on QNX OS 8.0: $url"
    echo "   It crashes the service once, 38 s in, to show the recovery; the drive repeats."
    echo "   Console log: $log    Stop: Ctrl-C"
    open_url "$url"
    wait $qpid
}

# What a target needs, as plain files in a directory (scripts/qnx_install.sh).
do_stage() {
    local dir=${1:-}
    [ -n "$dir" ] || die "usage: $0 stage DIR"
    [ -x "$BUILD/score-aip" ] || die "$BUILD/score-aip missing: run 'ARCH=$ARCH $0 build' first"
    mkdir -p "$dir/bin" "$dir/trust" "$dir/lib"
    cp "$BUILD"/score-aip "$BUILD"/scoreai "$BUILD"/demo_* "$dir/bin/"
    cp -R models/packages "$dir/"
    cp models/trust/dev.pub "$dir/trust/"
    cp models/deploy.conf scripts/guest/live.sh scripts/guest/libs.sh "$dir/"
    local lib d qarch=$ARCH
    for lib in libslog2 libsecpol libsocket; do
        for d in "${QNX_TARGET:-/nonexistent}/$qarch/usr/lib" "${QNX_TARGET:-/nonexistent}/$qarch/lib"; do
            ls "$d/$lib".so.* >/dev/null 2>&1 || continue
            cp "$d/$lib".so.* "$dir/lib/" 2>/dev/null
            break
        done
    done
    say "staged for QNX $ARCH in $dir"
}

# Preflight: everything the build and the run need, each with its fix.
# Exit status 0 when nothing blocks the run; notes do not block it.
do_doctor() {
    local bad=0 d lib tool hit
    ok()   { printf '  \033[32mok\033[0m     %s\n' "$*"; }
    need() { printf '  \033[31mneeds\033[0m  %s\n' "$*"; bad=$((bad + 1)); }
    note() { printf '  \033[33mnote\033[0m   %s\n' "$*"; }
    say "checking this computer for a QNX run"
    if (sdp) > /dev/null 2>&1; then
        sdp
        ok "QNX SDP environment: QNX_TARGET=$QNX_TARGET"
        hit=$(grep -rhm1 "define[[:space:]]*_NTO_VERSION" "$QNX_TARGET/usr/include/sys/" 2>/dev/null | awk '{print $3}' | head -1)
        case "$hit" in
            8*) ok "headers say _NTO_VERSION $hit (QNX OS 8.x)" ;;
            "") note "could not read _NTO_VERSION from the SDP headers; make sure this is SDP 8.0" ;;
            *)  need "headers say _NTO_VERSION $hit: this project targets QNX SDP 8.0" ;;
        esac
        printf '#include <sys/neutrino.h>\nint main(void) { return ChannelCreate(0) < 0; }\n' > /tmp/score-aip-probe.c
        if qcc -Vgcc_ntox86_64 -o /tmp/score-aip-probe /tmp/score-aip-probe.c 2> /tmp/score-aip-probe.err; then
            ok "qcc builds x86_64 programs for QNX"
            # The newest code, against these very headers, before anything runs:
            # each has a switch that builds without it, so a surprise costs one
            # result, not the run.
            qf="-Vgcc_ntox86_64 -std=gnu11 -D_QNX_SOURCE -Iinclude -Icore -Iclient"
            if qcc $qf -DAIP_HAVE_ONNX -isystem third_party/onnxruntime -c backends/backend_onnx.c \
                   -o /tmp/score-aip-probe.o 2> /tmp/score-aip-probe.err; then
                ok "the ONNX Runtime adapter compiles against these headers (dlfcn.h, C API 14)"
            else
                need "backends/backend_onnx.c does not compile here ($(grep -m1 'error' /tmp/score-aip-probe.err)): run BACKENDS=\"stub mlp llm\" $0 all and tell Harsh"
            fi
            if qcc $qf -c os/qnx/aip_nocode_qnx.c -o /tmp/score-aip-probe.o 2> /tmp/score-aip-probe.err; then
                ok "-X compiles against these headers (prot_exec, prot_write_and_exec)"
            else
                need "os/qnx/aip_nocode_qnx.c does not compile here ($(grep -m1 'error' /tmp/score-aip-probe.err)): run NOCODE=0 $0 all (only the -X check then fails) and tell Harsh"
            fi
        else
            need "qcc cannot build for x86_64: $(head -1 /tmp/score-aip-probe.err) (is the SDP license activated?)"
        fi
        for lib in libsecpol libslog2 libsocket; do
            hit=""
            for d in "$QNX_TARGET/x86_64/usr/lib" "$QNX_TARGET/x86_64/lib"; do
                ls "$d/$lib".* > /dev/null 2>&1 && hit=$d
            done
            if [ -n "$hit" ]; then ok "$lib in $hit"; continue; fi
            case $lib in
                libsecpol) need "libsecpol not in the SDP: build with 'make TARGET=qnx SECPOL=0' and tell Harsh" ;;
                libslog2)  need "libslog2 not in the SDP: build with 'make TARGET=qnx SLOG2=0' and tell Harsh" ;;
                libsocket) need "libsocket not in the SDP: only demo_drive needs it; drop -lsocket from DEMOLIBS in the Makefile and tell Harsh" ;;
            esac
        done
        for tool in tracelogger traceprinter; do
            hit=""
            for d in usr/bin usr/sbin bin sbin; do
                [ -x "$QNX_TARGET/x86_64/$d/$tool" ] && hit=$d
            done
            if [ -n "$hit" ]; then ok "$tool for the kernel trace"
            else note "$tool not in the SDP: the kernel-trace step is skipped unless the image has it"; fi
        done
    else
        need "QNX SDP 8.0: install it with the QNX Software Center (free non-commercial licence), then 'source ~/qnx800/qnxsdp-env.sh' or set QNX_ENV"
    fi
    if command -v qemu-system-x86_64 > /dev/null; then
        ok "$(qemu-system-x86_64 --version | head -1)"
    else
        need "qemu-system-x86_64: sudo apt install qemu-system-x86"
    fi
    if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then
        if [ "$ACCEL" = kvm ]; then ok "KVM in use (ACCEL=kvm): timings close to the real CPU"
        else note "KVM is usable here: 'ACCEL=kvm $0 test' runs the guest on the real CPU; the default, TCG, emulates it (slower, timings stretched)"; fi
    else
        [ "$ACCEL" = kvm ] && need "ACCEL=kvm but /dev/kvm is not usable: add yourself to the kvm group, or drop ACCEL"
        note "no KVM: QEMU emulates the CPU (TCG); the run works, latencies are stretched"
    fi
    command -v mcopy > /dev/null && ok "mtools" || need "mtools: sudo apt install mtools"
    { command -v mkfs.fat > /dev/null || [ -x /usr/sbin/mkfs.fat ]; } && ok "mkfs.fat" || need "mkfs.fat: sudo apt install dosfstools"
    if [ -f "$IMAGE_DIR/ifs.bin" ] && [ -f "$IMAGE_DIR/disk-qemu" ]; then
        ok "QNX QEMU image in $IMAGE_DIR"
    else
        need "a QNX QEMU image in $IMAGE_DIR: mkdir -p ${IMAGE_DIR%/output} && cd ${IMAGE_DIR%/output} && mkqnximage --type=qemu --arch=x86_64 --build (or set IMAGE_DIR)"
    fi
    python3 -c "import cryptography" 2> /dev/null && ok "python3-cryptography (the timing-admission refusal runs)" ||
        note "python3-cryptography missing: the timing-admission refusal step is skipped (sudo apt install python3-cryptography)"
    hit=$(df -Pm /tmp 2> /dev/null | awk 'NR == 2 {print $4}')
    [ -n "$hit" ] && [ "$hit" -lt 500 ] && note "only ${hit} MB free in /tmp; the run needs about 300 MB"
    if [ -n "$(git status --porcelain 2> /dev/null)" ]; then
        note "uncommitted changes: the results will name commit $(git rev-parse --short HEAD) but include them"
    else
        ok "clean checkout at $(git rev-parse --short HEAD)"
    fi
    if [ "$bad" -eq 0 ]; then say "ready: $0 all"; else say "$bad thing(s) to fix first"; fi
    [ "$bad" -eq 0 ]
}

case "${1:-all}" in
    doctor) do_doctor ;;
    build) do_build ;;
    test)  do_test ;;
    live)  do_live ;;
    demo)  do_demo ;;
    image) do_image ;;
    stage) sdp; do_stage "${2:-}" ;;
    all)   do_build && do_test ;;
    results) do_results "${2:-}" ;;
    *)     awk 'NR >= 3 && /^set -u$/ { exit } NR >= 3' "$0"; exit 2 ;;   # the header
esac
