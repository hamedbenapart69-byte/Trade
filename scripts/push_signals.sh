#!/usr/bin/env bash
# Push the current signals-branch commit, retrying when another writer got there first.
# Writers own disjoint files, so a rebase is conflict-free.
set -euo pipefail
DIR="${1:?usage: push_signals.sh <signals-worktree>}"
for attempt in 1 2 3 4 5; do
  git -C "$DIR" fetch origin refs/heads/signals:refs/remotes/origin/signals
  git -C "$DIR" rebase refs/remotes/origin/signals
  if git -C "$DIR" push origin HEAD:refs/heads/signals; then
    exit 0
  fi
  echo "SIGNALS_PUSH_RETRY attempt=$attempt"
  sleep "$((attempt * 2))"
done
echo "SIGNALS_PUSH_FAILED" >&2
exit 1
