#!/bin/sh
# The ONNX Runtime adapter end to end, with tests/fake_ort.c loaded as the
# library (SCOREAI_ORT_LIB), as the real one would be. The service names the
# runtime, installs and runs an ONNX package, stops a run at the client's
# deadline, refuses the runtime in the safety domain at activation and at
# load, and refuses ONNX packages when the library is missing or too old,
# while it keeps serving every other model. demo_onnx, which compares the
# two runtimes, reports a runtime that answers differently and one that is
# missing. tests/ort_real.sh runs the same adapter against the real library.
# SPDX-License-Identifier: Apache-2.0
set -u
cd "$(dirname "$0")/.."
BUILD=${BUILD:-build/linux}
FAKE="$PWD/$BUILD/libfakeort.so"
python3 -c "import cryptography" 2>/dev/null ||
    { echo "e2e_onnx: skipped (signing the test packages needs python3-cryptography)"; exit 0; }
[ -f "$FAKE" ] || { echo "e2e_onnx: $FAKE is missing (make $BUILD/libfakeort.so)"; exit 1; }
W=$(mktemp -d /tmp/aip-onnx.XXXXXX)
SRV=""
fail=0
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; [ -f "$W/out" ] && sed 's/^/     | /' "$W/out"; fail=1; }
stop() { if [ -n "$SRV" ]; then kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null; SRV=""; fi; }
bbclean() { rm -f "/dev/shm/scoreai-bb$(printf %s "$W" | tr '/.' '__')_"*; }
trap 'stop; bbclean; rm -rf "$W"' EXIT
cli() { SCOREAI_SOCKET="$W/sock" "$BUILD/scoreai" "$@"; }
start() {   # [VAR=value ...]: the service's environment
    env "$@" "$BUILD/score-aip" -L "$W/sock" -S "$W/store" -K "$W/trust" -c "$W/deploy.conf" > "$W/log" 2>&1 &
    SRV=$!
    cli wait -t 5 > /dev/null || { echo "FAIL the service did not start"; cat "$W/log"; exit 1; }
}

# Text models for the fake runtime, signed with a key made here
mkdir -p "$W/trust" "$W/src"
python3 tools/aipkg.py keygen "$W/k" > /dev/null
cp "$W/k.pub" models/trust/dev.pub "$W/trust/"
mk() {      # name op
    printf 'FAKEORT\nin scan float32 1,65\nout scores float32 1,4\nop %s\n' "$2" > "$W/src/$1.onnx"
    python3 tools/aipkg.py build --name "$1" --version 1.0.0 --runtime "onnxruntime>=1.14.0" \
        --model "$W/src/$1.onnx" --input scan:float32:1,65 --output scores:float32:1,4 \
        --rollback-min 1.0.0 --key "$W/k.key" --out "$W/pkg/$1" > /dev/null
}
mk onnx-stats stats
mk onnx-slow slow
mk onnx-safe stats
mk onnx-late stats
mk onnx-x stats
# For demo_onnx: the shipped perception 1.1.0, and a perception-onnx 1.1.0
# whose stand-in model answers differently (the input's statistics).
mkdir -p "$W/demo"
cp -r models/packages/perception-1.1.0 "$W/demo/"
printf 'FAKEORT\nin scan float32 1,65\nout scores float32 1,4\nop stats\n' > "$W/src/perception-onnx.onnx"
python3 tools/aipkg.py build --name perception-onnx --version 1.1.0 --runtime "onnxruntime>=1.14.0" \
    --model "$W/src/perception-onnx.onnx" --input scan:float32:1,65 --output scores:float32:1,4 \
    --rollback-min 1.1.0 --key "$W/k.key" --out "$W/demo/perception-onnx-1.1.0" > /dev/null
cat > "$W/deploy.conf" <<EOF
onnx-stats   qm       max_sessions=4
onnx-slow    qm       max_sessions=4
onnx-safe    safety
onnx-x       qm
perception   safety   max_sessions=4
perception-onnx  qm   max_sessions=4
EOF

echo "-- with the library"
start SCOREAI_ORT_LIB="$FAKE" FAKE_ORT_LOG="$W/fake.log"
cli status > "$W/out" 2>&1
grep -q "onnxruntime 1.14.0" "$W/out" && ok "status names the runtime and the library's version" \
    || bad "status does not name onnxruntime 1.14.0"
grep -q "onnxruntime: 1.14.0 loaded from $FAKE" "$W/log" && grep -q "onnxruntime: fake runtime ready" "$W/log" &&
    ok "the service log says which library it opened, and carries ONNX Runtime's own lines" \
    || bad "the service log does not show the library"
cli pkg install "$W/pkg/onnx-stats" > "$W/out" 2>&1 && ok "an ONNX package installs (register, verify, activate)" \
    || bad "the ONNX package did not install"
cli perceive -m onnx-stats 40 25 > "$W/out" 2>&1 && ok "and answers a request" || bad "perceive on the ONNX model"
cli pkg install "$W/pkg/onnx-slow" > /dev/null 2>&1
t0=$(date +%s%N)
cli perceive -d 100 -m onnx-slow 40 25 > "$W/out" 2>&1
rc=$?
ms=$(( ($(date +%s%N) - t0) / 1000000 ))
if [ $rc -ne 0 ] && [ $ms -lt 2000 ] && grep -q "^terminated$" "$W/fake.log"; then
    ok "a run past its client's 100 ms deadline is stopped in the runtime (answer after $ms ms)"
else
    bad "the slow run was not stopped at the deadline (exit $rc, $ms ms)"
fi
cli perceive -m onnx-stats 40 25 > "$W/out" 2>&1 && ok "the worker is free again afterwards" \
    || bad "no answer after the stopped run"
