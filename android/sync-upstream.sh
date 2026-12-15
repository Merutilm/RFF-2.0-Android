#!/bin/bash
#
# Modified by Claude Opus 5.5 on 2026-12-15.
#   New file for the Android port: merges the latest RFF 2.0 (upstream) into this fork.
#
# Why a script instead of a plain `git merge upstream/master`:
#   The original history contains Windows DLLs stored with Git LFS (windows_dependency/). GitHub refuses a push
#   that references LFS objects the repository does not have, so this fork carries the upstream history with
#   windows_dependency/ filtered out (git filter-repo --path windows_dependency --invert-paths).
#   That filter is deterministic: the same upstream commits always become the same filtered commits. So filtering
#   the newest upstream again reproduces the commits this fork already has, adds only the new ones, and a normal
#   merge finds the right common ancestor.
#
# Usage (from anywhere inside the repository, clean working tree):
#   android/sync-upstream.sh            # fetch + filter + merge into the current branch
#   UPSTREAM_URL=... android/sync-upstream.sh
# Needs: git-filter-repo (pip install git-filter-repo).
set -euo pipefail
UPSTREAM_URL=${UPSTREAM_URL:-https://github.com/Merutilm/RFF-2.0}
UPSTREAM_BRANCH=${UPSTREAM_BRANCH:-master}
REPO="$(git rev-parse --show-toplevel)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

command -v git-filter-repo >/dev/null || { echo "git-filter-repo not found (pip install git-filter-repo)"; exit 1; }
[[ -z "$(git -C "$REPO" status --porcelain --untracked-files=no)" ]] || { echo "commit or stash your changes first"; exit 1; }

# bare clone: no checkout, so the LFS files are never downloaded
GIT_LFS_SKIP_SMUDGE=1 git clone --quiet --bare --single-branch --branch "$UPSTREAM_BRANCH" "$UPSTREAM_URL" "$WORK/upstream.git"
git -C "$WORK/upstream.git" filter-repo --quiet --force --path windows_dependency --invert-paths

git -C "$REPO" fetch --quiet "$WORK/upstream.git" "$UPSTREAM_BRANCH:refs/remotes/upstream-filtered/$UPSTREAM_BRANCH"
echo "upstream-filtered/$UPSTREAM_BRANCH = $(git -C "$REPO" rev-parse --short "upstream-filtered/$UPSTREAM_BRANCH")"
git -C "$REPO" merge --no-edit "upstream-filtered/$UPSTREAM_BRANCH"
