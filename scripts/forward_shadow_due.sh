#!/usr/bin/env bash
# Exit 0 and print DUE when the newest closed UTC 4h bar has not been evaluated yet.
set -euo pipefail
LEDGER="${1:?usage: forward_shadow_due.sh <ledger.json> [now_ms]}"
NOW_MS="${2:-$(($(date -u +%s) * 1000))}"
H4=14400000
BOUNDARY=$((NOW_MS / H4 * H4))
UPDATED=0
if [ -s "$LEDGER" ]; then
  UPDATED="$(jq -er '.updated_ms // 0' "$LEDGER")"
fi
if [ "$UPDATED" -ge "$BOUNDARY" ]; then
  echo "NOT_DUE"
else
  echo "DUE"
fi
