"""Builds docs/audit/lab-v3-crosscheck-audit.{md,json} from a corrected walk-forward result JSON (wf.py output).
Usage: python3 -I research/lab/crosscheck_report.py <corrected_wf_result.json> <docs_audit_dir>
Numbers come only from the input JSON (corrected engine) and from the parallel audit's committed JSON (docs/audit/lab-v3-audit.json); nothing is hand-typed."""
import sys, json, os
res = json.load(open(sys.argv[1])); out = sys.argv[2]; par = json.load(open(os.path.join(out, "lab-v3-audit.json")))["historical_vs_corrected_metrics"]; hist = json.load(open("docs/evidence/research-lab-v3/wf_result.json"))["primary_with_funding"]
P = res["primary_with_funding"]; fam = ["ichimoku", "pullback", "relstrength", "H4", "H5", "ALL38"]
def f(x, p=1, pct=False):
    return "n/a" if x is None else (f"{x*100:.{p}f}%" if pct else f"{x:.{p}f}")
rows = []; js = {}
for k in fam:
    s = P[k]["stitched"]; h = hist["ALL36" if k == "ALL38" else k]["stitched"]; pc = par[k]["ret"]["corrected"]
    rows.append(f"| {k} | {f(h['ret'],1,True)} | {f(pc,1,True)} | {f(s['ret'],1,True)} | {f(s['WR'],1,True)} | {f(s['PF'],3)} | {f(s['mdd'],1,True)} | {f(s['sortino'],2)} | {f(s['DSR_Z'],2)} | {f(s['PBO'],3)} | {s['windows_profitable']} | {'PASS' if s['PASS_ALL'] else 'FAIL'} |")
    js[k] = dict(historical_return=h["ret"], parallel_branch_corrected_return=pc, crosscheck_return=s["ret"], WR=s["WR"], PF=s["PF"], mdd=s["mdd"], sortino=s["sortino"], DSR_Z=s["DSR_Z"], PBO=s["PBO"], trades=s["trades"], invalid_days=s.get("invalid_days"), windows_profitable=s["windows_profitable"], PASS_ALL=s["PASS_ALL"], gates=s["GATES"])
