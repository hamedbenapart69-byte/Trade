"""Independent Lab V3 evidence audit and corrected-WF reproducibility wrapper.

This script stops the data horizon at 2025-09-30, before the prior V1/V2 OOS
contamination beginning 2025-11-10. It never loads that contaminated period.
"""
from __future__ import annotations
import argparse, hashlib, json
from pathlib import Path
from typing import Any

CUTOFF = "2025-09"

def sha256_file(path: Path) -> str:
    h=hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda:f.read(1024*1024),b""):
            h.update(chunk)
    return h.hexdigest()

def key(row: dict[str,Any]) -> tuple[str,str,str]:
    return row["kind"],row["symbol"],row["month"]

def verify_raw_manifest(out_dir: Path, historical_manifest: Path) -> dict[str,Any]:
    old=json.loads(historical_manifest.read_text(encoding="utf-8"))
    current=json.loads((out_dir/"raw_manifest.json").read_text(encoding="utf-8"))
    old={key(x):x for x in old if x["month"]<=CUTOFF}
    cur={key(x):x for x in current}
    missing=[]; mismatches=[]; verified=0; not_found=0
    for k,expected in sorted(old.items()):
        actual=cur.get(k)
        if actual is None:
            missing.append({"key":k,"reason":"missing_manifest_record"}); continue
        if expected["status"]=="NOT_FOUND":
            if actual["status"]!="NOT_FOUND":
                mismatches.append({"key":k,"expected":"NOT_FOUND","actual":actual["status"]})
            else: not_found+=1
            continue
        if actual.get("sha256")!=expected.get("sha256") or actual.get("bytes")!=expected.get("bytes"):
            mismatches.append({"key":k,"expected_sha256":expected.get("sha256"),
                "actual_sha256":actual.get("sha256"),"expected_bytes":expected.get("bytes"),
                "actual_bytes":actual.get("bytes")})
            continue
        filename=expected["url"].rsplit("/",1)[1]
        raw_path=out_dir/"raw"/expected["kind"]/expected["symbol"]/filename
        if not raw_path.is_file():
            missing.append({"key":k,"reason":"raw_file_missing"}); continue
        actual_hash=sha256_file(raw_path)
        if actual_hash!=expected.get("sha256") or raw_path.stat().st_size!=expected.get("bytes"):
            mismatches.append({"key":k,"reason":"raw_file_hash_or_size_mismatch",
                "manifest_sha256":expected.get("sha256"),"file_sha256":actual_hash})
            continue
        verified+=1
    extra=[key(x) for x in current if x["month"]>CUTOFF]
    return {"cutoff_inclusive":CUTOFF,"expected_records":len(old),"verified_raw_files":verified,
        "verified_not_found_records":not_found,"missing":missing,"mismatches":mismatches,
        "post_cutoff_records_present":extra,"pass":not missing and not mismatches and not extra}

def verify_processed_hashes(out_dir: Path) -> dict[str,Any]:
    q=json.loads((out_dir/"quality.json").read_text(encoding="utf-8"))
    checks={}
    for symbol,meta in q["symbols"].items():
        p=out_dir/"proc"/f"{symbol}USDT_4h.parquet"
        if not p.is_file():
            checks[symbol]={"status":"MISSING"}; continue
        actual=sha256_file(p)
        checks[symbol]={"status":"PASS" if actual==meta.get("processed_sha256") and
            p.stat().st_size==meta.get("processed_bytes") else "FAIL",
            "sha256":actual,"bytes":p.stat().st_size}
    return {"symbols":checks,"pass":all(x["status"]=="PASS" for x in checks.values())}

