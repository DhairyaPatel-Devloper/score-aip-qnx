#!/bin/bash
# install.sh — One-command build and test for score-aip-qnx
#
# Usage:
#   ./scripts/install.sh              # build + QEMU test
#   ./scripts/install.sh build        # build only
#   ./scripts/install.sh test         # QEMU test only
#   ./scripts/install.sh all          # build + all demos in QEMU
#
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
cd "$PROJECT_DIR"

RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[1;33m'; NC='\033[0m'
ok()   { printf "${GREEN}✓${NC} %s\n" "$1"; }
fail() { printf "${RED}✗${NC} %s\n" "$1"; }
info() { printf "${YELLOW}→${NC} %s\n" "$1"; }

# Check QNX SDP
check_sdk() {
    if [ -z "${QNX_TARGET:-}" ]; then
        if [ -f /root/qnx800/qnxsdp-env.sh ]; then
            source /root/qnx800/qnxsdp-env.sh
            ok "QNX SDP 8.0 loaded from /root/qnx800"
        elif [ -f "$HOME/qnx800/qnxsdp-env.sh" ]; then
            source "$HOME/qnx800/qnxsdp-env.sh"
            ok "QNX SDP 8.0 loaded from ~/qnx800"
        else
            fail "QNX SDP 8.0 not found. Set QNX_TARGET or source qnxsdp-env.sh"
            exit 1
        fi
    else
        ok "QNX SDP already loaded (QNX_TARGET=$QNX_TARGET)"
    fi
}

do_build() {
    info "Building for x86_64..."
    make clean >/dev/null 2>&1 || true
    if make ARCH=x86_64 2>&1 | tail -1 | grep -q "Error"; then
        fail "Build failed"
        make ARCH=x86_64
        exit 1
    fi
    ok "Built: score-aip, libscoreai.a, 5 demos"

    info "Cross-compiling for aarch64le..."
    if make ARCH=aarch64le 2>&1 | tail -1 | grep -q "Error"; then
        fail "aarch64le build failed (non-fatal)"
    else
        ok "Cross-compiled for aarch64le"
    fi
}

do_test() {
    local demos="${1:-demo_deadline demo_fuzz demo_shm}"
    info "Running QEMU test: $demos"

    if [ ! -f scripts/qemu_test.sh ]; then
        fail "scripts/qemu_test.sh not found"
        exit 1
    fi

    if ! command -v qemu-system-x86_64 &>/dev/null; then
        fail "qemu-system-x86_64 not found"
        info "Install: apt-get install qemu-system-x86"
        exit 1
    fi

    DEMO_WAIT=25 scripts/qemu_test.sh $demos
    ok "QEMU test complete"
}

do_status() {
    echo ""
    info "=== score-aip-qnx status ==="
    echo "  Files:    $(find . -name '*.c' -o -name '*.h' | grep -v build | wc -l) source files"
    echo "  Lines:    $(find . -name '*.c' -o -name '*.h' | grep -v build | xargs wc -l | tail -1 | awk '{print $1}') lines of C"
    echo "  Binaries: $(ls build/x86_64/score-aip build/x86_64/demo_* 2>/dev/null | wc -l) executables"
    echo "  Backend:  stub (default), onnxruntime (with ORT installed)"
    echo ""
    echo "  Usage:"
    echo "    score-aip -b stub -v        # start with stub backend"
    echo "    score-aip -b onnxruntime -v  # start with ONNX Runtime"
    echo "    score-aip -s -v             # strict security mode"
    echo "    score-aip -V                # print version"
    echo ""
}

case "${1:-all}" in
    build)   check_sdk; do_build; do_status ;;
    test)    do_test "${2:-}" ;;
    status)  do_status ;;
    all|*)   check_sdk; do_build; do_status; do_test ;;
esac
