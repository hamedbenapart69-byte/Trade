#!/usr/bin/env bash
set -euo pipefail
OUT_DIR="${1:-out-lab-v3-audit}"
mkdir -p "$OUT_DIR"
# The final 2026-04-01..2026-10-31 holdout is intentionally excluded.
python3 research/lab/ingest_vision.py "$OUT_DIR" 2020-01 2026-03
python3 -I research/lab/wf.py "$OUT_DIR/proc" "$OUT_DIR/corrected_wf_result.json"
python3 -I research/lab/audit_v3.py \
  --out-dir "$OUT_DIR" \
  --historical-manifest docs/evidence/research-lab-v3/raw_manifest.json \
  --historical-result docs/evidence/research-lab-v3/wf_result.json \
  --corrected-result "$OUT_DIR/corrected_wf_result.json" \
  --output docs/audit/lab-v3-audit.json
