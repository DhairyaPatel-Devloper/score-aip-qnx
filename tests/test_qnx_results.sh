#!/bin/sh
# test_qnx_results.sh - the QNX run's host-side steps, without QNX
#
# SPDX-License-Identifier: Apache-2.0
#
# `scripts/qnx_run.sh results DIR` redoes what the run does on the host once
# the guest is done: check the drive trace, put QNX next to the Linux
# reference, and fill the video storyboard with that run's numbers. Here DIR
# is a copy of the Linux reference, which has every file a QNX run writes.
set -u
cd "$(dirname "$0")/.."
T=$(mktemp -d /tmp/aip-qnxres.XXXXXX)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/results"
cp -r results/linux-20261213 "$T/results/qnx-copy"
D="$T/results/qnx-copy"
fail=0
check() { if eval "$1"; then echo "  [PASS] $2"; else echo "  [FAIL] $2"; fail=1; fi; }
bash scripts/qnx_run.sh results "$D" > "$T/out.txt" 2>&1
rc=$?
check '[ $rc -eq 0 ]' "results exits 0 (exit $rc)"
check '[ -s "$D/check_drive.txt" ]' "the drive trace is checked (check_drive.txt)"
check 'grep -q "^| " "$D/compare.md"' "QNX is put next to the Linux reference (compare.md)"
check 'grep -q "qnx-copy" "$D/VIDEO_SCRIPT.md" && grep -q "^## " "$D/VIDEO_SCRIPT.md"' \
      "the storyboard is filled from this folder (VIDEO_SCRIPT.md)"
check 'grep -q "VIDEO_SCRIPT.md" "$T/out.txt"' "the run says where the storyboard is"
bash scripts/qnx_run.sh results "$T/nothing-here" > "$T/out2.txt" 2>&1
rc=$?
check '[ $rc -ne 0 ] && grep -q "no results folder" "$T/out2.txt"' "a folder that does not exist is refused"
[ $fail -eq 0 ] && echo "test_qnx_results: PASS" || { echo "test_qnx_results: FAIL"; sed 's/^/    /' "$T/out.txt" | tail -20; exit 1; }
