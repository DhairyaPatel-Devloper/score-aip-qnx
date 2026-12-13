#!/bin/sh
# The ONNX Runtime adapter against the real ONNX Runtime library. make test
# loads a stand-in (tests/fake_ort.c); this script loads the real thing. The
# onnx-check workflow runs it on GitHub with one pinned ONNX Runtime release,
# only when asked (.github/workflows/onnx-check.yml). By hand, with any
# libonnxruntime.so.1 of version 1.14 or later:
#
#   tests/ort_real.sh /path/to/libonnxruntime.so.1 [results_dir]
#
# Checks, each printed as ok or FAIL, then one RESULT line:
#   1. the service opens the library and names its version;
#   2. one network, two runtimes (demo_onnx): the built-in runtime and ONNX
#      Runtime pick the same class for the 64 held-out test vectors, and
#      their scores agree within 1e-4;
#   3. a run past its client's 100 ms deadline is stopped inside ONNX Runtime
#      (RunOptionsSetTerminate): tests/data/loop.onnx, asked for 2.5 billion
#      passes, with the time that would take worked out from a run that
#      finishes (100,000 passes);
#   4. ONNX Runtime starts no threads of its own in the service: one intra-op
#      and one inter-op thread, sequential, runs it on the QM worker;
#   5. all of it again under -X (no new executable code after start-up).
#
# SPDX-License-Identifier: Apache-2.0
set -u
cd "$(dirname "$0")/.."
BUILD=${BUILD:-build/linux}
LIB=${1:-}
RES=${2:-}
if [ -z "$LIB" ] || [ ! -f "$LIB" ]; then
    echo "usage: tests/ort_real.sh /path/to/libonnxruntime.so.1 [results_dir]"
    exit 2
