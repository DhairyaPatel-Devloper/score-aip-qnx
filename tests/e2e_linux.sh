#!/bin/sh
# End-to-end on Linux: start the service, install the signed packages, run
# the demos against it. Same demos the QNX runbook runs on QEMU.
# SPDX-License-Identifier: Apache-2.0
set -u
cd "$(dirname "$0")/.."
BUILD=${BUILD:-build/linux}
W=$(mktemp -d /tmp/aip-e2e.XXXXXX)
export SCOREAI_SOCKET="$W/sock" SCOREAI_PKGS="$PWD/models/packages"
export SCOREAI_POSTMORTEM_DIR="$W"     # black box reports stay in the work dir, not /tmp
mkdir -p "$W/trust"; cp models/trust/dev.pub "$W/trust/"
# timing admission: a perception network too big for its 2 ms budget, signed
# with a key made for it (needs python3-cryptography)
XL=""
if python3 -c "import cryptography" 2>/dev/null &&
   python3 tools/make_xl_package.py "$W/xl" > /dev/null 2>&1; then
    cp "$W/xl/xl.pub" "$W/trust/"
    XL="$W/xl/perception-xl-1.0.0"
fi
"$BUILD/score-aip" -W -L "$SCOREAI_SOCKET" -S "$W/store" -K "$W/trust" -c models/deploy.conf -D \
    -Q workers=1,cpu=1 > "$W/server.log" 2>&1 &
SRV=$!
# black boxes live in /dev/shm, named after the endpoint: remove ours at exit
# (every endpoint under $W, also those of services that failed to start)
bbclean() { rm -f "/dev/shm/scoreai-bb$(printf %s "$W" | tr '/.' '__')_"*; }
trap 'kill $SRV 2>/dev/null; bbclean; rm -rf "$W"' EXIT
fail=0
t() { echo "-- $*"; "$@" > "$W/out" 2>&1; rc=$?; tail -n 3 "$W/out"; [ $rc -eq 0 ] || { cat "$W/out"; echo "FAILED ($rc): $*"; fail=1; }; }
# wait stops at once when what answers cannot be used (a fake service that
# refuses the handshake, as one of another protocol does), instead of
# waiting out its timeout and saying that nothing answered
python3 tests/fake_old_service.py "$W/oldsock" > /dev/null 2>&1 &
OLDPID=$!
echo "-- scoreai wait -t 3 against a service of another protocol (must stop at once)"
t0=$(date +%s%N)
SCOREAI_SOCKET="$W/oldsock" "$BUILD/scoreai" wait -t 3 > "$W/out" 2>&1; rc=$?
ms=$(( ($(date +%s%N) - t0) / 1000000 ))
kill $OLDPID 2>/dev/null; wait $OLDPID 2>/dev/null
tail -n 1 "$W/out"
[ $rc -eq 1 ] && [ $ms -lt 1500 ] && grep -q "different protocol versions" "$W/out" \
    || { echo "FAILED ($rc, ${ms} ms): wait did not report the protocol mismatch at once"; fail=1; }
# help: every command the CLI dispatches is listed, and the service's -h
# names the environment variables an operator sets
echo "-- scoreai help, score-aip -h"
"$BUILD/scoreai" help > "$W/help.txt" 2>&1 || { echo "FAILED: scoreai help exited non-zero"; fail=1; }
for c in status wait top models pkg plan perceive crash freeze blackbox version help; do
    grep -q "^  $c\b" "$W/help.txt" || { echo "FAILED: scoreai help does not list $c"; fail=1; }
done
"$BUILD/scoreai" --help | cmp -s - "$W/help.txt" || { echo "FAILED: scoreai --help differs from scoreai help"; fail=1; }
"$BUILD/score-aip" -h > "$W/svc_help.txt" 2>&1
for v in SCOREAI_HANG_MS SCOREAI_START_MS SCOREAI_POSTMORTEM_DIR SCOREAI_ORT_LIB SECPOL_scoreai_; do
    grep -q "$v" "$W/svc_help.txt" || { echo "FAILED: score-aip -h does not mention $v"; fail=1; }
done
# scoreai wait: returns once the service just started answers (QNX: waitfor)
t "$BUILD/scoreai" wait
grep -q "^score-aip .* is up (pid [0-9]*) after [0-9.]* ms$" "$W/out" \
    || { echo "FAILED: scoreai wait did not report the service up"; fail=1; }
