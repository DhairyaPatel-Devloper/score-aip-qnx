#!/bin/bash
# qnx_install.sh - install Twinlane on a QNX OS 8.0 computer over ssh and
# start the live drive there
#
# SPDX-License-Identifier: Apache-2.0
#
#   scripts/qnx_install.sh root@192.168.1.50              an x86_64 target
#   ARCH=aarch64le scripts/qnx_install.sh root@qnxpi      a Raspberry Pi 4 or 5
#
# Builds with qcc for ARCH (QNX SDP 8.0 on this computer), copies the
# binaries, the signed model packages, the trust key and the deployment
# rules to /tmp/twinlane on the target, runs scripts/guest/live.sh there
# (the same script the QEMU demo runs), and prints the dashboard's address,
# http://<target>:8080. The target needs ssh (sshd) and a writable /data.
# ./twinlane install HOST does the same.
set -eu
cd "$(dirname "$0")/.."
HOST=${1:-}
if [ -z "$HOST" ]; then
    awk 'NR >= 3 && /^set -eu$/ { exit } NR >= 3' "$0"; exit 2
fi
export ARCH="${ARCH:-x86_64}"
scripts/qnx_run.sh build
STAGE=$(mktemp -d /tmp/twinlane-stage.XXXXXX)
trap 'rm -rf "$STAGE"' EXIT
scripts/qnx_run.sh stage "$STAGE"
printf '\033[1m==> %s\033[0m\n' "copying to $HOST:/tmp/twinlane"
ssh "$HOST" 'rm -rf /tmp/twinlane && mkdir -p /tmp/twinlane'
scp -q -r "$STAGE"/. "$HOST:/tmp/twinlane/"
printf '\033[1m==> %s\033[0m\n' "starting the service and the drive on $HOST"
ssh "$HOST" 'TWINLANE_SRC=/tmp/twinlane sh /tmp/twinlane/live.sh'
addr=${HOST#*@}
printf '\033[1m==> %s\033[0m\n' "Twinlane runs on $HOST. Dashboard: http://$addr:8080"
