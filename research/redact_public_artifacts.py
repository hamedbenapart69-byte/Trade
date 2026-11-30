#!/usr/bin/env python3
"""Create public-safe projections; actionable payloads remain in private Telegram delivery."""
from __future__ import annotations

import argparse
import csv
import hashlib
import io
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
    "provider_eligibility_status",
    "provider_eligibility_reason",
    "reason_code",
    "state",
    "symbol",
}
HISTORY_HEADER = [
    "timestamp_utc",
    "run_id",
    "scan_id",
    "instrument_id",
    "symbol",
    "state",
    "reason_code",
    "data_quality",
    "confidence_status",
    "actionable",
    "latest_candle_timestamp_ms",
]


def _sha256_bytes(value: bytes) -> str:
    return hashlib.sha256(value).hexdigest()


def _sha256_json(value: Any) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode()
    return _sha256_bytes(encoded)


def _redact_status_row(row: dict[str, Any]) -> dict[str, Any]:
    symbol = row.get("symbol")
    instrument_id = row.get("instrument_id")
    if not isinstance(symbol, str) or not symbol or not isinstance(instrument_id, str) or not instrument_id:
        raise ValueError("public_redaction_instrument_identity_missing")
    actionable = bool(row.get("actionable", False)) or row.get("state") in ACTIONABLE_STATES
    safe = {key: row[key] for key in SAFE_INSTRUMENT_KEYS if key in row}
    safe.setdefault("provider_eligibility_status", "UNVERIFIED")
    safe.setdefault("provider_eligibility_reason", "provider_eligibility_not_provided")
    if actionable:
        safe["state"] = "PRIVATE_TELEGRAM_ONLY"
        safe["actionable"] = False
        safe["reason_code"] = "PRIVATE_TELEGRAM_ONLY"
    else:
        safe["actionable"] = False
    return safe


def _validate_nine_rows(rows: Any) -> list[dict[str, Any]]:
    if not isinstance(rows, list) or len(rows) != 9:
        raise ValueError("public_redaction_requires_exactly_nine_instrument_rows")
    public_rows: list[dict[str, Any]] = []
    seen: set[str] = set()
    for row in rows:
        if not isinstance(row, dict):
            raise ValueError("public_redaction_instrument_row_must_be_object")
        safe = _redact_status_row(row)
        if safe["symbol"] in seen:
            raise ValueError("public_redaction_duplicate_symbol")
        seen.add(safe["symbol"])
        public_rows.append(safe)
    return public_rows


def redact_l2_status(source: dict[str, Any]) -> dict[str, Any]:
    public_rows = _validate_nine_rows(source.get("instruments"))
    result = {key: source[key] for key in SAFE_TOP_LEVEL_KEYS if key in source}
    result.update({
        "artifact_type": "cfss_l2_status_public_v1",
        "public_redaction_status": "APPLIED",
        "redaction_policy_version": "1.0.0",
        "delivery_channel": "PRIVATE_TELEGRAM_ONLY",
        "instruments": public_rows,
    })
    result["public_artifact_sha256"] = _sha256_json(result)
    assert_no_sensitive_fields(result)
    return result


def redact_signals_artifact(source: dict[str, Any]) -> dict[str, Any]:
    status_rows = _validate_nine_rows(source.get("status_report"))
    report_status = source.get("report_status")
    if report_status not in {"NO_QUALIFIED_SETUP", "MARKET_DATA_DEGRADED"}:
        report_status = "MARKET_DATA_DEGRADED"
    result = {
        "artifact_type": "cfss_signals_public_v1",
        "schema_version": "1.0.0-public",
        "run_id": str(source.get("run_id", "")),
        "scan_id": str(source.get("scan_id", "")),
        "generated_at_utc": str(source.get("generated_at_utc", "")),
        "report_status": report_status,
        "signal_count": 0,
        "signals": [],
        "status_report_count": 9,
        "status_report": status_rows,
        "note": "Actionable signal details are delivered privately via Telegram and are not stored in this public artifact.",
        "public_redaction_status": "APPLIED",
        "redaction_policy_version": "1.0.0",
        "delivery_channel": "PRIVATE_TELEGRAM_ONLY",
    }
    result["public_artifact_sha256"] = _sha256_json(result)
    assert_no_sensitive_fields(result)
    return result


def redact_history_csv(source_text: str) -> str:
    reader = csv.DictReader(io.StringIO(source_text))
    if reader.fieldnames != HISTORY_HEADER:
        raise ValueError("public_history_header_mismatch")
    rows = list(reader)
    if len(rows) != 9:
        raise ValueError("public_history_requires_exactly_nine_rows")
    seen: set[str] = set()
    output = io.StringIO(newline="")
    writer = csv.DictWriter(output, fieldnames=HISTORY_HEADER, lineterminator="\n")
    writer.writeheader()
    for row in rows:
        symbol = row.get("symbol", "")
        if not symbol or symbol in seen:
            raise ValueError("public_history_symbol_missing_or_duplicate")
        seen.add(symbol)
        if row.get("state") in ACTIONABLE_STATES or row.get("actionable", "").lower() == "true":
            row["state"] = "PRIVATE_TELEGRAM_ONLY"
            row["reason_code"] = "PRIVATE_TELEGRAM_ONLY"
        row["actionable"] = "false"
        writer.writerow({key: row.get(key, "") for key in HISTORY_HEADER})
    return output.getvalue()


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


def create_public_bundle(l2: dict[str, Any], signals: dict[str, Any], history_text: str) -> dict[str, Any]:
    public_l2 = redact_l2_status(l2)
    public_signals = redact_signals_artifact(signals)
    public_history = redact_history_csv(history_text)
    return {
        "l2-status-public.v1.json": json.dumps(public_l2, ensure_ascii=False, indent=2) + "\n",
        "signals-public.v1.json": json.dumps(public_signals, ensure_ascii=False, indent=2) + "\n",
        "history-public.csv": public_history,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--l2", type=Path, required=True)
    parser.add_argument("--signals", type=Path, required=True)
    parser.add_argument("--history", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()

    l2 = json.loads(args.l2.read_text(encoding="utf-8"))
    signals = json.loads(args.signals.read_text(encoding="utf-8"))
    history_text = args.history.read_text(encoding="utf-8")
    bundle = create_public_bundle(l2, signals, history_text)

    args.output_dir.mkdir(parents=True, exist_ok=True)
    artifact_index = {
        "artifact_type": "cfss_public_artifact_index_v1",
        "redaction_policy_version": "1.0.0",
        "delivery_channel": "PRIVATE_TELEGRAM_ONLY",
        "source_run_id": str(l2.get("source_run_id", signals.get("run_id", ""))),
        "source_scan_id": str(l2.get("source_scan_id", signals.get("scan_id", ""))),
        "artifacts": {},
    }
    for name, content in bundle.items():
        path = args.output_dir / name
        path.write_text(content, encoding="utf-8")
        artifact_index["artifacts"][name] = {
            "sha256": _sha256_bytes(content.encode("utf-8")),
            "size_bytes": len(content.encode("utf-8")),
        }
    index_content = json.dumps(artifact_index, ensure_ascii=False, indent=2) + "\n"
    (args.output_dir / "public-artifact-index.v1.json").write_text(index_content, encoding="utf-8")
    print("PUBLIC_ARTIFACT_REDACTION=PASS")
    print(f"PUBLIC_ARTIFACT_COUNT={len(bundle)}")
    print(f"PUBLIC_ARTIFACT_INDEX_SHA256={_sha256_bytes(index_content.encode('utf-8'))}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
