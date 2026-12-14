#!/bin/sh
# run_all.sh - runs ON THE QNX TARGET (from the payload disk mounted at /mnt).
# Installs score-aip, runs every demo and the benchmark, writes all output to
# /mnt/results, then unmounts so the host can copy the results out.
#
# SPDX-License-Identifier: Apache-2.0
R=/mnt/results
D=/data/scoreai
# the QEMU image keeps /data between boots: start every run from an empty
# package store, or a rerun (qnx_run.sh test) finds the last run's packages.
# /data is 60 MB of qnx6, which reuses freed blocks only after its next
# snapshot: sync commits one, so the old copies' space (perception-xl alone
# is 33 MB) is free before the first install, not some seconds later.
rm -rf $D/store
sync
mkdir -p $R $D/store $D/trust /data/bin
cp /mnt/bin/* /data/bin/ && chmod 755 /data/bin/*
cp /mnt/trust/*.pub $D/trust/
cp -R /mnt/packages $D/
cp /mnt/deploy.conf $D/
PATH=/data/bin:$PATH
export PATH
. /mnt/libs.sh > $R/libs.txt 2>&1
: > $R/summary.txt

{ echo "commit: $(cat /mnt/commit.txt 2>/dev/null)"; echo "qemu accel: $(cat /mnt/accel.txt 2>/dev/null)"; uname -a; date; } > $R/target.txt
pidin info >> $R/target.txt 2>&1

# -W: a supervisor restarts the service if it dies (demo_restart and the
# drive scenario kill it on purpose near the end)
# -Q cpu=1: the QM (LLM) workers stay on CPU 1 (a ThreadCtl runmask), so CPU 0
# belongs to the safety path whatever the LLM is asked to do
# SCOREAI_START_MS: the supervisor kills a service that has not come up in
# this long; QEMU without KVM starts far slower than hardware (default 10 s)
SCOREAI_START_MS=60000 score-aip -W -Q cpu=1 -S $D/store -K $D/trust -c $D/deploy.conf -D -v > $R/service.log 2>&1 &
# wait for the resource manager to answer on /dev/score/aip (not a fixed sleep);
# wait.txt records how long its start-up took under this QEMU
scoreai wait -t 15 > $R/wait.txt 2>&1

run() {
    name=$1; shift
    echo "== $name: $*"
    "$@" > $R/$name.txt 2>&1
    rc=$?
    tail -n 2 $R/$name.txt
    echo "$name rc=$rc" >> $R/summary.txt
}

run status        scoreai status
run lifecycle     demo_lifecycle $D/packages
# the signed perception package every demo after this one loads (demo_lifecycle
# works on the planner alone; scripts/run_demo.sh installs the same before a demo)
run install       scoreai pkg install $D/packages/perception-1.0.0
# timing admission: perception 1.0.0 was measured when it was installed; a
# 4.3-million-parameter network must be refused against the same 2 ms budget
if [ -d /mnt/xl/perception-xl-1.0.0 ]; then
    run admission sh -c 'scoreai pkg install /mnt/xl/perception-xl-1.0.0; echo "install rc=$? (3: refused)"; scoreai pkg list; grep "^admission" /dev/score/status'
fi
run deadline      demo_deadline
run priority      demo_priority
run shm           demo_shm
run stress        demo_stress
run fuzz          demo_fuzz 1500

# Thread priorities and policies while the mixed benchmark runs: the service
# threads serving the priority-30 perception client run at 30 (inherited),
# the QM workers under SCHED_SPORADIC.
( sleep 4; for i in 1 2 3 4 5; do echo "--- snapshot $i"; pidin -p score-aip; sleep 1; done ) \
    > $R/pidin_threads.txt 2>&1 &
# The kernel's own record of 2 s mid-benchmark: thread states, messages,
# processes, and score-aip's user events (request from pid/tid, job start and
# done, unblock pulses). -n 0 logs for the whole -s 2 window; -F1 -F2 drop
# kernel-call and interrupt events to keep it small. `scoreai status` inside
# the window emits the identity event tools/kernel_trace.py keys on.
if command -v tracelogger >/dev/null 2>&1; then
    ( sleep 6; tracelogger -n 0 -s 2 -F1 -F2 -f $R/score-aip.kev > $R/tracelogger.txt 2>&1 ) &
    ( sleep 7; scoreai status > /dev/null 2>&1 ) &
fi
run mixed         demo_mixed -t 15 -r 50 -d 10 -n 2 -T qnx-qemu
if [ -s $R/score-aip.kev ] && command -v traceprinter >/dev/null 2>&1; then
    traceprinter -f $R/score-aip.kev > $R/kernel_trace.txt 2> $R/traceprinter.err
fi
run mixed_idle    demo_mixed -t 10 -r 50 -d 10 -n 0 -T qnx-qemu-no-planner
# The LLM's CPU share alone, then with a priority-5 hog on every CPU: under
# SCHED_SPORADIC it should get about its budget (20 ms per 100 ms) in phase 2.
run budget        demo_budget -t 5 -T qnx-qemu
# the live state as a file mid-drive, before the crash test at 38 s restarts the service
( sleep 30; cat /dev/score/status > $R/status_live.txt 2>&1 ) &
run drive         demo_drive -P $D/packages -t 42 -n 2 -q -j -K 38 -S 1.1.0 -T qnx-qemu   # 1.1.0 in shadow
run status_after  scoreai status
run models        scoreai models
run status_file   cat /dev/score/status            # the resource manager's text view
run blackbox_live scoreai blackbox                 # the flight recorder, read from shared memory
if command -v slog2info >/dev/null 2>&1; then
    run slog2     slog2info -b score-aip            # the service's own log in slogger2
fi

# Access control on the real libsecpol path: a second instance whose
# environment holds group rules (secpol's documented no-policy fallback).
SECPOL_scoreai_load_GID=2000 SECPOL_scoreai_invoke_GID=2000 \
SECPOL_scoreai_lifecycle_GID=3000 SECPOL_scoreai_admin_GID=3000 \
    score-aip -p /dev/score/aip2 -S $D/store -K $D/trust -c $D/deploy.conf > $R/service2.log 2>&1 &
scoreai -p /dev/score/aip2 wait -t 15 >> $R/wait.txt 2>&1
SCOREAI_DEVICE=/dev/score/aip2
export SCOREAI_DEVICE
run secpol        demo_secpol
unset SCOREAI_DEVICE

# No new code after start-up (-X): a third instance also denies and locks
# prot_exec and prot_write_and_exec once it is up, so it can neither load a
# library nor make memory executable. It must still answer both models; its
# status file shows the "code:" line and 32 abilities locked. Kept apart from
# the main service, so a surprise here cannot spoil the other results.
score-aip -X -p /dev/score/aip3 -S $D/store -K $D/trust -c $D/deploy.conf > $R/service3.log 2>&1 &
scoreai -p /dev/score/aip3 wait -t 15 >> $R/wait.txt 2>&1
run nocode        sh -c "scoreai -p /dev/score/aip3 perceive 25 20 &&
                         scoreai -p /dev/score/aip3 plan -d 300 'SCENE pedestrian 18m ego 42kmh wet' &&
                         cat /dev/score/aip3.status && cat $R/service3.log"

# One thread: a 50 Hz safety loop plus LLM answers arriving as pulses
# (scoreai_invoke_async, secure events registered with MsgRegisterEvent).
run async         demo_async -t 6 -T qnx-qemu

# The safety lane is an ability the kernel keeps per process
# (procmgr_ability_create + ConnectClientInfoAble): a child that drops
# scoreai/safety is refused the safety model and keeps the QM planner.
run safety_gate   demo_safety_gate -T qnx-qemu

# Last, because it restarts the service and so resets its statistics:
# SIGKILL the service mid-use; the supervisor restarts it and the client
# library reconnects and restores its session by itself.
run restart       demo_restart -T qnx-qemu
run status_restarted scoreai status                # "Last crash": the new instance read the black box
# kill it once more between two ticks of a 50 Hz loop: a _PULSE_CODE_COIDDEATH
# pulse tells the loop at once (a channel with _NTO_CHF_COID_DISCONNECT)
run death         demo_death -T qnx-qemu
run odd           demo_odd -P $D/packages      # operating-domain monitor; 1.1.0 installed, rolled back
cp /tmp/scoreai-postmortem-*.txt $R/ 2>/dev/null  # the post-mortem it wrote

grep -h "^RESULT" $R/*.txt > $R/results.txt 2>/dev/null
slay -f score-aip > /dev/null 2>&1
sleep 1
cd /
umount /mnt
echo "===ALL_DONE==="