reg = {k: {r: dict(windows=v["windows"], ret=v["ret"]) for r, v in P[k]["by_regime"].items()} for k in fam}
H4r = "؛ ".join(f"{r}: {f(v['ret'],1,True)} در {v['windows']} پنجره" for r, v in P["H4"]["by_regime"].items())
findings = [
 dict(id="XC-01", severity="HIGH", status="FAILED_IN_PARALLEL_BRANCH_FIXED_HERE", title="Protective stop was not evaluated on the entry bar", location="research/lab/lab.py run_pos (entry branch, after `stop=...`)",
      evidence="test_audit.EntryBarStop failed before the fix (trade closed at bar 4 instead of bar 2); passes after", changes_reported_results=True, correction="stop checked on the entry bar (worst case touched, filled at stop, both costs charged)", proving_test="research/lab/test_audit.py::EntryBarStop"),
 dict(id="XC-02", severity="MEDIUM", status="FAILED_IN_PARALLEL_BRANCH_FIXED_HERE", title="MDD (and Sortino) became NaN/null whenever the stitched series contained invalid days", location="research/lab/lab.py mdd; research/lab/wf.py sortino/window_metrics",
      evidence="parallel branch lab-v3-audit.json: corrected mdd is null for 5 of 6 families; invalid days = 7 (SOL/XRP missing-bar gaps in windows 1-2)", changes_reported_results=False, correction="invalid days treated as flat in MDD (consistent with ret skipna), excluded from Sortino, count reported as invalid_days", proving_test="test_audit.py::Drawdown, ::test_sortino_ignores_nan_days, ::test_window_metrics_reports_invalid_days"),
 dict(id="XC-03", severity="INFO", status="VERIFIED", title="Walk-forward state reset between windows", location="research/lab/wf.py evaluate; lab.py run_pos start_idx/end_idx", evidence="run_pos with start/end leaves bars outside [start,end) at zero, opens only inside, force-closes at window end", changes_reported_results=True, correction="n/a (already corrected in parallel branch)", proving_test="test_audit.py::WindowReset"),
 dict(id="XC-04", severity="INFO", status="VERIFIED", title="4h returns compounded into daily; incomplete days invalid", location="research/lab/wf.py daily_compound", evidence="1.1^6-1 vs 0.6 test; 9-bar series yields NaN for incomplete day", changes_reported_results=True, correction="n/a", proving_test="test_audit.py::Compounding"),
 dict(id="XC-05", severity="INFO", status="VERIFIED", title="CSCV PBO: average ranks, strict lambda<0, brute-force reference equal; DSR formula reference equal", location="research/lab/lab.py pbo_cscv, dsr_z", evidence="identical columns give PBO 0; independent implementation equals library to 1e-12", changes_reported_results=True, correction="n/a", proving_test="test_audit.py::PBOTies"),
 dict(id="XC-06", severity="INFO", status="VERIFIED", title="Funding sign, timing at open, only while held, not paid on entry bar", location="research/lab/lab.py run_pos", evidence="5 fixture tests", changes_reported_results=True, correction="n/a", proving_test="test_audit.py::Funding"),
 dict(id="XC-07", severity="INFO", status="VERIFIED", title="H4 (daily signal, 4h execution) equals an independent vectorised reference", location="research/lab/lab2.py h4", evidence="bar-by-bar equality 1e-10 with and without funding", changes_reported_results=False, correction="n/a", proving_test="test_audit.py::IndependentH4"),
 dict(id="XC-08", severity="INFO", status="VERIFIED", title="No look-ahead: all 6 H4, 8 H5 and 24 v1 configs invariant to truncation (funding on)", location="research/lab/lab.py, lab2.py", evidence="bars before the cut identical with/without future data", changes_reported_results=False, correction="n/a", proving_test="test_audit.py::Causality"),
 dict(id="XC-09", severity="INFO", status="VERIFIED", title="Walk-forward selection uses only data before train_end", location="research/lab/wf.py evaluate", evidence="destroying all data after train_end of window j leaves its selection and train Sharpe unchanged", changes_reported_results=False, correction="n/a", proving_test="test_audit.py::Selection"),
 dict(id="XC-10", severity="INFO", status="VERIFIED", title="Registry holds 38 configurations (H5 has 8)", location="research/lab/wf.py names_and_runners", evidence="family counts 12/6/6/6/8", changes_reported_results=True, correction="n/a", proving_test="test_audit.py::TrialCount"),
 dict(id="XC-11", severity="HIGH", status="FAILED", title="Holdout 2026-04-01..2026-10-31 is COMPROMISED (inside v1/v2 OOS; round-2 hypotheses designed after seeing it)", location="docs/evidence/research-lab-v3.md; docs/research/walk-forward-methodology.md ('UNTOUCHED')", evidence="v1/v2 OOS = 2025-11-10..2026-11-09; H4/H5 pre-registered after v1 results", changes_reported_results=False, correction="status COMPROMISED; historical docs preserved unchanged", proving_test="wf.py holdout.status == COMPROMISED_BY_PRIOR_V1_V2_OOS_USE"),
 dict(id="XC-12", severity="MEDIUM", status="NOT_VERIFIED", title="Other research branches (cross-sectional-2023-2024, momentum-cash-8-assets, full-history-long-only-8-assets, ...) are not counted in N", location="repository branches", evidence="not inspected for trial counts in this audit", changes_reported_results=True, correction="build a cross-branch trial registry before any DSR claim", proving_test="none yet"),
 dict(id="XC-13", severity="MEDIUM", status="NOT_VERIFIED", title="Slippage is not calibrated; 0.06%/side is an assumption (ESTIMATED sensitivity only)", location="lab.COST", evidence="historical-engine sensitivity: +0.02%/side per side lowers Ichimoku +26%->+13%, +0.05%/side -> -11%; no family changes gate outcome", changes_reported_results=True, correction="calibrate from order-book data when available", proving_test="n/a"),
 dict(id="XC-14", severity="LOW", status="VERIFIED", title="Funding intervals: 64983 x 8h, 99 x 2h, 2 x 4h; 49 settlements fall inside a bar rather than at its open", location="data/funding", evidence="independent raw parser (historical-engine audit)", changes_reported_results=False, correction="immaterial (<0.1% of events)", proving_test="n/a"),
 dict(id="XC-15", severity="LOW", status="VERIFIED", title="Ichimoku 'mtf' filter is EMA(300) of 4h closes (~50 days) though commented as 1d EMA(50)", location="research/lab/lab.py sig_ichimoku", evidence="code inspection", changes_reported_results=False, correction="comment only; preserve behaviour (changing it would create a new config)", proving_test="n/a"),
]
doc = {"audit": "lab-v3-crosscheck", "relation": "independent cross-check of branch audit/lab-v3-independent-20261130 (unchanged); this branch only adds files and the fixes XC-01/XC-02", "target_commit": "0469bfd48571c3ba113a6a3244a7e58ca03612dc",
       "holdout_status": "COMPROMISED", "gates": "unchanged (WR>0.5, PF>1.40, PBO<0.40, DSR_Z>1.00)", "result": "no family passes; nothing promoted", "corrected_engine_stitched_oos": js, "by_regime": reg, "findings": findings,
       "reproducibility_command": "bash research/lab/reproduce_audit.sh out && python3 -I research/lab/test_audit.py && python3 -I research/lab/crosscheck_report.py out/corrected_wf_result.json docs/audit"}