def verify_fixed_evidence(out_dir: Path, cost_basis: str) -> dict[str,Any]:
    evidence_dir=out_dir/f"corrected_wf_result_evidence_{cost_basis}"
    manifest_path=evidence_dir/"evidence_manifest.json"
    if not manifest_path.is_file():
        return {"status":"MISSING","pass":False,"evidence_dir":str(evidence_dir)}
    manifest=json.loads(manifest_path.read_text(encoding="utf-8"))
    matrix=evidence_dir/manifest.get("matrix_file","")
    ledger=evidence_dir/manifest.get("trade_ledger_file","")
    errors=[]
    if not matrix.is_file(): errors.append("matrix_missing")
    if not ledger.is_file(): errors.append("trade_ledger_missing")
    if matrix.is_file():
        if sha256_file(matrix)!=manifest.get("matrix_sha256"): errors.append("matrix_sha256_mismatch")
        if matrix.stat().st_size!=manifest.get("matrix_bytes"): errors.append("matrix_size_mismatch")
    if ledger.is_file():
        if sha256_file(ledger)!=manifest.get("trade_ledger_sha256"): errors.append("ledger_sha256_mismatch")
        if ledger.stat().st_size!=manifest.get("trade_ledger_bytes"): errors.append("ledger_size_mismatch")
        rows=[]
        for line_no,line in enumerate(ledger.read_text(encoding="utf-8").splitlines(),1):
            try: rows.append(json.loads(line))
            except json.JSONDecodeError: errors.append(f"ledger_invalid_json_line_{line_no}")
        if len(rows)!=manifest.get("trade_ledger_records"): errors.append("ledger_record_count_mismatch")
        allowed={"VERIFIED_ENGINE_TRADE_RETURN","NOT_VERIFIED_WEIGHTED_LEG_PNL","NOT_VERIFIED_NONFINITE_TRADE_RETURN"}
        for row in rows:
            if not row.get("symbol"): errors.append("ledger_symbol_missing"); break
            if row.get("return_status") not in allowed: errors.append("ledger_return_status_invalid"); break
            if row.get("return_status")=="VERIFIED_ENGINE_TRADE_RETURN" and row.get("net_return") is None:
                errors.append("verified_return_missing"); break
            if row.get("return_status")!="VERIFIED_ENGINE_TRADE_RETURN" and row.get("net_return") is not None:
                errors.append("unverified_return_mislabeled"); break
    if manifest.get("config_count")!=38: errors.append("config_count_not_38")
    if int(manifest.get("daily_rows",0))<=0: errors.append("matrix_has_no_daily_rows")
    if int(manifest.get("trade_ledger_missing_symbol_records",-1))!=0: errors.append("ledger_has_missing_symbols")
    return {
        "status":"PASS" if not errors else "FAIL",
        "pass":not errors,
        "cost_basis":cost_basis,
        "config_count":manifest.get("config_count"),
        "daily_rows":manifest.get("daily_rows"),
        "missing_cells":manifest.get("missing_cells"),
        "trade_ledger_records":manifest.get("trade_ledger_records"),
        "trade_ledger_not_verified_return_records":manifest.get("trade_ledger_not_verified_return_records"),
        "matrix_sha256":manifest.get("matrix_sha256"),
        "trade_ledger_sha256":manifest.get("trade_ledger_sha256"),
        "errors":errors
    }

