#!/bin/sh
# run_demo.sh - run one demo by hand against a service set up the way it
# needs, on Linux
#
# SPDX-License-Identifier: Apache-2.0
#
#   scripts/run_demo.sh demo_lifecycle        (or demo_stress, demo_deadline, ...)
#   sudo scripts/run_demo.sh demo_secpol      (switches groups: root on Linux)
#
# A demo talks to a running score-aip. Started with no options, the service
# trusts no key (every package is refused at verify), has no deployment
# rules and no packages, so most demos fail in ways that say little. This
# starts a private service the way tests/e2e_linux.sh does: the repository's
# trust key (models/trust), models/deploy.conf, a fresh store, perception and
# planner 1.0.0 installed (demo_lifecycle installs its own), its own socket.
# The demo runs against it; then the service stops and nothing is left. The
# demo's arguments follow its name. On QNX the run does all of this
# (scripts/qnx_run.sh).
set -u
cd "$(dirname "$0")/.."
BUILD=${BUILD:-build/linux}
d=${1:-}
if [ -z "$d" ] || [ ! -x "$BUILD/$d" ] || [ "${d#demo_}" = "$d" ]; then
    echo "run_demo: no such demo '${d}'; built ones: $(cd "$BUILD" 2>/dev/null && ls -d demo_* 2>/dev/null | tr '\n' ' ')" >&2
    [ -x "$BUILD/score-aip" ] || echo "run_demo: nothing built in $BUILD yet: run make" >&2
    exit 2
fi
shift
if [ "$d" = demo_secpol ] && [ "$(id -u)" != 0 ]; then
    echo "run_demo: demo_secpol switches user and group, which needs root on Linux: sudo $0 demo_secpol" >&2
    exit 2
fi

W=$(mktemp -d /tmp/aip-demo.XXXXXX)
mkdir -p "$W/trust" && cp models/trust/dev.pub "$W/trust/"
export SCOREAI_SOCKET="$W/sock" SCOREAI_PKGS="$PWD/models/packages" SCOREAI_POSTMORTEM_DIR="$W"
SRV=""
cleanup() {
    [ -n "$SRV" ] && { kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null; }
    rm -f "/dev/shm/scoreai-bb$(printf %s "$W" | tr '/.' '__')_"*
    rm -rf "$W"
}
trap cleanup EXIT
trap 'exit 130' INT TERM
up() {      # wait until the service just started answers
    if ! "$BUILD/scoreai" wait > "$W/wait.txt" 2>&1; then
        cat "$W/wait.txt" "$W/server.log" >&2
        echo "run_demo: the service did not come up" >&2
        exit 1
    fi
}
"$BUILD/score-aip" -W -L "$SCOREAI_SOCKET" -S "$W/store" -K "$W/trust" -c models/deploy.conf -D \
    > "$W/server.log" 2>&1 &
SRV=$!
up
if [ "$d" != demo_lifecycle ]; then
    for p in perception-1.0.0 planner-1.0.0; do
        if ! "$BUILD/scoreai" pkg install "$SCOREAI_PKGS/$p" > "$W/install.txt" 2>&1; then
            cat "$W/install.txt" >&2
            echo "run_demo: could not install $p" >&2
            exit 1
        fi
    done
fi
if [ "$d" = demo_secpol ]; then
    # the same store under per-operation group rules, as in tests/e2e_linux.sh:
    # group 2000 may load and invoke, group 3000 may install and administer
    kill "$SRV"; wait "$SRV" 2>/dev/null
    SECPOL_scoreai_load_GID=2000 SECPOL_scoreai_invoke_GID=2000 SECPOL_scoreai_lifecycle_GID=3000 \
    SECPOL_scoreai_admin_GID=3000 "$BUILD/score-aip" -L "$SCOREAI_SOCKET" -S "$W/store" -K "$W/trust" \
        -c models/deploy.conf >> "$W/server.log" 2>&1 &
    SRV=$!
    up
    chmod 777 "$W"                           # its clients run as other users
fi
[ "$d" = demo_lifecycle ] && [ $# -eq 0 ] && set -- "$SCOREAI_PKGS"
echo "run_demo: $d against a private score-aip (trust: models/trust, rules: models/deploy.conf)"
"$BUILD/$d" "$@"
rc=$?
exit $rc
