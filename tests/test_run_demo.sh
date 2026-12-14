#!/bin/sh
# test_run_demo.sh - scripts/run_demo.sh runs a demo against a service set
# up the way it needs (the repository's trust key, the deployment config,
# the packages it uses), with nothing else running and nothing left behind.
#
# SPDX-License-Identifier: Apache-2.0
set -u
cd "$(dirname "$0")/.."
BUILD=${BUILD:-build/linux}
export BUILD
fail=0
check() { if eval "$1"; then echo "  [PASS] $2"; else echo "  [FAIL] $2"; fail=1; fi; }
O=$(mktemp /tmp/aip-rundemo.XXXXXX)
for d in demo_lifecycle demo_stress; do
    sh scripts/run_demo.sh "$d" > "$O" 2>&1
    rc=$?
    check '[ $rc -eq 0 ] && grep -q "^$d: PASS" "$O"' "$d through run_demo.sh passes (exit $rc)"
    [ $rc -eq 0 ] || tail -n 15 "$O"
done
sh scripts/run_demo.sh demo_nonexistent > "$O" 2>&1
rc=$?
check '[ $rc -eq 2 ] && grep -q "no such demo" "$O"' "an unknown demo is refused with the list"
rm -f "$O"
[ $fail -eq 0 ] && echo "test_run_demo: PASS" || { echo "test_run_demo: FAIL"; exit 1; }
