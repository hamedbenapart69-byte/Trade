#!/usr/bin/env bash
set -euo pipefail

ARTIFACTS_DIR="${1:-artifacts}"
SIGNALS_DIR="${2:-signals-state}"
MANIFEST="$ARTIFACTS_DIR/run-manifest.v2.json"
TARGET_DIR="$SIGNALS_DIR/cpp_runtime"

test -s "$MANIFEST"
RUN_ID="$(jq -er '.run_id | strings | select(length > 0)' "$MANIFEST")"
[[ "$RUN_ID" =~ ^[A-Za-z0-9._-]+$ ]] || {
  echo "INVALID_RUN_ID_FOR_PERSISTENCE" >&2
  exit 1
}

mkdir -p "$TARGET_DIR"
cp "$MANIFEST" "$TARGET_DIR/run-manifest-$RUN_ID.json"

for pair in \
  "universe_manifest.json:universe-manifest-$RUN_ID.json" \
  "release_manifest.json:release-manifest-$RUN_ID.json" \
  "l2-status.v1.json:l2-status-$RUN_ID.json" \
  "provider-health.v1.json:provider-health-$RUN_ID.json" \
  "fear-greed.v1.json:fear-greed-$RUN_ID.json" \
  "signals.json:signals-$RUN_ID.json" \
  "history.csv:history-$RUN_ID.csv" \
  "performance.json:performance-$RUN_ID.json" \
  "coverage.json:coverage-$RUN_ID.json" \
  "system_status.json:system-status-$RUN_ID.json"; do
  src="${pair%%:*}"
  dst="${pair#*:}"
  if [ -s "$ARTIFACTS_DIR/$src" ]; then
    cp "$ARTIFACTS_DIR/$src" "$TARGET_DIR/$dst"
  fi
done

# Market reference is mandatory when the run manifest claims retention.
jq -e '.artifact_manifest.market_reference.retained_in_signals_branch == true' "$MANIFEST" >/dev/null
SOURCE_MARKET_REFERENCE="$ARTIFACTS_DIR/market_reference.v1.json"
TARGET_MARKET_REFERENCE="$TARGET_DIR/market-reference-$RUN_ID.json"
test -s "$SOURCE_MARKET_REFERENCE"
cp "$SOURCE_MARKET_REFERENCE" "$TARGET_MARKET_REFERENCE"

EXPECTED_SHA="$(jq -er '.artifact_manifest.market_reference.sha256 | strings | select(length == 64)' "$MANIFEST")"
ACTUAL_SHA="$(sha256sum "$TARGET_MARKET_REFERENCE" | awk '{print $1}')"
test "$ACTUAL_SHA" = "$EXPECTED_SHA"

echo "MARKET_REFERENCE_PERSISTENCE_VERIFIED run_id=$RUN_ID sha256=$ACTUAL_SHA"
