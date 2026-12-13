#!/bin/sh
# How fast does the -W supervisor bring the service back after a crash?
#
#   tools/measure_restart.sh [-n crashes] [-u seconds_up] [service_build_dir]
#
# Starts a supervised service on a private socket, then n times (default
# 4): lets it run seconds_up (default 0), kills it with SIGKILL (scoreai
# crash) and times how long until it answers again (scoreai wait, which asks
# every 5 ms). Prints each time, the median and the maximum, or "down" if the
# supervisor gave up. From 0.6.6 the fifth restart within 10 s, and each one
# after it, waits 500 ms (a crash storm): the summary counts those pauses,
# so keep n at 4, or crashes 2.5 s apart, to time restarts alone. The measuring client is always this checkout's
# build/linux/scoreai, so an older service is measured with the same
# instrument: tools/measure_restart.sh -u 1.5 ../old/build/linux
# SPDX-License-Identifier: Apache-2.0
set -u
cd "$(dirname "$0")/.."
N=4 UP=0
while getopts n:u: o; do
    case $o in n) N=$OPTARG ;; u) UP=$OPTARG ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
SVC=${1:-build/linux}
CLI=$PWD/build/linux/scoreai
W=$(mktemp -d /tmp/aip-restart.XXXXXX)
mkdir -p "$W/trust"; cp models/trust/dev.pub "$W/trust/"
export SCOREAI_SOCKET="$W/sock" SCOREAI_POSTMORTEM_DIR="$W"
"$SVC/score-aip" -W -L "$SCOREAI_SOCKET" -S "$W/store" -K "$W/trust" -c models/deploy.conf \
    > "$W/log" 2>&1 &
SUP=$!
bb="/dev/shm/scoreai-bb$(printf %s "$W/sock" | tr '/.' '__')"
trap 'kill $SUP 2>/dev/null; wait $SUP 2>/dev/null; rm -f "$bb"; rm -rf "$W"' EXIT
"$CLI" wait > /dev/null || { echo "measure_restart: the service did not start"; exit 1; }
ver=$("$CLI" version | sed -n 's/^service score-aip //p')
all="" ok=0 i=0
while [ $i -lt "$N" ]; do
    [ "$UP" != 0 ] && sleep "$UP"
    "$CLI" crash > /dev/null || break
    t=$("$CLI" wait -t 3 2>/dev/null | sed -n 's/.* after \([0-9.]*\) ms$/\1/p')
    i=$((i + 1))
    if [ -z "$t" ]; then all="$all down"; break; fi
    all="$all $t"; ok=$((ok + 1))
done
times=$(printf '%s\n' $all | grep -v down | sort -n)
med=$(printf '%s\n' $times | sed -n "$(( (ok + 1) / 2 ))p")
max=$(printf '%s\n' $times | tail -n 1)
gave_up="" paused=""
grep -q "giving up" "$W/log" && gave_up="; the supervisor gave up: $(grep -o 'the service failed .*' "$W/log" | head -n 1)"
n500=$(grep -c "restarts in .* s; next start in 500 ms" "$W/log")
[ "$n500" -gt 0 ] && paused="; $n500 restarts held 500 ms as a crash storm"
echo "score-aip $ver, crashed after ${UP} s up, $i times: back ${ok} times, median ${med:-?} ms, max ${max:-?} ms (each:$all)$gave_up$paused"