echo "-- scoreai wait -t 1 on an endpoint with no service (must fail)"
SCOREAI_SOCKET="$W/nobody" "$BUILD/scoreai" wait -t 1 > "$W/out" 2>&1; rc=$?
tail -n 1 "$W/out"
[ $rc -eq 1 ] && grep -q "^scoreai: no service answered at $W/nobody within 1 s" "$W/out" \
    || { echo "FAILED ($rc): scoreai wait -t 1 did not time out cleanly"; fail=1; }
t "$BUILD/scoreai" version
"$BUILD/scoreai" status | grep -q "^Supervisor:   restarts the service at once if it dies, kills and restarts it if it hangs or never comes up, slows a crash storm" \
    || { "$BUILD/scoreai" status | grep Supervisor; echo "FAILED: status does not say what the supervisor does"; fail=1; }
"$BUILD/scoreai" version | grep -q "service score-aip $(sed -n 's/^#define SCOREAI_VERSION_STRING "\(.*\)"/\1/p' include/scoreai_version.h)" \
    || { echo "FAILED: the service did not report this release's version"; fail=1; }
t "$BUILD/scoreai" pkg install models/packages/perception-1.0.0
grep -q "^timing admission: admitted: p99 .* within the 2.0 ms budget" "$W/out" \
    || { echo "FAILED: perception 1.0.0 was not measured and admitted"; fail=1; }
# perceive -m: any package that reads a scan and returns the four scores
t "$BUILD/scoreai" perceive -m perception 40 45
grep -q "^  domain monitor: OUTSIDE what the model was trained on: ego_speed 45.00 m/s above the trained" "$W/out" \
    || { echo "FAILED: perceive -m perception did not show the monitor's verdict"; fail=1; }
"$BUILD/scoreai" blackbox | grep -Eq "domain +perception .*outside the trained domain \(bounds\)$" \
    || { "$BUILD/scoreai" blackbox | tail -n 4; echo "FAILED: the black box did not record the input leaving the domain"; fail=1; }
echo "-- scoreai perceive -m nosuch (must fail, naming the package)"
"$BUILD/scoreai" perceive -m nosuch 40 25 > "$W/out" 2>&1; rc=$?
tail -n 1 "$W/out"
[ $rc -eq 1 ] && grep -q "^scoreai: load nosuch: " "$W/out" \
    || { echo "FAILED ($rc): perceive -m nosuch did not fail naming the package"; fail=1; }
if [ -n "$XL" ]; then
    echo "-- scoreai pkg install perception-xl-1.0.0 (must be refused)"
    "$BUILD/scoreai" pkg install "$XL" > "$W/out" 2>&1; rc=$?
    tail -n 1 "$W/out"
    [ $rc -eq 3 ] && grep -q "^activate: BUDGET_EXCEEDED (refused: p99 .* over the 2.0 ms budget" "$W/out" \
        || { echo "FAILED ($rc): perception-xl was not refused by its timing admission"; fail=1; }
    "$BUILD/scoreai" pkg list | grep -Eq "^perception-xl +1\.0\.0 +verified " \
        || { echo "FAILED: perception-xl should be verified, not active"; fail=1; }
    "$BUILD/scoreai" pkg list | grep -Eq "^perception +1\.0\.0 +active " \
        || { echo "FAILED: perception 1.0.0 should still be active"; fail=1; }
else
    echo "SKIP: timing admission of perception-xl (python3-cryptography is missing)"
fi
t "$BUILD/demo_lifecycle" "$SCOREAI_PKGS"
t "$BUILD/demo_deadline"
t "$BUILD/demo_priority"
t "$BUILD/demo_shm"
t "$BUILD/demo_stress"
t "$BUILD/demo_fuzz" 1500
t "$BUILD/demo_mixed" -t 3 -r 50 -d 10 -n 1 -T linux-e2e
t "$BUILD/demo_budget" -t 2 -T linux-e2e
t "$BUILD/demo_restart" -T linux-e2e
t "$BUILD/demo_async" -T linux-e2e          # QNX only: says so on Linux
t "$BUILD/scoreai" status
# demo_restart ends with a hang (SIGSTOP), so the last report is the heartbeat's
"$BUILD/scoreai" status | grep -q "^Last crash:   pid .*hung, no heartbeat for [0-9]* ms" \
    || { echo "FAILED: status does not report the hang from the black box"; fail=1; }
