#!/bin/sh
# Is the release version consistent everywhere it shows up?
#   - include/scoreai_version.h holds a SemVer version, and its numbers agree
#   - docs/CHANGELOG.md has a section for it (or [Unreleased] for a pre-release)
#   - the built service and CLI print it
#   - on a tag build (GITHUB_REF_TYPE=tag), the tag is v<version>
# SPDX-License-Identifier: Apache-2.0
set -eu
cd "$(dirname "$0")/.."
BUILD=${BUILD:-build/linux}
H=include/scoreai_version.h
V=$(sed -n 's/^#define SCOREAI_VERSION_STRING "\(.*\)"/\1/p' $H)
MA=$(sed -n 's/^#define SCOREAI_VERSION_MAJOR \([0-9]*\)/\1/p' $H)
MI=$(sed -n 's/^#define SCOREAI_VERSION_MINOR \([0-9]*\)/\1/p' $H)
PA=$(sed -n 's/^#define SCOREAI_VERSION_PATCH \([0-9]*\)/\1/p' $H)
fail=0
no() { echo "check_version: $*"; fail=1; }
echo "$V" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$' || no "'$V' is not a SemVer version"
case "$V" in "$MA.$MI.$PA"|"$MA.$MI.$PA"-*) ;; *) no "string $V does not match $MA.$MI.$PA" ;; esac
case "$V" in
    *-*) grep -q '^## \[Unreleased\]' docs/CHANGELOG.md || no "pre-release $V needs an [Unreleased] section" ;;
    *)   grep -q "^## \[$V\] - [0-9]\{4\}-[0-9]\{2\}-[0-9]\{2\}" docs/CHANGELOG.md \
             || no "docs/CHANGELOG.md has no '## [$V] - YYYY-MM-DD' section" ;;
esac
if [ -x "$BUILD/score-aip" ]; then
    "$BUILD/score-aip" -V | grep -q "^score-aip $V " || no "score-aip -V says: $("$BUILD/score-aip" -V)"
    "$BUILD/scoreai" version | grep -q "^scoreai $V " || no "scoreai version says: $("$BUILD/scoreai" version | head -1)"
fi
if [ "${GITHUB_REF_TYPE:-}" = tag ] && [ "${GITHUB_REF_NAME:-}" != "v$V" ]; then
    no "tag ${GITHUB_REF_NAME:-} is not v$V"
fi
[ $fail -eq 0 ] && echo "check_version: $V consistent (header, changelog, binaries)"
exit $fail
