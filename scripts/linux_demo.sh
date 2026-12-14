#!/bin/sh
# linux_demo.sh - build score-aip on Linux and run the live drive demo.
#
# SPDX-License-Identifier: Apache-2.0
#
#   scripts/linux_demo.sh            terminal dashboard, 42 s scenario
#   scripts/linux_demo.sh web        browser dashboard at http://localhost:8080 (loops)
#
# The Linux build is the development and CI build: same core, same models,
# same packages, but no message-driven priority inheritance and no
# SCHED_SPORADIC budget (see docs/ARCHITECTURE.md). The QNX run is
# scripts/qnx_run.sh.
set -e
cd "$(dirname "$0")/.."
make -s
W=$(mktemp -d /tmp/score-aip-demo.XXXXXX)
mkdir -p "$W/trust"
cp models/trust/dev.pub "$W/trust/"
export SCOREAI_SOCKET="$W/sock"
build/linux/score-aip -W -L "$SCOREAI_SOCKET" -S "$W/store" -K "$W/trust" -c models/deploy.conf \
    > "$W/service.log" 2>&1 &
SRV=$!
BB="/dev/shm/scoreai-bb$(printf %s "$SCOREAI_SOCKET" | tr '/.' '__')"   # its black box
# (set -e holds inside the trap too: a step that may fail must not end it early)
trap 'kill $SRV 2>/dev/null || true; wait $SRV 2>/dev/null || true; rm -f "$BB"; rm -rf "$W"' EXIT INT TERM
build/linux/scoreai wait > /dev/null || { cat "$W/service.log"; exit 1; }
if [ "${1:-}" = web ]; then
    echo "open http://localhost:8080 (Ctrl-C to stop); in another shell, try a crash:"
    echo "  SCOREAI_SOCKET=$SCOREAI_SOCKET build/linux/scoreai crash"
    build/linux/demo_drive -P models/packages -l -n 2 -q -H 8080 -S 1.1.0
else
    build/linux/demo_drive -P models/packages -t 42 -n 2 -K 38 -S 1.1.0   # crash test at 38 s; 1.1.0 in shadow
fi