fi
case $LIB in /*) ;; *) LIB="$PWD/$LIB" ;; esac
python3 -c "import cryptography" 2>/dev/null ||
    { echo "ort_real: signing the test package needs python3-cryptography"; exit 2; }
for f in score-aip scoreai demo_onnx; do
    [ -x "$BUILD/$f" ] || { echo "ort_real: $BUILD/$f is missing (run make)"; exit 2; }
done
W=$(mktemp -d /tmp/aip-ort.XXXXXX)
SRV=""
NAME=""
fails=0
checks=0
ok() { checks=$((checks + 1)); echo "ok   $*"; }
bad() {
    checks=$((checks + 1)); fails=$((fails + 1)); echo "FAIL $*"
    [ -f "$W/out" ] && sed 's/^/     | /' "$W/out"
}
keep() { [ -n "$RES" ] && cp "$1" "$RES/$2" 2>/dev/null; return 0; }
stop() {
    if [ -n "$SRV" ]; then
        kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null; SRV=""
        keep "$W/$NAME.log" "service-$NAME.log"
    fi
}
bbclean() { rm -f "/dev/shm/scoreai-bb$(printf %s "$W" | tr '/.' '__')_"*; }
trap 'stop; bbclean; rm -rf "$W"' EXIT
cli() { SCOREAI_SOCKET="$W/$NAME.sock" "$BUILD/scoreai" "$@"; }
start() {   # name [service options] [VAR=value ...]
    NAME=$1; shift
    opts=""
    while [ $# -gt 0 ] && [ "${1#-}" != "$1" ]; do opts="$opts $1"; shift; done
    # shellcheck disable=SC2086
    env "$@" "$BUILD/score-aip" $opts -L "$W/$NAME.sock" -S "$W/$NAME.store" -K "$W/trust" \
        -c "$W/deploy.conf" > "$W/$NAME.log" 2>&1 &
    SRV=$!
    cli wait -t 5 > /dev/null || { echo "FAIL the service ($NAME) did not start"; cat "$W/$NAME.log"; exit 1; }
}
threads() { ls "/proc/$SRV/task" 2>/dev/null | wc -l | tr -d ' '; }
settled() { # the thread count once client connections are gone (each has two)
    n=$(threads)
    for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
        sleep 0.1; m=$(threads); [ "$m" = "$n" ] && break; n=$m
    done
    echo "$n"
}
ms_since() { echo $(( ($(date +%s%N) - $1) / 1000000 )); }
[ -n "$RES" ] && mkdir -p "$RES"

# Packages: the two perception packages as shipped, and the Loop model signed
# with a key made here.
mkdir -p "$W/trust" "$W/pkgs"
python3 tools/aipkg.py keygen "$W/k" > /dev/null
cp "$W/k.pub" models/trust/dev.pub "$W/trust/"
cp -r models/packages/perception-1.1.0 models/packages/perception-onnx-1.1.0 "$W/pkgs/"
python3 tools/aipkg.py build --name onnx-loop --version 1.0.0 --runtime "onnxruntime>=1.14.0" \
    --model tests/data/loop.onnx --input scan:float32:1,65 --output scores:float32:1,4 \
    --rollback-min 1.0.0 --key "$W/k.key" --out "$W/pkgs/onnx-loop" > /dev/null ||
    { echo "FAIL the Loop package did not build"; exit 1; }
{ cat models/deploy.conf; echo "onnx-loop  qm  max_sessions=2"; } > "$W/deploy.conf"

# One stopped run: the Loop at speed 25 (2.5 billion passes) with a 100 ms
# deadline. Prints the time to the answer; returns 0 if it was stopped.
stopped_run() {
    t0=$(date +%s%N)
    timeout 60 env SCOREAI_SOCKET="$W/$NAME.sock" "$BUILD/scoreai" perceive -d 100 -m onnx-loop 40 25 \
        > "$W/out" 2>&1
    rc=$?
    STOP_MS=$(ms_since "$t0")
    [ "$rc" -ne 0 ] && [ "$rc" -ne 124 ] && [ "$STOP_MS" -lt 2000 ] &&
        grep -q "Exiting due to terminate flag" "$W/$NAME.log"
}

echo "-- without the library: the thread count to compare against"
start base SCOREAI_ORT_LIB="$W/no-such-library.so"
T_BASE=$(settled)
stop

echo "-- with ONNX Runtime from $LIB"
start ort SCOREAI_ORT_LIB="$LIB"
cli status > "$W/out" 2>&1
VER=$(sed -n 's/.*onnxruntime \([0-9][0-9.]*\).*/\1/p' "$W/out" | head -n 1)
if [ -n "$VER" ] && grep -q "onnxruntime: $VER loaded from $LIB" "$W/ort.log"; then
    ok "the service opened the library: ONNX Runtime $VER"
else
    bad "the service did not open $LIB"
    sed 's/^/     | /' "$W/ort.log"
    echo "RESULT test=ort_real ort=none checks=$checks failed=$fails"
    exit 1
fi
T_START=$(settled)

SCOREAI_SOCKET="$W/ort.sock" "$BUILD/demo_onnx" -P "$W/pkgs" -T "ort-$VER" > "$W/demo.txt" 2>&1
rc=$?
keep "$W/demo.txt" "demo_onnx-$VER.txt"
R=$(grep '^RESULT demo=onnx' "$W/demo.txt")
field() { printf '%s\n' "$R" | tr ' ' '\n' | sed -n "s/^$1=//p"; }
cp "$W/demo.txt" "$W/out"
if [ "$rc" -eq 0 ]; then
    ok "one network, two runtimes: the same class for $(field agree) of $(field vectors) test vectors," \
        "scores within $(field max_diff); accuracy $(field right_native) and $(field right_onnx) of 64"
else
    bad "the two runtimes do not agree (demo_onnx exit $rc)"
fi
rm -f "$W/out"

cli pkg install "$W/pkgs/onnx-loop" > "$W/out" 2>&1 && ok "the Loop model installs" ||
    bad "the Loop model did not install"
cli perceive -m onnx-loop 40 0 > "$W/out" 2>&1 &&
    ok "it loads (the batch dimension of its input is open and runs as 1; the warm-up on zeros, 0 passes," \
        "finished) and answers at once at speed 0" ||
    bad "the Loop model did not load or did not answer at speed 0"
