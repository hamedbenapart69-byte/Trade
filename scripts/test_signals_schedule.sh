#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$1" != "$2" ]; then echo "FAIL $3: got=$1 want=$2"; fail=1; fi; }

H4=14400000
B=$((124840 * H4))
echo "{\"updated_ms\": $B}" > "$T/l.json"
check "$(bash "$HERE/forward_shadow_due.sh" "$T/l.json" $((B + 1)))" NOT_DUE same_window
check "$(bash "$HERE/forward_shadow_due.sh" "$T/l.json" $((B + H4 - 1)))" NOT_DUE window_end
check "$(bash "$HERE/forward_shadow_due.sh" "$T/l.json" $((B + H4)))" DUE next_bar
check "$(bash "$HERE/forward_shadow_due.sh" "$T/missing.json" $((B + 1)))" DUE no_ledger

check "$(bash "$HERE/c10_daily_due.sh" "$T/missing.json" 2026-12-25)" DUE no_outbox
echo '{"receipts":[{"status":"DELIVERED","created_at_utc":"2026-12-25T03:59:06Z"}]}' > "$T/o.json"
check "$(bash "$HERE/c10_daily_due.sh" "$T/o.json" 2026-12-25)" NOT_DUE delivered_today
check "$(bash "$HERE/c10_daily_due.sh" "$T/o.json" 2026-12-26)" DUE next_day
echo '{"receipts":[{"status":"RETRYABLE_FAILURE","created_at_utc":"2026-12-25T03:59:06Z"}]}' > "$T/o.json"
check "$(bash "$HERE/c10_daily_due.sh" "$T/o.json" 2026-12-25)" DUE failed_today

# Two writers on one branch: the second push must succeed after a rebase.
git init -q --bare "$T/remote.git"
git clone -q "$T/remote.git" "$T/a" 2>/dev/null
git -C "$T/a" config user.email t@t && git -C "$T/a" config user.name t
git -C "$T/a" checkout -q -b signals
echo 0 > "$T/a/base" && git -C "$T/a" add base && git -C "$T/a" commit -qm base
git -C "$T/a" push -q origin signals
git clone -q -b signals "$T/remote.git" "$T/b"
git -C "$T/b" config user.email t@t && git -C "$T/b" config user.name t
echo a > "$T/a/a" && git -C "$T/a" add a && git -C "$T/a" commit -qm a && git -C "$T/a" push -q origin signals
echo b > "$T/b/b" && git -C "$T/b" add b && git -C "$T/b" commit -qm b
bash "$HERE/push_signals.sh" "$T/b" >/dev/null 2>&1 || { echo "FAIL push_race"; fail=1; }
check "$(git -C "$T/remote.git" ls-tree --name-only signals | tr '\n' ' ')" "a b base " both_writers

[ "$fail" -eq 0 ] && echo "SIGNALS_SCHEDULE_TESTS=PASS"
exit "$fail"
