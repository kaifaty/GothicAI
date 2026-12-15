#!/usr/bin/env bash
set -euo pipefail

# Verify the current worktree, or update it with --sync.
# Usage: scripts/check-worktree-freshness.sh [--sync] [--no-fetch]

# Install a trusted copy as post-checkout so old revisions need no helper of their own.
if [[ "${0##*/}" == post-checkout ]]; then
  if [[ "${GOTHIC_SKIP_WORKTREE_SYNC:-0}" == 1 || "${GOTHIC_POST_CHECKOUT_ACTIVE:-0}" == 1 ||
        ! "${1:-}" =~ ^0+$ || "${3:-}" != 1 ]]; then
    exit 0
  fi
  # Initial clones also pass a null old HEAD. Only sync linked worktrees.
  [[ "$(git rev-parse --absolute-git-dir)" != "$(git rev-parse --path-format=absolute --git-common-dir)" ]] || exit 0
  export GOTHIC_POST_CHECKOUT_ACTIVE=1 GIT_TERMINAL_PROMPT=0
  set -- --sync
fi

SYNC=0
FETCH=1
for arg in "$@"; do
  case "$arg" in
    --sync) SYNC=1 ;;
    --no-fetch) FETCH=0 ;;
    *) echo "Unknown option: $arg" >&2; exit 2 ;;
  esac
done

fail() {
  echo "worktree-freshness: $* ($PWD)" >&2
  exit 1
}

if [[ "$FETCH" -eq 1 ]]; then
  fetch=(git fetch --quiet origin refs/heads/main:refs/remotes/origin/main)
  if [[ "${0##*/}" == post-checkout ]] && command -v timeout >/dev/null 2>&1; then
    fetch=(timeout 20 "${fetch[@]}")
  fi
  "${fetch[@]}" || fail "Cannot fetch origin/main. Freshness is unknown."
fi

GIT_DIR_PATH="$(git rev-parse --absolute-git-dir)"
for state in rebase-merge rebase-apply MERGE_HEAD CHERRY_PICK_HEAD REVERT_HEAD sequencer; do
  [[ ! -e "$GIT_DIR_PATH/$state" ]] || fail "Git operation in progress ($state)."
done

BASE="$(git rev-parse --verify refs/remotes/origin/main)"
BEHIND="$(git rev-list --count "HEAD..$BASE")"
AHEAD="$(git rev-list --count "$BASE..HEAD")"

if [[ "$BEHIND" -gt 0 ]]; then
  [[ "$SYNC" -eq 1 ]] || fail "STALE (ahead=$AHEAD, behind=$BEHIND). Run $0 --sync."
  STATUS="$(git status --porcelain --untracked-files=no)"
  [[ -z "$STATUS" ]] || fail "Tracked changes prevent automatic sync."

  if [[ "$AHEAD" -eq 0 ]]; then
    git merge --ff-only --quiet "$BASE"
  else
    BRANCH="$(git symbolic-ref -q HEAD || true)"
    [[ "$BRANCH" != refs/heads/main ]] || fail "Local main has diverged. Resolve it manually."
    git merge-base HEAD "$BASE" >/dev/null || fail "No common ancestor with origin/main."
    BEFORE="$(git rev-parse HEAD)"
    if ! git -c rebase.updateRefs=false rebase --rebase-merges --no-autostash "$BASE"; then
      if [[ -d "$GIT_DIR_PATH/rebase-merge" || -d "$GIT_DIR_PATH/rebase-apply" ]]; then
        git rebase --abort || fail "Cannot abort rebase. Inspect git status."
      fi
      [[ "$(git rev-parse HEAD)" == "$BEFORE" ]] || fail "HEAD changed. Inspect git status."
      fail "Rebase failed. HEAD remains at $BEFORE."
    fi
  fi
fi

git merge-base --is-ancestor refs/remotes/origin/main HEAD ||
  fail "HEAD is still behind origin/main. Retry sync."
echo "worktree-freshness: OK (HEAD=$(git rev-parse --short HEAD), behind=0)"