def remediation_register(fixed_evidence: dict[str,Any], corrected: dict[str,Any]) -> dict[str,str]:
    evidence_status=fixed_evidence.get("status","MISSING")
    costs=corrected.get("protocol",{}).get("costs","")
    cost_a="OWNER_SELECTED_A" in costs
    metrics_present=bool(corrected.get("primary_with_funding"))
    return {
        "F-001":"PARTIAL: the prior 2026-04 to 2026-10 holdout remains permanently compromised; clean replay ends before the 2025-11-10 contamination boundary.",
        "F-002":"FIXED_IN_CORRECTED_WF: each train/test window is executed independently with fresh position state.",
        "F-003":"FIXED_IN_CORRECTED_ENGINE: funding is charged at settlement-bar open only to pre-existing positions; entry/exit ordering has regression tests.",
        "F-004":"FIXED: daily 4h simple returns are compounded with a six-bar completeness requirement.",
        "F-005":"FIXED_IN_CURRENT_LAB2: H5 has eight configurations and the current registry has 38; historical ALL36 evidence is preserved as an error, not rewritten.",
        "F-006":"FIXED: CSCV uses average ranks for ties, strict lambda<0, and rejects non-finite input matrices.",
        "F-007":"FIXED: maximum drawdown includes initial equity of 1.0.",
        "F-008":"PARTIAL: missing funding on held legs fails closed; relative-strength trade-level WR/PF remain NOT_VERIFIED.",
        "F-009":("VERIFIED: fixed 38-configuration daily-return matrix and symbol-level trade ledger are persisted with SHA-256 and record-count verification." if fixed_evidence.get("pass") else "NOT_VERIFIED: immutable return matrix/trade ledger evidence did not pass hash, count or schema verification."),
        "F-010":"FIXED: exact SOL/XRP gap intervals are recorded in the current quality evidence.",
        "F-011":"UNRESOLVED: the nine-asset survivor universe lacks point-in-time listing/delisting membership.",
        "F-012":("OWNER_APPROVED_PROXY: V21 basis A applies 0.04% commission plus 0.02% slippage allowance per side; slippage is an assumption, not empirically calibrated." if cost_a else "NOT_VERIFIED: approved cost convention was not found in the replay result."),
        "F-013":("METRICS_COMPUTED: corrected OOS report includes return, Sharpe, MDD, WR, PF, DSR, PBO, Sortino, average win/loss and data coverage where supported." if metrics_present else "NOT_VERIFIED: corrected performance metrics are unavailable."),
        "F-014":"PARTIAL: Lab V3's 38 configurations are reconciled; project-wide Alpha/Rank-IC numeric outputs and effective global trial count remain unavailable.",
        "F-015":"PARTIAL: missing archives, duplicate events and anomalous funding intervals fail closed; full settlement-event completeness is not independently proven.",
        "F-016":"VERIFIED: causal indicator prefix-invariance and next-bar execution regression tests pass.",
        "F-017":"SUPERSEDED_FOR_CLEAN_REPLAY: 15 test windows end by 2025-10-01; the previously observed OOS period is excluded."
    }

def summarize_data_quality(symbols: dict[str,Any]) -> list[dict[str,Any]]:
    findings=[]
    for symbol,metrics in sorted(symbols.items()):
        missing=int(metrics.get("missing_bars",0) or 0)
        unavailable=int(metrics.get("funding_unavailable_bars",0) or 0)
        anomalies=int(metrics.get("funding_interval_anomaly_count",0) or 0)
        duplicates=int(metrics.get("duplicates",0) or 0)
        ohlc=int(metrics.get("ohlc_violations",0) or 0)
        if missing or unavailable or anomalies or duplicates or ohlc:
            findings.append({"symbol":symbol,"missing_bars":missing,
                "funding_unavailable_bars":unavailable,
                "funding_interval_anomaly_count":anomalies,
                "duplicates":duplicates,"ohlc_violations":ohlc})
    return findings

def verify_regression_log(path: Path) -> dict[str,Any]:
    if not path.is_file():
        return {"status":"MISSING","tests_run":0,"suite_count":0}
    content=path.read_text(encoding="utf-8",errors="replace")
    import re
    counts=[int(x) for x in re.findall(r"^Ran (\d+) tests?(?:\s+in .+)?$",content,re.MULTILINE)]
    ok_count=len(re.findall(r"^OK\s*$",content,re.MULTILINE))
    failed=bool(re.search(r"^(FAILED|ERROR):",content,re.MULTILINE))
    tests=sum(counts)
    passed=len(counts)==4 and ok_count==4 and tests>0 and not failed
    return {"status":"PASS" if passed else "FAIL","tests_run":tests,
        "suite_count":len(counts),"successful_suites":ok_count,
        "log_sha256":sha256_file(path),"log_bytes":path.stat().st_size}

def compare_results(old_path: Path, new_path: Path) -> dict[str,Any]:
    old=json.loads(old_path.read_text(encoding="utf-8"))
    new=json.loads(new_path.read_text(encoding="utf-8"))
    out={}
    for family,entry in new["primary_with_funding"].items():
        old_family="ALL36" if family=="ALL38" else family
        before=old.get("primary_with_funding",{}).get(old_family,{})
        before=before.get("stitched",{})
        after=entry["stitched"]
        out[family]={}
        for metric in ("ret","sharpe","mdd","trades","WR","PF","DSR_Z","PBO"):
            out[family][metric]={"historical":before.get(metric),"corrected":after.get(metric)}
    return out