t "$BUILD/scoreai" blackbox
t "$BUILD/demo_death" -T linux-e2e          # SIGKILL between two ticks; POLLHUP tells the loop
t "$BUILD/demo_odd" -P "$SCOREAI_PKGS"      # the operating-domain monitor, then 1.1.0 and a rollback
# The live drive demo: every scripted decision must happen. Deadline misses
# only count in plain builds (sanitizers slow everything down several times).
echo "-- $BUILD/demo_drive (38 s scenario, crash test at 36 s)"
"$BUILD/demo_drive" -P "$SCOREAI_PKGS" -t 38 -n 1 -q -j -K 36 -S 1.1.0 -T e2e > "$W/drive.jsonl" 2> "$W/drive.err"
case "$BUILD" in *asan*|*tsan*) STRICT="" ;; *) STRICT="--strict-rt" ;; esac
python3 tests/check_drive.py "$W/drive.jsonl" $STRICT --monitor || { cat "$W/drive.err"; echo "FAILED: demo_drive"; fail=1; }
if [ "$(id -u)" = 0 ]; then
    # second instance with per-operation group rules for the access-control demo
    S2="$W/sock2"
    SECPOL_scoreai_load_GID=2000 SECPOL_scoreai_invoke_GID=2000 SECPOL_scoreai_lifecycle_GID=3000 \
    SECPOL_scoreai_admin_GID=3000 "$BUILD/score-aip" -L "$S2" -S "$W/store" -K "$W/trust" \
        -c models/deploy.conf > "$W/server2.log" 2>&1 &
    S2PID=$!
    SCOREAI_SOCKET="$S2" "$BUILD/scoreai" wait > /dev/null; chmod 777 "$W"
    SCOREAI_SOCKET="$S2" t "$BUILD/demo_secpol"
    kill $S2PID
fi
# The safety lane: a third instance where only group 4242 may open
# safety-domain models (QNX checks the scoreai/safety ability instead).
S3="$W/sock3"
SECPOL_scoreai_safety_GID=4242 "$BUILD/score-aip" -L "$S3" -S "$W/store" -K "$W/trust" \
    -c models/deploy.conf -D > "$W/server3.log" 2>&1 &
S3PID=$!
SCOREAI_SOCKET="$S3" "$BUILD/scoreai" wait > /dev/null
[ "$(id -u)" = 0 ] && chmod 777 "$W"
SCOREAI_SOCKET="$S3" t "$BUILD/demo_safety_gate" -T linux-e2e
grep -q "safety gate: pid" "$W/server3.log" || { echo "FAILED: the refusal is not in the service log"; fail=1; }
kill $S3PID
# A crash soon after start-up is still a crash: the -W supervisor restarts a
# service that was serving at once. Only one that never came up counts
# toward the crash-loop pause (200 ms, 400 ms, ...), which used to hit any
# service that died within a second of starting.
S4="$W/sock4"
"$BUILD/score-aip" -W -L "$S4" -S "$W/store4" -K "$W/trust" -c models/deploy.conf > "$W/server4.log" 2>&1 &
S4PID=$!
SCOREAI_SOCKET="$S4" "$BUILD/scoreai" wait > "$W/out" 2>&1
first=$(sed -n 's/.* after \([0-9]*\)\.[0-9] ms$/\1/p' "$W/out")
SCOREAI_SOCKET="$S4" "$BUILD/scoreai" crash > /dev/null
SCOREAI_SOCKET="$S4" "$BUILD/scoreai" wait > "$W/out" 2>&1
back=$(sed -n 's/.* after \([0-9]*\)\.[0-9] ms$/\1/p' "$W/out")
echo "-- crash right after start-up: first start ${first:-?} ms, back after ${back:-?} ms"
[ -n "$first" ] && [ -n "$back" ] && [ "$back" -lt $((first + 150)) ] \
    || { cat "$W/server4.log"; echo "FAILED: a crash soon after start-up was held back like a crash loop"; fail=1; }
grep -q "start-up failure" "$W/server4.log" && { echo "FAILED: a pause after the crash of a serving service"; fail=1; }
# A crash is seen the moment it happens (SIGCHLD), not at the supervisor's
# next 50 ms heartbeat check: three more crashes, each back within 10 ms of
# a first start (polling put every one about 35 ms later).
backs=""
for i in 1 2 3; do
    SCOREAI_SOCKET="$S4" "$BUILD/scoreai" crash > /dev/null
    SCOREAI_SOCKET="$S4" "$BUILD/scoreai" wait > "$W/out" 2>&1
    backs="$backs $(sed -n 's/.* after \([0-9]*\)\.[0-9] ms$/\1/p' "$W/out")"
