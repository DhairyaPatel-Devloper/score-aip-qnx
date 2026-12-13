#!/bin/sh
# Install the one package CI needs, python3-cryptography (tools/aipkg.py
# signs and verifies packages with it), without letting an apt source we
# do not use fail the job.
#
# GitHub's ubuntu-24.04 image comes with third-party apt sources. When one
# of them is down (packages.microsoft.com answered 403 on 2026-12-13),
# `apt-get update` exits 100 although the Ubuntu lists downloaded, and a
# plain `apt-get update && apt-get install` stops there. So:
#   1. nothing to do if the module is already importable;
#   2. apt-get update, three tries, and carry on if it still fails;
#   3. install; if that fails, update and install once more.
# Only a package that cannot be installed fails the step.
#
# CI_TOOLS_MODULE and CI_TOOLS_SLEEP are for tests/test_ci_tools.sh.
#
# SPDX-License-Identifier: Apache-2.0
set -u
PKG=python3-cryptography
MOD=${CI_TOOLS_MODULE:-cryptography}
SLEEP=${CI_TOOLS_SLEEP:-5}

warn() { echo "::warning::ci_tools: $*"; }

update_lists() {
    for try in 1 2 3; do
        sudo apt-get update -q && return 0
        [ "$try" -lt 3 ] && sleep "$SLEEP"
    done
    return 1
}

install_pkg() { sudo apt-get install -y -q "$PKG"; }

if python3 -c "import $MOD" 2>/dev/null; then
    echo "ci_tools: $PKG already present"
    exit 0
fi
update_lists || warn "apt-get update failed 3 times (a package source is down);" \
    "installing from the lists it did fetch"
install_pkg && exit 0
warn "installing $PKG failed; updating and trying once more"
update_lists || true
install_pkg && exit 0
rc=$?
echo "::error::ci_tools: could not install $PKG (apt-get exit $rc)"
exit $rc
