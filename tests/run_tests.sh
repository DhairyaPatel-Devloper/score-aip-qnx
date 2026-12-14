#!/bin/sh
# Linux test suite: unit tests, schema conformance, end-to-end demos.
# SPDX-License-Identifier: Apache-2.0
set -eu
cd "$(dirname "$0")/.."
BUILD=${BUILD:-build/linux}
FX=$(mktemp -d /tmp/aip-fx.XXXXXX)
trap 'rm -rf "$FX"' EXIT
fail=0
run() { echo "== $*"; "$@" || { echo "FAILED: $*"; fail=1; }; }

python3 tests/make_fixtures.py "$FX" models/src/perception-1.0.0/perception.aipw \
    models/src/planner-1.0.0/planner.aipl models/src/planner-1.1.0/planner.aipl >/dev/null
run "$BUILD/test_pkg" "$FX"
run "$BUILD/test_core" models/src/planner-1.0.0/planner.aipl "$FX"
run env SCOREAI_ORT_LIB="$PWD/$BUILD/libfakeort.so" FAKE_ORT_LOG="$FX/fakeort.log" \
    "$BUILD/test_backends" models/src/perception-1.0.0/perception.aipw \
    models/src/planner-1.0.0/planner.aipl tests/golden
run "$BUILD/test_nocode" "$PWD/$BUILD/libfakeort.so"    # -X: no new code after start-up
run "$BUILD/test_demo_verdict"                             # the demos' verdict on deadline misses
run python3 tests/test_manifest_schema.py
run python3 tests/test_aipkg_monitor.py "$FX"
run python3 tests/test_kernel_trace.py
run env BUILD="$BUILD" tools/check_version.sh
run python3 tools/check_links.py
run python3 tools/video_numbers.py --check docs/VIDEO_SCRIPT.md
run python3 tests/test_video_numbers.py
run python3 tests/test_compare_results.py
run python3 tests/test_check_codelab.py          # the codelab checker's loose and optional lines
run sh tests/test_qnx_results.sh
run env BUILD="$BUILD" sh tests/test_run_demo.sh
run sh tests/test_ci_tools.sh
run env BUILD="$BUILD" tests/e2e_linux.sh
run env BUILD="$BUILD" tests/e2e_onnx.sh
[ $fail -eq 0 ] && echo "ALL TESTS PASSED" || { echo "SOME TESTS FAILED"; exit 1; }
