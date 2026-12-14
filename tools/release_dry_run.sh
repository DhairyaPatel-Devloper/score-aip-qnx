#!/bin/sh
# Rehearse the release workflow for a tag before pushing it.
#
#   tools/release_dry_run.sh [-t] <tag> <commit>
#   tools/release_dry_run.sh v0.6.5 origin/harsh/v0.6.5
#
# Runs, in a throwaway worktree of <commit>, the steps of
# .github/workflows/release.yml that need no GitHub: build, (with -t) the
# full test suite, the tag/header/changelog/binaries check, the tarballs,
# and the release notes cut from the changelog. Prints one line, and exits
# non-zero if a step the workflow needs would fail. The tag itself is not
# created.
# SPDX-License-Identifier: Apache-2.0
set -u
cd "$(dirname "$0")/.."
TESTS=0
[ "${1:-}" = -t ] && { TESTS=1; shift; }
[ $# -eq 2 ] || { echo "usage: tools/release_dry_run.sh [-t] <tag> <commit>" >&2; exit 2; }
tag=$1 rev=$2
V=${tag#v}
d=$(mktemp -d /tmp/release-dry.XXXXXX)
ROOT=$PWD
trap 'cd "$ROOT" && git worktree remove --force "$d/wt" > /dev/null 2>&1; rm -rf "$d"' EXIT
git worktree add -q --detach "$d/wt" "$rev" 2> "$d/err" || { echo "$tag: no such commit: $rev ($(cat "$d/err"))"; exit 1; }
cd "$d/wt" || exit 1
fail=""
make -s -j2 > "$d/build.log" 2>&1 || { tail -n 5 "$d/build.log"; echo "$tag: the build fails"; exit 1; }
if [ $TESTS = 1 ]; then make test > "$d/test.log" 2>&1 || fail="$fail tests"; fi
GITHUB_REF_TYPE=tag GITHUB_REF_NAME="$tag" tools/check_version.sh > "$d/version.log" 2>&1 || fail="$fail version"
make -s dist > "$d/dist.log" 2>&1 || fail="$fail dist"
n=$(ls build/dist/*.tar.gz 2>/dev/null | wc -l)
[ "$n" -eq 2 ] || fail="$fail tarballs($n)"
awk -v v="$V" '$0 ~ "^## \\[" v "\\]" {on=1; next} on && /^## \[/ {exit} on {print}' docs/CHANGELOG.md > "$d/notes.md"
[ -s "$d/notes.md" ] || fail="$fail notes"
lines=$(wc -l < "$d/notes.md")
if [ -n "$fail" ]; then
    cat "$d/version.log"
    echo "$tag ($rev): would FAIL at:$fail"
    exit 1
fi
echo "$tag ($(git rev-parse --short HEAD)): ready: $(tail -n 1 "$d/version.log" | sed 's/^check_version: //'); $n tarballs; notes: $lines lines$([ $TESTS = 1 ] && echo "; make test passed")"
