#!/bin/sh
# live.sh - runs ON THE QNX TARGET: install score-aip and start the live
# drive demo with its dashboard served on port 8080 (QEMU forwards it to the
# host).
#
#   . /mnt/live.sh         demo in the background, this shell stays free for
#                          pidin -p score-aip, scoreai top, scoreai models ...
#   . /mnt/live.sh tty     terminal dashboard in the foreground (Ctrl-C stops)
#
# Source it (.), do not run it with sh: it puts /data/bin on PATH and the
# payload's libraries on LD_LIBRARY_PATH, and only a sourced script leaves
# them in this shell for the scoreai commands it suggests. Sourcing it again
# restarts the drive at 0 s.
#
# The payload is read from /mnt (the QEMU disk), or from TWINLANE_SRC when
# scripts/qnx_install.sh copied it to a board over ssh.
#
# SPDX-License-Identifier: Apache-2.0
D=/data/scoreai
S=${TWINLANE_SRC:-/mnt}
export S
# Stop a demo and service started before, then clear what an earlier run left
# (scripts/qnx_run.sh all, or this script run before): /data survives reboots,
# old packages in the store make the drive's signed upgrade fail with
# IDENTITY_CONFLICT, and on this 60 MB qnx6 partition copying over the old
# package copies runs out of space, since qnx6 reuses freed blocks only after
# its next snapshot. So remove them first, and sync.
slay -f demo_drive > /dev/null 2>&1
slay -f score-aip > /dev/null 2>&1
rm -rf $D/store $D/packages
sync
mkdir -p $D/store $D/trust /data/bin
cp $S/bin/* /data/bin/ && chmod 755 /data/bin/*
cp $S/trust/*.pub $D/trust/       # dev.pub, and xl.pub for the timing-admission demo
cp -R $S/packages $D/
cp $S/deploy.conf $D/
PATH=/data/bin:$PATH
export PATH
. $S/libs.sh
score-aip -W -Q cpu=1 -S $D/store -K $D/trust -c $D/deploy.conf -D > /data/score-aip.log 2>&1 &
sleep 2
scoreai status
echo
echo "dashboard: port 8080 of this target (QEMU forwards it to http://localhost:8080 on the host)"
if [ "${1:-}" = tty ]; then
    echo "terminal view refreshes at 2 Hz over the serial console; Ctrl-C to stop"
    demo_drive -P $D/packages -l -n 2 -H 8080 -R 2 -S 1.1.0
else
    demo_drive -P $D/packages -l -n 2 -H 8080 -q -K 38 -S 1.1.0 > /data/demo_drive.log 2>&1 &
    echo "demo_drive runs in the background (log: /data/demo_drive.log); it crashes the service"
    echo "once, 38 s in, to show recovery. Try:"
    echo "  cat /dev/score/status   live state as a plain file (models, latency, packages)"
    echo "  pidin -p score-aip      threads, priorities and policies"
    echo "  scoreai crash           SIGKILL the service: watch the dashboard say it is back"
    echo "  scoreai top             per-model latency, timeouts, partial results"
    echo "  scoreai pkg list        package states, last-known-good"
    echo "  slay demo_drive         stop the demo"
fi