SCOREAI_SOCKET="$W/sock" "$BUILD/demo_onnx" -P "$W/demo" -r 2 > "$W/out" 2>&1
rc=$?
[ $rc -eq 1 ] && grep -q "\[FAIL\] the same class from both runtimes" "$W/out" &&
    grep -q "^RESULT demo=onnx " "$W/out" &&
    ok "demo_onnx catches a runtime whose answers differ from the built-in one's" ||
    bad "demo_onnx did not report the differing runtime (exit $rc)"
cli pkg install "$W/pkg/onnx-safe" > "$W/out" 2>&1
rc=$?
[ $rc -eq 3 ] && grep -q "activate: RUNTIME_INCOMPATIBLE (refused: onnxruntime is for QM workloads" "$W/out" &&
    ok "activation refuses it where the deployment config says safety" || bad "onnx-safe was not refused (exit $rc)"
stop

echo "-- with -X: no new code after start-up"
if ! grep -q "^Seccomp:" /proc/self/status; then
    echo "skip this kernel has no seccomp, so -X cannot work here"
else
env SCOREAI_ORT_LIB="$FAKE" "$BUILD/score-aip" -X -L "$W/sock" -S "$W/store" -K "$W/trust" -c "$W/deploy.conf" \
    > "$W/log" 2>&1 &
SRV=$!
cli wait -t 5 > /dev/null || { echo "FAIL the service did not start with -X"; cat "$W/log"; exit 1; }
grep -q "no new code after start-up (-X): seccomp" "$W/log" &&
    grep -q "^Seccomp:[[:space:]]*2$" /proc/$SRV/status && grep -q "^NoNewPrivs:[[:space:]]*1$" /proc/$SRV/status &&
    ok "the kernel shows the filter on the service (Seccomp 2, NoNewPrivs 1)" || bad "-X did not lock the service"
cli status > "$W/out" 2>&1
grep -q "onnxruntime 1.14.0" "$W/out" && ok "ONNX Runtime was opened before the lock" || bad "the runtime is missing under -X"
cli perceive -m onnx-stats 40 25 > "$W/out" 2>&1 && cli pkg install "$W/pkg/onnx-x" > "$W/out" 2>&1 &&
    cli perceive -m onnx-x 40 25 > "$W/out" 2>&1 && cli perceive -m onnx-stats 15 20 > "$W/out" 2>&1 &&
    ok "requests and a new install still work under it" || bad "the service did not work under -X"
stop
fi

echo "-- a version activated earlier, now deployed in the safety domain"
sed 's/^onnx-stats .*/onnx-stats   safety/' "$W/deploy.conf" > "$W/d2" && mv "$W/d2" "$W/deploy.conf"
start SCOREAI_ORT_LIB="$FAKE"
cli perceive -m onnx-stats 40 25 > "$W/out" 2>&1
rc=$?
[ $rc -ne 0 ] && grep -q "onnx-stats 1.0.0: runtime onnxruntime is for QM workloads and the deployment config puts the model in the safety domain; not loaded" "$W/log" &&
    ok "the load is refused too" || bad "the load in the safety domain was not refused (exit $rc)"
stop

echo "-- without the library"
start SCOREAI_ORT_LIB="$W/no-such-library.so"
cli status > "$W/out" 2>&1
grep -q "onnxruntime unavailable" "$W/out" && ok "status shows the runtime unavailable" \
    || bad "status does not show onnxruntime unavailable"
SCOREAI_SOCKET="$W/sock" "$BUILD/demo_onnx" -P "$W/demo" > "$W/out" 2>&1
rc=$?
[ $rc -eq 2 ] && grep -q "ONNX Runtime is not available to this service" "$W/out" &&
    ok "demo_onnx says the runtime is missing and how to give it one (exit 2)" ||
    bad "demo_onnx without the library (exit $rc)"
grep -q "onnxruntime: cannot load $W/no-such-library.so" "$W/log" &&
    ok "the log names the library it could not open, and tried no other" || bad "no log line for the missing library"
cli pkg install "$W/pkg/onnx-late" > "$W/out" 2>&1
rc=$?
[ $rc -eq 3 ] && grep -q "verify: RUNTIME_INCOMPATIBLE" "$W/out" &&
    ok "an ONNX package is refused at verification" || bad "onnx-late was not refused (exit $rc)"
cli pkg install models/packages/perception-1.0.0 > /dev/null 2>&1 && cli perceive -m perception 40 25 > "$W/out" 2>&1 &&
    ok "and every other model is still served" || bad "the built-in perception model did not run"
stop

echo "-- without SCOREAI_ORT_LIB and without ONNX Runtime on the loader path"
start SCOREAI_ORT_LIB=
if grep -q "onnxruntime: .* loaded from libonnxruntime" "$W/log"; then
    echo "skip an ONNX Runtime is installed on this computer"
else
    grep -q "onnxruntime: cannot load libonnxruntime.so.1 or libonnxruntime.so (" "$W/log" &&
        ok "the log names both libraries it looked for" || bad "the log does not name both default libraries"
fi
stop

echo "-- with a library that is too old"
start SCOREAI_ORT_LIB="$FAKE" FAKE_ORT_API=13
cli status > "$W/out" 2>&1
grep -q "onnxruntime unavailable" "$W/out" &&
    grep -q "is 1.14.0; API version 14 (ONNX Runtime 1.14) or newer is needed" "$W/log" &&
    ok "a library without C API 14 is not used, and the log says why" || bad "the old library was not refused"
stop

[ $fail -eq 0 ] && echo "e2e_onnx: PASS" || { echo "e2e_onnx: FAIL"; exit 1; }
