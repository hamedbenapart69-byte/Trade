#!/usr/bin/env bash
# Print DUE unless a C10 report was already delivered (or is of unknown delivery) this UTC day.
# GitHub may delay or drop scheduled runs, so the report goes out with the first run of the day.
set -euo pipefail
OUTBOX="${1:?usage: c10_daily_due.sh <outbox.json> [YYYY-MM-DD]}"
TODAY="${2:-$(date -u +%F)}"
if [ -s "$OUTBOX" ] && jq -e --arg d "$TODAY" '
    any(.receipts[];
        (.status == "DELIVERED" or .status == "DELIVERY_UNKNOWN")
        and ((.created_at_utc // "") | startswith($d)))' "$OUTBOX" >/dev/null; then
  echo "NOT_DUE"
else
  echo "DUE"
fi
