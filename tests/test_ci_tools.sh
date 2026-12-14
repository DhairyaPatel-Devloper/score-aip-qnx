#!/bin/sh
# scripts/ci_tools.sh: a package source we do not use must not fail CI.
#
# On 2026-12-13 a pull-request run failed before building anything:
# packages.microsoft.com, a source that comes with GitHub's runner image,
# answered 403, so `apt-get update` exited 100 although the Ubuntu lists
# had downloaded. The install would have worked. These cases run the
# script against a fake sudo and apt-get and check what it asks apt to do
# and how it ends.
#
# SPDX-License-Identifier: Apache-2.0
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir "$T/bin"

cat > "$T/bin/sudo" <<'EOF'
#!/bin/sh
exec "$@"
EOF
cat > "$T/bin/apt-get" <<'EOF'
#!/bin/sh
for a in "$@"; do
    case $a in
    update) echo update >> "$FAKE_LOG"; exit "${FAKE_UPDATE_RC:-0}" ;;
    install) echo install >> "$FAKE_LOG"; exit "${FAKE_INSTALL_RC:-0}" ;;
    esac
done
exit 2
EOF
chmod +x "$T/bin/sudo" "$T/bin/apt-get"

fail=0
# case NAME EXPECTED_RC EXPECTED_CALLS [VAR=value ...]
case_() {
    name=$1 want_rc=$2 want_calls=$3
    shift 3
    : > "$T/log"
    env PATH="$T/bin:$PATH" FAKE_LOG="$T/log" CI_TOOLS_SLEEP=0 "$@" \
        sh "$ROOT/scripts/ci_tools.sh" > "$T/out" 2>&1
    rc=$?
    calls=$(tr '\n' ' ' < "$T/log" | sed 's/ $//')
    if [ "$rc" -eq "$want_rc" ] && [ "$calls" = "$want_calls" ]; then
        echo "ok   $name"
    else
        echo "FAIL $name: exit $rc (want $want_rc), apt calls [$calls] (want [$want_calls])"
        sed 's/^/     | /' "$T/out"
        fail=1
    fi
}

case_ "already importable: apt is not touched" 0 "" CI_TOOLS_MODULE=os
case_ "normal day: one update, one install" 0 "update install" \
    CI_TOOLS_MODULE=no_such_module_ci_tools
case_ "a source is down: three updates, then the install decides" 0 \
    "update update update install" \
    CI_TOOLS_MODULE=no_such_module_ci_tools FAKE_UPDATE_RC=100
case_ "the package cannot be installed: fails, after a second try" 100 \
    "update install update install" \
    CI_TOOLS_MODULE=no_such_module_ci_tools FAKE_INSTALL_RC=100

# The failure says what could not be installed, for the job log.
grep -q "could not install python3-cryptography" "$T/out" || {
    echo "FAIL the final failure does not name the package"; fail=1; }

[ $fail -eq 0 ] && echo "test_ci_tools: all cases passed" || exit 1