done
slowest=$(printf '%s\n' $backs | sort -n | tail -n 1)
echo "-- three more crashes: back after${backs} ms (first start ${first:-?} ms)"
[ -n "$slowest" ] && [ "$slowest" -le $((first + 10)) ] \
    || { echo "FAILED: the supervisor noticed crashes late (slowest ${slowest:-?} ms)"; fail=1; }
# ... but a crash storm is slowed down: the fifth restart within 10 s, and
# every one after it while the storm lasts, waits 500 ms. The service is
# never given up on, since it starts fine every time. The pause starts when
# the service dies, before `scoreai crash` has even exited, so it is timed
# from the crash command, not by `scoreai wait` (which, on a slow runner
# under a sanitizer, starts up to 200 ms into it); and the supervisor must
# say it paused for both.
storm="" total=""
for i in 1 2; do
    t0=$(date +%s%N)
    SCOREAI_SOCKET="$S4" "$BUILD/scoreai" crash > /dev/null
    SCOREAI_SOCKET="$S4" "$BUILD/scoreai" wait > "$W/out" 2>&1
    total="$total $(( ($(date +%s%N) - t0) / 1000000 ))"
    storm="$storm $(sed -n 's/.* after \([0-9]*\)\.[0-9] ms$/\1/p' "$W/out")"
done
quickest=$(printf '%s\n' $total | sort -n | head -n 1)
paused=$(grep -c "restarts in .* s; next start in 500 ms" "$W/server4.log")
echo "-- the fifth and sixth crash within 10 s: back after${total} ms from the crash command (wait saw${storm} ms), ${paused} paused"
[ -n "$quickest" ] && [ "$quickest" -ge 450 ] && [ "$paused" -ge 2 ] \
    && ! grep -q "giving up" "$W/server4.log" \
    || { grep "supervisor:" "$W/server4.log" | tail -n 14; echo "FAILED: a crash storm was not slowed down (or was given up on)"; fail=1; }
kill $S4PID
# ... while a service that never comes up is retried with a growing pause,
# then given up on, so a broken configuration cannot spin
echo "-- a service that cannot start: retried with a pause, then given up on (about 2 s)"
"$BUILD/score-aip" -W -L "$W/no/such/dir/sock" -S "$W/store5" -K "$W/trust" -c models/deploy.conf \
    > "$W/server5.log" 2>&1; rc=$?
tail -n 1 "$W/server5.log"
[ $rc -eq 1 ] && grep -q "failed 5 times during start-up; giving up" "$W/server5.log" \
    && grep -q "start-up failure 4 in a row; next start in 800 ms" "$W/server5.log" \
    || { cat "$W/server5.log"; echo "FAILED ($rc): a start-up crash loop was not slowed and given up on"; fail=1; }
# A service that hangs during start-up never beats, so the heartbeat alone
# would never catch it. Here it blocks opening its deploy.conf, a FIFO with
# no writer: the supervisor must kill it after SCOREAI_START_MS, count it as
# a start-up failure and give up after five (timeout: a regression must not
# hang the suite).
mkfifo "$W/hang.conf"
echo "-- a service that hangs during start-up: killed after 300 ms, five times, then given up on"
SCOREAI_START_MS=300 timeout 30 "$BUILD/score-aip" -W -L "$W/sock7" -S "$W/store7" -K "$W/trust" \
    -c "$W/hang.conf" > "$W/server7.log" 2>&1; rc=$?
tail -n 1 "$W/server7.log"
[ $rc -eq 1 ] && grep -q "did not come up within 300 ms; killing it" "$W/server7.log" \
    && grep -q "failed 5 times during start-up; giving up" "$W/server7.log" \
    || { cat "$W/server7.log"; echo "FAILED ($rc): a start-up hang was not caught"; fail=1; }
