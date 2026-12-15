#!/bin/sh
# Render the 3D shots the film needs, in the order it needs them. Re-running resumes: finished frames are
# kept. The opening shots render at 1920x1080 (about a minute a frame on two CPU cores), the close at 720p. Blender's memory grows a little with every frame here, so a watchdog stops a run before the machine
# runs out, and each shot is re-run until all its frames exist.
cd "$(dirname "$0")"
P=".venv-bpy/bin/python -I street.py --fog 0"
( while :; do
    for pid in $(pgrep -f "street.py --fog 0"); do
      rss=$(awk '/VmRSS/{print $2}' /proc/$pid/status 2>/dev/null)
      [ -n "$rss" ] && [ "$rss" -gt 5400000 ] && { echo "watchdog: stopping $pid at $rss kB"; kill -TERM $pid; }
    done; sleep 10
  done ) &
WD=$!
count() { ls frames/$1/[0-9]*.jpg 2>/dev/null | wc -l; }
shot() {  # name, frames wanted, flags
  tries=0
  while [ "$(count $1)" -lt "$2" ] && [ $tries -lt 8 ]; do
    tries=$((tries+1)); $P --shot $1 $3 2>&1 | grep -E "DONE|Traceback|Error" | grep -v CUEW
  done; echo "$1: $(count $1) of $2"
}
shot h3 1 "--res 1920x1080 --spp 40"                  # the frozen moment, the still everything is measured on
shot lead 45 "--res 1920x1080 --spp 8"                # the wide shot that slows to the freeze
shot c1 126 "--res 1280x720 --spp 8 --frames 25:151"  # the close (720p, upscaled: saves an hour): the car brakes and stops
shot h1 58 "--res 1920x1080 --spp 8"                  # the opening track beside the car
kill $WD; echo ALL3D
