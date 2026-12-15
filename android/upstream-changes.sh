#!/bin/bash
#
# Modified by Claude Opus 5.5 on 2026-12-15.
#   New file for the Android port: lists what changed in RFF 2.0 (upstream) since the last manual sync.
#
# Upstream changes are NOT merged into this fork. They are reviewed and ported by hand, so that every change is
# checked against the Android/fp32 modifications. This script only collects what has to be reviewed:
#   - android/UPSTREAM_SYNC holds the upstream commit (original hash) the fork is synced to
#   - prints the new upstream commits and the changed files since then
#   - writes the full diff to upstream-changes.diff in the current directory (ignored by git)
# After porting, put the new upstream commit hash into android/UPSTREAM_SYNC and commit it with the port.
#
# Usage: android/upstream-changes.sh            (UPSTREAM_URL / UPSTREAM_BRANCH may override the defaults)
set -euo pipefail
UPSTREAM_URL=${UPSTREAM_URL:-https://github.com/Merutilm/RFF-2.0}
UPSTREAM_BRANCH=${UPSTREAM_BRANCH:-master}
REPO="$(cd "$(dirname "$0")/.." && pwd)"
SYNCED="$(head -n1 "$REPO/android/UPSTREAM_SYNC" | tr -d '[:space:]')"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# Bare clone in a temp dir: no checkout, so the Git LFS files (Windows DLLs) are never downloaded, and the
# upstream history never enters this repository.
GIT_LFS_SKIP_SMUDGE=1 git clone --quiet --bare --single-branch --branch "$UPSTREAM_BRANCH" "$UPSTREAM_URL" "$WORK/up.git"
UP="git -C $WORK/up.git"
HEAD_UP="$($UP rev-parse "$UPSTREAM_BRANCH")"

if [[ "$HEAD_UP" == "$SYNCED"* ]]; then
  echo "up to date with upstream ${SYNCED:0:10}"
  exit 0
fi
echo "synced: ${SYNCED:0:10}   upstream: ${HEAD_UP:0:10}"
echo
echo "== new upstream commits (oldest first)"
$UP log --reverse --format='%h %ad %an  %s' --date=short "$SYNCED..$HEAD_UP"
echo
echo "== changed files (windows_dependency excluded)"
$UP diff --stat=150 "$SYNCED" "$HEAD_UP" -- . ':!windows_dependency'
$UP diff "$SYNCED" "$HEAD_UP" -- . ':!windows_dependency' > upstream-changes.diff
echo
echo "full diff: $(pwd)/upstream-changes.diff"