# What one pass costs, from a run that finishes: speed 0.001 is 100,000 passes.
cli perceive -m onnx-loop 40 0.001 > "$W/out" 2>&1
PASSES=$(sed -n 's/.*(scores \([0-9.]*\) .*/\1/p' "$W/out")
RT_MS=$(sed -n 's/.* \([0-9.]*\) ms in runtime.*/\1/p' "$W/out")
PASS_US=$(awk -v ms="${RT_MS:-0}" -v n="${PASSES:-0}" 'BEGIN { if (n > 0) printf "%.2f", ms * 1000 / n }')
FULL_H=$(awk -v us="${PASS_US:-0}" 'BEGIN { printf "%.1f", us * 2.5e9 / 3.6e9 }')
if [ "$PASSES" = "100000.00" ] && [ -n "$PASS_US" ]; then
    ok "a run that finishes: 100,000 passes in $RT_MS ms inside ONNX Runtime, $PASS_US us a pass," \
        "so the 2.5 billion passes below would take about $FULL_H hours"
else
    bad "the 100,000-pass run did not finish as expected"
fi
if stopped_run; then
    ok "a run of 2.5 billion passes was stopped inside ONNX Runtime at its client's 100 ms deadline" \
        "(answer after $STOP_MS ms; ONNX Runtime logged: Exiting due to terminate flag being set to true)"
else
    bad "the long run was not stopped at the deadline (answer after $STOP_MS ms)"
    grep "onnxruntime" "$W/ort.log" | tail -n 5 | sed 's/^/     | log: /'
fi
S1=$STOP_MS
cli perceive -m onnx-loop 40 0 > "$W/out" 2>&1 && cli perceive -m perception-onnx 40 25 > "$W/out" 2>&1 &&
    ok "the QM worker is free again afterwards" || bad "no answer after the stopped run"

T_END=$(settled)
rm -f "$W/out"
if [ "$T_START" = "$T_BASE" ] && [ "$T_END" = "$T_START" ]; then
    ok "ONNX Runtime started no threads of its own: $T_BASE threads without the library," \
        "$T_START with it, $T_END after every run above"
else
    bad "ONNX Runtime started threads: $T_BASE without the library, $T_START with it, $T_END after the runs"
fi
stop

NOCODE=skip
echo "-- with -X: no new executable code after start-up"
if ! grep -q "^Seccomp:" /proc/self/status; then
    echo "skip this kernel has no seccomp, so -X cannot work here"
else
    start nocode -X SCOREAI_ORT_LIB="$LIB"
    cli status > "$W/out" 2>&1
    if grep -q "no new code after start-up (-X): seccomp" "$W/nocode.log" && grep -q "onnxruntime $VER" "$W/out"; then
        ok "the service locked itself with ONNX Runtime $VER already open"
    else
        bad "-X did not start with the library"
    fi
    SCOREAI_SOCKET="$W/nocode.sock" "$BUILD/demo_onnx" -P "$W/pkgs" -r 5 -T "ort-$VER-X" > "$W/out" 2>&1 &&
        ok "under -X the two runtimes still agree: ONNX Runtime creates sessions and runs without new code" ||
        bad "demo_onnx failed under -X"
    keep "$W/out" "demo_onnx-$VER-X.txt"
    rm -f "$W/out"
    if cli pkg install "$W/pkgs/onnx-loop" > "$W/out" 2>&1 && stopped_run; then
        ok "and a long run is still stopped at its deadline (answer after $STOP_MS ms)"
        NOCODE=ok
    else
        bad "the deadline stop failed under -X"
        NOCODE=fail
    fi
    stop
fi

echo "RESULT test=ort_real ort=$VER checks=$checks failed=$fails agree=$(field agree)/$(field vectors)" \
    "max_diff=$(field max_diff) p50_native_us=$(field p50_native_us) p50_onnx_us=$(field p50_onnx_us)" \
    "p99_onnx_us=$(field p99_onnx_us) pass_us=${PASS_US:-} full_run_h=${FULL_H:-} stop_ms=$S1" \
    "threads=$T_BASE/$T_START/$T_END nocode=$NOCODE"
if [ "$fails" -eq 0 ]; then echo "ort_real: PASS"; exit 0; fi
echo "ort_real: FAIL"
exit 1