# An orderly stop is not a crash: after SIGTERM the next instance on the
# same endpoint finds the black box marked clean and reports nothing.
S6="$W/sock6"
"$BUILD/score-aip" -L "$S6" -S "$W/store" -K "$W/trust" -c models/deploy.conf > "$W/server6.log" 2>&1 &
S6PID=$!
SCOREAI_SOCKET="$S6" "$BUILD/scoreai" wait > /dev/null
SCOREAI_SOCKET="$S6" "$BUILD/scoreai" perceive 25 20 > /dev/null
kill $S6PID; wait $S6PID 2>/dev/null
OLD6=$S6PID
"$BUILD/score-aip" -L "$S6" -S "$W/store" -K "$W/trust" -c models/deploy.conf > "$W/server6b.log" 2>&1 &
S6PID=$!
SCOREAI_SOCKET="$S6" "$BUILD/scoreai" wait > /dev/null
echo "-- an orderly stop, then a new instance on the same endpoint"
if grep -q "previous instance" "$W/server6b.log" || [ -e "$W/scoreai-postmortem-$OLD6.txt" ] ||
   SCOREAI_SOCKET="$S6" "$BUILD/scoreai" status | grep -q "^Last crash"; then
    grep "previous instance" "$W/server6b.log"
    echo "FAILED: an orderly stop (SIGTERM) was reported as a crash"; fail=1
fi
kill $S6PID; wait $S6PID 2>/dev/null
# Removing versions (upstream finding F6), through the CLI: planner 1.2.0's
# signed floor rules out any rollback, so 1.0.0 and 1.1.0 may go; 1.2.0,
# the active version, may not; a removed version comes back only as itself.
S8="$W/sock8"
"$BUILD/score-aip" -L "$S8" -S "$W/store8" -K "$W/trust" -c models/deploy.conf > "$W/server8.log" 2>&1 &
S8PID=$!
r8() { SCOREAI_SOCKET="$S8" "$BUILD/scoreai" "$@" > "$W/out" 2>&1; echo $?; }
SCOREAI_SOCKET="$S8" "$BUILD/scoreai" wait > /dev/null
echo "-- scoreai pkg remove"
for v in 1.0.0 1.1.0 1.2.0; do r8 pkg install "models/packages/planner-$v" > /dev/null; done
rc=$(r8 pkg remove planner 1.2.0)
[ "$rc" = 3 ] && grep -q "^remove: VERSION_IN_USE (refused: it is the active version)$" "$W/out" ||
    { cat "$W/out"; echo "FAILED ($rc): removing the active version was not refused"; fail=1; }
rc=$(r8 pkg remove planner 1.1.0)
[ "$rc" = 0 ] && grep -q "^remove: OK, freed [0-9.]* MiB$" "$W/out" ||
    { cat "$W/out"; echo "FAILED ($rc): planner 1.1.0 was not removed"; fail=1; }
r8 pkg list > /dev/null
grep -q "^planner .*1\.1\.0" "$W/out" && { echo "FAILED: planner 1.1.0 is still listed"; fail=1; }
grep -q "package planner 1.1.0 removed from the store" "$W/server8.log" ||
    { echo "FAILED: the removal is not in the service log"; fail=1; }
rc=$(r8 pkg register models/packages/planner-1.1.0)
[ "$rc" = 0 ] || { cat "$W/out"; echo "FAILED ($rc): the same package did not register again"; fail=1; }
r8 pkg list > /dev/null
grep -q "^planner .*1\.2\.0 .*active" "$W/out" ||
    { cat "$W/out"; echo "FAILED: planner 1.2.0 is no longer the active version"; fail=1; }
kill $S8PID; wait $S8PID 2>/dev/null
# Shadow mode through the CLI, with a deployment rule that asks for 100
# compared frames before perception 1.1.0 may replace 1.0.0.
S9="$W/sock9"
sed 's/^perception  *safety .*/& shadow_frames=100/' models/deploy.conf > "$W/deploy9.conf"
"$BUILD/score-aip" -L "$S9" -S "$W/store9" -K "$W/trust" -c "$W/deploy9.conf" > "$W/server9.log" 2>&1 &
S9PID=$!
r9() { SCOREAI_SOCKET="$S9" "$BUILD/scoreai" "$@" > "$W/out" 2>&1; echo $?; }
SCOREAI_SOCKET="$S9" "$BUILD/scoreai" wait > /dev/null
echo "-- scoreai pkg shadow"
r9 pkg install models/packages/perception-1.0.0 > /dev/null
r9 pkg register models/packages/perception-1.1.0 > /dev/null
r9 pkg verify perception 1.1.0 > /dev/null
rc=$(r9 pkg activate perception 1.1.0)
[ "$rc" = 3 ] && grep -q "^activate: SHADOW_PENDING (refused: 1.1.0 has not run in shadow beside 1.0.0; its rule asks for 100 frames)$" "$W/out" ||
    { cat "$W/out"; echo "FAILED ($rc): activation before a shadow run was not refused"; fail=1; }
