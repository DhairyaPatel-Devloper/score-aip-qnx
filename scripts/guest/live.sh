#!/bin/sh
# live.sh - runs ON THE QNX TARGET: install score-aip and start the live
# drive demo with its dashboard served on port 8080 (forwarded by QEMU to the
# host). Ctrl-C stops the demo; the service keeps running for `scoreai top`,
# `pidin -p score-aip` and friends.
#
# SPDX-License-Identifier: Apache-2.0
D=/data/scoreai
mkdir -p $D/store $D/trust /data/bin
cp /mnt/bin/* /data/bin/ && chmod 755 /data/bin/*
cp /mnt/trust/dev.pub $D/trust/
cp -R /mnt/packages $D/
cp /mnt/deploy.conf $D/
PATH=/data/bin:$PATH
export PATH
slay -f score-aip > /dev/null 2>&1
score-aip -S $D/store -K $D/trust -c $D/deploy.conf -D > /data/score-aip.log 2>&1 &
sleep 2
scoreai status
echo
echo "dashboard: http://localhost:8080 on the host (QEMU forwards it to this target)"
echo "terminal view refreshes at 2 Hz over the serial console; Ctrl-C to stop"
echo
demo_drive -P $D/packages -l -n 2 -H 8080 -R 2
