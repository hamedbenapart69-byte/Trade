#!/usr/bin/env python3
"""Create a public-safe L2 status artifact; private Telegram payloads are never copied."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
from typing import Any

ACTIONABLE_STATES = {
    "BUY_NOW",
    "SELL_NOW",
    "CONDITIONAL_BUY",
    "CONDITIONAL_SELL",
}
SAFE_TOP_LEVEL_KEYS = {
    "artifact_type",
    "created_at_epoch_ms",
    "source_run_id",
    "source_scan_id",
    "source_schema_version",
}
SAFE_INSTRUMENT_KEYS = {
    "actionable",
    "confidence_status",
    "data_quality",
    "instrument_id",
    "latest_candle_timestamp_ms",
    "provider_id",
    "reason_code",
    "state",
    "symbol",
}


def _sha256_json(value: Any) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode()
    return hashlib.sha256(encoded).hexdigest()


def redact_l2_status(source: dict[str, Any]) -> dict[str, Any]:
    instruments = source.get("instruments")
    if not isinstance(instruments, list) or len(instruments) != 9:
        raise ValueError("public_redaction_requires_exactly_nine_instrument_rows")

    public_rows: list[dict[str, Any]] = []
    seen: set[str] = set()
    for row in instruments:
        if not isinstance(row, dict):
            raise ValueError("public_redaction_instrument_row_must_be_object")
        symbol = row.get("symbol")
        instrument_id = row.get("instrument_id")
        if not isinstance(symbol, str) or not symbol or not isinstance(instrument_id, str) or not instrument_id:
            raise ValueError("public_redaction_instrument_identity_missing")
        if symbol in seen:
            raise ValueError("public_redaction_duplicate_symbol")
        seen.add(symbol)

        actionable = bool(row.get("actionable", False)) or row.get("state") in ACTIONABLE_STATES
        safe = {key: row[key] for key in SAFE_INSTRUMENT_KEYS if key in row}
        if actionable:
            safe["state"] = "PRIVATE_TELEGRAM_ONLY"
            safe["actionable"] = False
            safe["reason_code"] = "PRIVATE_TELEGRAM_ONLY"
            if "signal_id" in row:
                safe["signal_ref_hash"] = _sha256_json(row["signal_id"])
        else:
            safe["actionable"] = False
        public_rows.append(safe)

    result = {key: source[key] for key in SAFE_TOP_LEVEL_KEYS if key in source}
    result.update({
        "public_redaction_status": "APPLIED",
        "redaction_policy_version": "1.0.0",
        "delivery_channel": "PRIVATE_TELEGRAM_ONLY",
        "instruments": public_rows,
        "public_artifact_sha256": _sha256_json(public_rows),
    })
    assert_no_sensitive_fields(result)
    return result


def assert_no_sensitive_fields(value: Any, path: str = "$") -> None:
    forbidden = {
        "entry", "entry_price", "entry_condition", "stop", "stop_loss",
        "target", "targets", "take_profit", "trigger_price", "direction",
        "hypothesis", "falsification", "expected_value", "ev", "risk_reward",
        "probability", "signal_id", "signal_payload", "raw_payload",
    }
    if isinstance(value, dict):
        for key, child in value.items():
            normalized = str(key).lower()
            if normalized in forbidden:
                raise ValueError(f"public_artifact_sensitive_field:{path}.{key}")
            assert_no_sensitive_fields(child, f"{path}.{key}")
    elif isinstance(value, list):
        for index, child in enumerate(value):
            assert_no_sensitive_fields(child, f"{path}[{index}]")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    source = json.loads(args.source.read_text(encoding="utf-8"))
    if not isinstance(source, dict):
        raise ValueError("l2_status_root_must_be_object")
    public = redact_l2_status(source)
    args.destination.parent.mkdir(parents=True, exist_ok=True)
    args.destination.write_text(json.dumps(public, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("PUBLIC_ARTIFACT_REDACTION=PASS")
    print(f"PUBLIC_ARTIFACT_SHA256={public['public_artifact_sha256']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