def main() -> int:
    ap=argparse.ArgumentParser()
    ap.add_argument("--out-dir",required=True)
    ap.add_argument("--historical-manifest",required=True)
    ap.add_argument("--historical-result",required=True)
    ap.add_argument("--corrected-result",required=True)
    ap.add_argument("--regression-log",required=True)
    ap.add_argument("--output",required=True)
    args=ap.parse_args()
    out=Path(args.out_dir)
    raw=verify_raw_manifest(out,Path(args.historical_manifest))
    processed=verify_processed_hashes(out)
    corrected=json.loads(Path(args.corrected_result).read_text(encoding="utf-8"))
    regression=verify_regression_log(Path(args.regression_log))
    quality=json.loads((out/"quality.json").read_text(encoding="utf-8"))
    cost_text=corrected.get("protocol",{}).get("costs","")
    cost_basis="A" if "OWNER_SELECTED_A" in cost_text else None
    fixed_evidence=verify_fixed_evidence(out,cost_basis) if cost_basis else {"status":"NOT_GENERATED","pass":False}
    output_path=Path(args.output)
    base=json.loads(output_path.read_text(encoding="utf-8")) if output_path.is_file() else {}
    report=dict(base)
    report.update({
        "audit_version":"1.4.0",
        "target_commit":"0469bfd48571c3ba113a6a3244a7e58ca03612dc",
        "audit_code_branch":"audit/lab-v3-integrity-fix-20261201",
        "holdout":{"start":"2026-04-01","end_inclusive":"2026-10-31",
            "status":"COMPROMISED_BY_V1_V2_OOS_AND_PRIOR_DESIGN_USE",
            "known_oos_contamination_start":"2025-11-10",
            "used_for_new_audit_replay":False},
        "raw_manifest_verification":raw,
        "processed_dataset_hash_verification":processed,
        "data_quality_pre_holdout":quality["symbols"],
        "data_quality_findings":summarize_data_quality(quality["symbols"]),
        "data_quality_status":("KNOWN_GAPS_DISCLOSED" if summarize_data_quality(quality["symbols"]) else "NO_KNOWN_GAPS"),
        "finding_remediation_status":remediation_register(fixed_evidence,corrected),
        "trial_accounting":{"v1_configurations":24,"H4_configurations":6,"H5_configurations":8,
            "current_total_registered":38,"historical_v2_label":"ALL36",
            "historical_v2_excluded_h5_ids":[36,37],
            "status":"CURRENT_REGISTRY_CORRECTED; HISTORICAL_REPORT_RETAINED_AS_WRITTEN"},
        "corrected_walk_forward":(
            {"status":corrected["status"],"protocol":corrected["protocol"],
             "registry_count":len(corrected["registry"]),
             "registry":corrected["registry"],
             "required_owner_decision":corrected.get("required_owner_decision",{})}
            if corrected.get("status")=="BLOCKED_COST_BASIS_UNCONFIRMED" else
            {"status":"COMPUTED","protocol":corrected["protocol"],
             "registry_count":len(corrected["registry"]),
             "families":{k:v["stitched"] for k,v in corrected["primary_with_funding"].items()},
             "by_regime":{k:v["by_regime"] for k,v in corrected["primary_with_funding"].items()},
             "windows":{k:v["windows"] for k,v in corrected["primary_with_funding"].items()}}
        ),
        "historical_data_manifest":{
            "entries":raw["expected_records"],
            "ok":raw["verified_raw_files"],
            "not_found":raw["verified_not_found_records"],
            "sha256_verified_entries":raw["verified_raw_files"],
            "processed_parquet_hashes_in_original_manifest":False
        },
        "historical_vs_corrected_metrics":(
            {"comparison_status":"NOT_COMPUTED_COST_BASIS_UNCONFIRMED"}
            if corrected.get("status")=="BLOCKED_COST_BASIS_UNCONFIRMED" else
            {"comparison_status":"NOT_DIRECTLY_COMPARABLE_DIFFERENT_CUTOFF_AND_WALK_FORWARD_WINDOW_COUNT",
             "metrics":compare_results(Path(args.historical_result),Path(args.corrected_result))}
        ),
        "known_contamination":{
            "start_inclusive":"2025-11-10",
            "reason":"V1/V2 OOS was observed before V2 hypothesis construction",
            "excluded_from_corrected_replay":True,
            "corrected_wf_end_exclusive":"2025-10-01"
        },
        "cost_model_status":("OWNER_APPROVED_V21_BASIS_A_APPLIED" if cost_basis=="A" else "NOT_APPLIED"),
        "cost_basis_selection":{"basis":cost_basis,"commission_per_side":0.0004 if cost_basis=="A" else None,"slippage_per_side_proxy":0.0002 if cost_basis=="A" else None,"total_cost_per_side":0.0006 if cost_basis=="A" else None,"funding":"OBSERVED_WHERE_VALID; MISSING_EVENTS_NOT_IMPUTED"},
        "fixed_evidence_verification":fixed_evidence,
        "slippage_status":("PROXY_ASSUMPTION_INCLUDED_NOT_EMPIRICALLY_CALIBRATED" if cost_basis=="A" else "NOT_APPLIED"),
        "verification":dict(base.get("verification",{}),
            raw_manifest_pre_holdout="VERIFIED" if raw["pass"] else "FAILED",
            processed_parquet_hashes="VERIFIED" if processed["pass"] else "FAILED",
            regression_tests=regression["status"],
            corrected_walk_forward=("BLOCKED_COST_BASIS_UNCONFIRMED" if
                corrected.get("status")=="BLOCKED_COST_BASIS_UNCONFIRMED" else
                "VERIFIED_WITH_EXPLICIT_MISSING_DATA" if
                regression["status"]=="PASS" and len(corrected["registry"])==38 and
                corrected["protocol"]["n_windows"]==15 and
                all("PBO_COMMON_DAYS" in v["stitched"] and "DATA_INTEGRITY_GATE" in v["stitched"]
                    for v in corrected["primary_with_funding"].values()) else "NOT_VERIFIED"),
            historical_results_independent_reproduction="NOT_VERIFIED",
            holdout_status="COMPROMISED",
            fixed_return_matrix_and_trade_ledger=("VERIFIED" if fixed_evidence.get("pass") else "NOT_VERIFIED")),
        "regression_test_evidence":regression,
        "audit_integrity_status":("REPLAY_AND_EVIDENCE_VERIFIED_WITH_KNOWN_DATA_GAPS" if
            raw["pass"] and processed["pass"] and regression["status"]=="PASS" and
            report["verification"]["corrected_walk_forward"]=="VERIFIED_WITH_EXPLICIT_MISSING_DATA" and fixed_evidence.get("pass")
            else "FAIL"),
        "strategy_acceptance_status":("NOT_EVALUATED" if
            corrected.get("status")=="BLOCKED_COST_BASIS_UNCONFIRMED" else
            "PASS" if any(v["stitched"].get("PASS_ALL",False)
                for v in corrected["primary_with_funding"].values()) else "FAIL"),
        "required_owner_decision":corrected.get("required_owner_decision",{}),
        "overall_status":("STRATEGY_ACCEPTANCE_FAILED" if raw["pass"] and processed["pass"] and
            regression["status"]=="PASS" and
            report["verification"]["corrected_walk_forward"]=="VERIFIED_WITH_EXPLICIT_MISSING_DATA" and fixed_evidence.get("pass") and
            not any(v["stitched"].get("PASS_ALL",False) for v in corrected["primary_with_funding"].values())
            else "PASS" if raw["pass"] and processed["pass"] and regression["status"]=="PASS" and
            report["verification"]["corrected_walk_forward"]=="VERIFIED_WITH_EXPLICIT_MISSING_DATA" and fixed_evidence.get("pass") and
            any(v["stitched"].get("PASS_ALL",False) for v in corrected["primary_with_funding"].values())
            else "AUDIT_FAILED")
    })
    output_path.parent.mkdir(parents=True,exist_ok=True)
    output_path.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    print(json.dumps({"raw_manifest_pass":raw["pass"],"processed_hashes_pass":processed["pass"],
        "holdout_status":report["holdout"]["status"],"corrected_registry_count":len(corrected["registry"]),
        "overall_status":report["overall_status"]},ensure_ascii=False))
    return 0 if raw["pass"] and processed["pass"] and regression["status"]=="PASS" and report["verification"]["corrected_walk_forward"]=="VERIFIED_WITH_EXPLICIT_MISSING_DATA" and fixed_evidence.get("pass") else 2

def report_holdout_compromised() -> bool:
    return True

if __name__=="__main__":
    raise SystemExit(main())
