#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PERSIST="$ROOT/scripts/persist_stage1_artifacts.sh"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

ARTIFACTS="$TMP/artifacts"
SIGNALS="$TMP/signals"
mkdir -p "$ARTIFACTS"
printf '{"fixture":true}\n' > "$ARTIFACTS/market_reference.v1.json"
MARKET_SHA="$(sha256sum "$ARTIFACTS/market_reference.v1.json" | awk '{print $1}')"
jq -n --arg sha "$MARKET_SHA" '{
  run_id: "fixture-run-001",
  artifact_manifest: {
    market_reference: {
      retained_in_signals_branch: true,
      sha256: $sha
    }
  }
}' > "$ARTIFACTS/run-manifest.v2.json"

bash "$PERSIST" "$ARTIFACTS" "$SIGNALS"
cmp "$ARTIFACTS/market_reference.v1.json" "$SIGNALS/cpp_runtime/market-reference-fixture-run-001.json"

# A missing mandatory market-reference artifact must fail closed.
rm -f "$SIGNALS/cpp_runtime/market-reference-fixture-run-001.json"
rm -f "$ARTIFACTS/market_reference.v1.json"
if bash "$PERSIST" "$ARTIFACTS" "$SIGNALS" >/dev/null 2>&1; then
  echo "MISSING_MARKET_REFERENCE_WAS_ACCEPTED" >&2
  exit 1
fi

echo "STAGE1_ARTIFACT_PERSISTENCE_TEST=PASS cases=2"