rc=$(r9 pkg shadow perception 1.1.0)
[ "$rc" = 0 ] && grep -q "^shadow: OK, watching: perception 1.1.0 runs on copies of 1.0.0's requests and never answers$" "$W/out" ||
    { cat "$W/out"; echo "FAILED ($rc): the shadow did not start"; fail=1; }
for sp in 0 1 3 6 10 15 20 25 30 34; do
    for ob in 4 8 12 20 30 45 60 90 120 0; do
        SCOREAI_SOCKET="$S9" "$BUILD/scoreai" perceive "$ob" "$sp" > /dev/null 2>&1
    done
done
sleep 0.3
rc=$(r9 pkg shadow perception)
grep -q "^  compared 100 frames: [0-9]* agree ([0-9.]*%), [0-9]* differ; 0 dropped, 0 not finished, 0 queued$" "$W/out" &&
    grep -q "^  rows: 1.0.0's answer; columns: 1.1.0's$" "$W/out" ||
    { cat "$W/out"; echo "FAILED ($rc): the shadow report"; fail=1; }
rc=$(r9 pkg activate perception 1.1.0)
[ "$rc" = 0 ] || { cat "$W/out"; echo "FAILED ($rc): 1.1.0 was refused after 100 frames in shadow"; fail=1; }
r9 pkg shadow perception > /dev/null
grep -q "^shadow perception 1.1.0 beside 1.0.0, stopped$" "$W/out" ||
    { cat "$W/out"; echo "FAILED: the shadow did not stop at activation"; fail=1; }
rc=$(r9 pkg shadow perception 1.1.0)
[ "$rc" = 3 ] && grep -q "^shadow: INVALID_ARGUMENT (refused: perception 1.1.0 is the active version)$" "$W/out" ||
    { cat "$W/out"; echo "FAILED ($rc): the active version shadowed itself"; fail=1; }
kill $S9PID; wait $S9PID 2>/dev/null
# Someone running a demo by hand against a service started without -K or a
# deployment config, as a QNX bug report in Dec 2026 did: the service says
# it trusts no key, a refused verify says why, and the demos say what to set
# up instead of printing a cascade of failures (or uninitialised bytes).
ST="$W/sockT"
"$BUILD/score-aip" -L "$ST" -S "$W/storeT" -K "$W/notrust" > "$W/serverT.log" 2>&1 &
STPID=$!
SCOREAI_SOCKET="$ST" "$BUILD/scoreai" wait > /dev/null
echo "-- a service that trusts no key, and demos run against it by hand"
grep -q "trust: no public key in $W/notrust" "$W/serverT.log" \
    || { cat "$W/serverT.log"; echo "FAILED: the service did not say it trusts no key"; fail=1; }
SCOREAI_SOCKET="$ST" "$BUILD/scoreai" pkg install "$SCOREAI_PKGS/perception-1.0.0" > "$W/out" 2>&1
grep -q "^verify: SIGNATURE_INVALID (no trusted key in $W/notrust" "$W/out" \
    || { cat "$W/out"; echo "FAILED: a refused verify did not say the service trusts no key"; fail=1; }
SCOREAI_SOCKET="$ST" "$BUILD/demo_lifecycle" "$SCOREAI_PKGS" > "$W/out" 2>&1
grep -q "hint: this service trusts no key" "$W/out" && ! LC_ALL=C grep -q '[^[:print:][:space:]]' "$W/out" \
    || { cat -v "$W/out" | head -20; echo "FAILED: demo_lifecycle on a service that trusts no key: no hint, or garbage"; fail=1; }
SCOREAI_SOCKET="$ST" "$BUILD/demo_stress" > "$W/out" 2>&1; rc=$?
[ $rc -eq 2 ] && grep -q "perception is not installed in this service" "$W/out" \
    || { cat "$W/out"; echo "FAILED: demo_stress on an empty service did not say what to set up (exit $rc)"; fail=1; }
kill $STPID; wait $STPID 2>/dev/null
kill -0 $SRV 2>/dev/null || { echo "service died"; cat "$W/server.log"; fail=1; }
[ $fail -eq 0 ] && echo "e2e: PASS" || { echo "e2e: FAIL"; cat "$W/server.log" | tail -20; exit 1; }
