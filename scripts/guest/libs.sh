# libs.sh - sourced ON THE QNX TARGET by run_all.sh and live.sh.
# score-aip links libslog2 and libsecpol, the demos libsocket. A trimmed
# image may lack one of them, so the payload carries the SDP's copies in
# $S/lib (S: the payload, /mnt by default); each is used only if the image
# has no library of that name.
#
# SPDX-License-Identifier: Apache-2.0
for l in ${S:-/mnt}/lib/*; do
    [ -f "$l" ] || continue
    n=${l##*/}
    found=
    for d in /proc/boot /lib /usr/lib /system/lib /lib/dll /usr/lib/dll; do
        [ -e "$d/$n" ] && { found=$d; break; }
    done
    if [ -z "$found" ]; then
        mkdir -p /data/lib && cp "$l" /data/lib/ && echo "libs: using the payload's $n (not in the image)"
    fi
done
if [ -d /data/lib ]; then
    LD_LIBRARY_PATH=/data/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
    export LD_LIBRARY_PATH
fi