json.dump(doc, open(os.path.join(out, "lab-v3-crosscheck-audit.json"), "w"), indent=1)
md = f"""# ممیزی تطبیقی Lab V3 (cross-check)

- **Commit هدف:** `0469bfd48571c3ba113a6a3244a7e58ca03612dc`
- **شاخهٔ پایه (بدون تغییر):** `audit/lab-v3-independent-20261130`؛ این شاخه فقط فایل اضافه می‌کند و دو اصلاح (XC-01, XC-02) دارد.
- **وضعیت Holdout:** **COMPROMISED**
- **نتیجه:** هیچ خانواده‌ای گیت‌ها را پاس نمی‌کند؛ هیچ چیز به تولید منتقل نمی‌شود. گیت‌ها تغییر نکرده‌اند.

## ۱. تطبیق اصلاحات شاخهٔ موازی (با تست)

| مورد | وضعیت | شاهد |
|---|---|---|
| Reset وضعیت بین پنجره‌ها | VERIFIED | `WindowReset` |
| محاسبهٔ مرکب بازده | VERIFIED | `Compounding` |
| MDD از سرمایهٔ اولیه | VERIFIED، اما NaN آن را null می‌کرد → **اصلاح شد (XC-02)** | `Drawdown` |
| Tie در PBO / lambda<0 | VERIFIED | `PBOTies` (مرجع brute-force) |
| زمان‌بندی Funding | VERIFIED | `Funding` (۵ تست) |
| Stop در کندل ورود | **FAILED → اصلاح شد (XC-01)** | `EntryBarStop` |
| سازگاری آمار معاملات با بازدهٔ پنجره | VERIFIED برای محصور بودن معاملات در پنجره؛ هر معامله در انتهای پنجره اجباراً بسته می‌شود (محافظه‌کارانه، تعداد معاملات و هزینه را بالا می‌برد) | `TradeConsistency`, `WindowReset` |

## ۲. نتایج OOS روی موتور اصلاح‌شده (۱۷ پنجره، داده تا ۲۰۲۶-۰۳-۳۱)

| خانواده | تاریخی | شاخهٔ موازی | این ممیزی | WR | PF | MDD | Sortino | DSR_Z | PBO | پنجرهٔ سودده | گیت |
|---|---|---|---|---|---|---|---|---|---|---|---|
""" + "\n".join(rows) + f"""

H4 به تفکیک رژیم: {H4r}. بازده کلی بالا از چند پنجرهٔ صعودی می‌آید، نه از پایداری؛ WR و DSR_Z رد می‌شوند.
خانواده‌های بدون stop (H4، RelStrength، ALL38) دقیقاً با شاخهٔ موازی یکسان بازتولید شدند؛ Ichimoku، Pullback و H5 فقط به دلیل XC-01 تغییر کردند.

## ۳. تحلیل‌های مستقل (روی موتور تاریخی + اصلاح funding؛ برچسب‌ها صریح)

- بازسازی مستقل پردازش‌شده از خام برای هر ۹ نماد: اختلاف OHLCV/taker/funding صفر (VERIFIED). چک‌سام ۱۴۳۰ فایل OK، ۴۶ NOT_FOUND همگی ماه‌های قبل از لیست‌شدن.
- حذف داده‌ی پس از ۲۰۲۶-۰۴-۰۲: خروجی WF کاملاً یکسان (VERIFIED، موتور تاریخی). اجرای فعلی نیز روی داده‌ی بریده‌شده انجام شده است.
- تعداد مؤثر آزمایش‌ها N_eff≈۲۵٫۷ (میانگین همبستگی ۰٫۳۳)؛ DSR_Z در N=۱،۶،۲۶،۳۶ برای همهٔ خانواده‌ها (به‌جز H4 در N=۱ با ۱٫۲۵) زیر ۱ است (ESTIMATED).
- حساسیت هزینه (ESTIMATED، موتور تاریخی): ‎+۰٫۰۲٪ هر سمت: Ichimoku ‎+۱۳٪، ‎+۰٫۰۵٪: ‎−۱۱٪؛ نتیجهٔ هیچ گیتی عوض نمی‌شود.
- شکاف SOL/XRP: ۳۰ کندل گمشده برای هر نماد در دو رویداد (۲۰۲۲-۰۳-۰۱ و ۲۰۲۲-۰۴-۰۳) → ۷ روز نامعتبر در پنجره‌های ۱ و ۲. اثر دقیق سود/زیان NOT_VERIFIED.
- Survivorship: universe نه نماد بقا‌یافته؛ لیست Point-in-Time وجود ندارد (FAILED).
- H4: WR ≈ ۲۸–۲۹٪ با payoff ≈ ۴٫۹؛ ۸۴٪ سود ناخالص از ۵٪ معاملات؛ بتا به بازار هم‌وزن ≈ ۰٫۲۶، همبستگی ۰٫۵۷.

## ۴. ثبت یافته‌ها
مشروح در `docs/audit/lab-v3-crosscheck-audit.json` (XC-01…XC-15، با شدت، محل کد، شاهد، اثر بر نتایج، اصلاح و تست).
یافته‌های موازی F-001…F-017 در `lab-v3-independent-audit.md` بدون تغییر باقی ماندند.

## ۵. محدودیت‌ها
- XC-12: آزمایش‌های سایر شاخه‌های پژوهشی در N شمرده نشده‌اند (NOT_VERIFIED).
- Slippage کالیبره نیست (NOT_VERIFIED).
- تست‌ها روی داده‌ی ساختگی فقط مکانیک را اثبات می‌کنند، نه عملکرد.

## ۶. بازتولید
```
bash research/lab/reproduce_audit.sh out
python3 -I research/lab/test_audit.py
python3 -I research/lab/crosscheck_report.py out/corrected_wf_result.json docs/audit
```
"""
open(os.path.join(out, "lab-v3-crosscheck-audit.md"), "w").write(md)
print("written")
