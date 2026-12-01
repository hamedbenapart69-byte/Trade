#!/usr/bin/env bash
set -euo pipefail
OUT_DIR="${1:-out-lab-v3-audit}"
mkdir -p "$OUT_DIR"
python3 -I -m unittest discover -s research/lab -p 'test_*.py' -v > "$OUT_DIR/regression-tests.log" 2>&1
cat "$OUT_DIR/regression-tests.log"
# All observations from 2025-11-10 onward are excluded because prior V1/V2 OOS was observed.
python3 research/lab/ingest_vision.py "$OUT_DIR" 2020-01 2025-09
python3 -I research/lab/wf.py "$OUT_DIR/proc" "$OUT_DIR/corrected_wf_result.json"
python3 -I research/lab/audit_v3.py \
  --out-dir "$OUT_DIR" \
  --historical-manifest docs/evidence/research-lab-v3/raw_manifest.json \
  --historical-result docs/evidence/research-lab-v3/wf_result.json \
  --corrected-result "$OUT_DIR/corrected_wf_result.json" \
  --regression-log "$OUT_DIR/regression-tests.log" \
  --output docs/audit/lab-v3-audit.json
