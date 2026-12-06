# V21 Stage 2 — Live Provider Federation L1/L2 Integration Evidence

**Disposition:** L1/L2 integration sub-gate PASS; full Stage 2 remains PENDING  
**Branch:** feat/stage8-c10-report-20261206  
**Provider classes exercised:** CoinPaprika and Coin Metrics Community reference-price feeds; OKX public derivatives data  
**Production activation:** disabled

## 1. Runs and exact revisions

Two consecutive successful runs on the provider/data base PR #202:

| Run | Commit | Result |
|---|---|---|
| 47700407166 | 4c16fca0892362a2b0febdc2cc4ae9ceb548076d | PASS |
| 47700892025 | 7c7b12f5d09bf714ee2d1478c4cf12006f70d1dd | PASS |

Two consecutive successful runs on the C10 integration PR #204:

| Run | Commit | Result |
|---|---|---|
| 47699414965 | a5d606670ce799ed71aa83f04967fabe797f7c33 | PASS |
| 47699712730 | a0cf39004cd9ee147f5aa6f2ba3db241fb3c2721 | PASS |

All four runs built the production C++ L1 pipeline and provider-federation targets, ran contract tests, executed the standalone reference probe, restored the shared market-data cache, and ran the real L1 collection path. The PR #202 runs validate the provider/data base independently; the PR #204 runs validate the same data path with the additional C10 contract code present.

## 2. Defect found by real integration

The first integrated L1 run exposed a defect that the standalone provider probe did not cover:

- The standalone probe qualified records through the Provider Capability Registry.
- The real L1 market-reference path constructed equivalent canonical records but did not apply registry qualification before calling the field router.
- Result: all 18 required CoinPaprika/Coin Metrics reference routes were rejected, even though the providers were live and the independent probe passed.

The minimal correction applies the registry-qualification function to each normalized reference record before routing. Optional OKX index diagnostics are excluded from the required two-provider market-wide reference routing count; they remain diagnostic-only and are not promoted to independent reference sources.

This was a real integration failure, not a test-fixture failure.

## 3. Verified L1/L2 sub-gate

Both successful runs verified:

- Exactly 9 candidate instruments in the L1 snapshot.
- CoinPaprika: 9/9 valid and fresh reference observations.
- Coin Metrics Community: 9/9 valid and fresh reference-price observations.
- CoinPaprika also exposes current 24h spot volume and market-cap fields, but those fields have only one qualified source in the current pipeline.
- CoinMarketCap keyless was probed as an optional provider and returned SCHEMA_INVALID_OPTIONAL; it is not counted as a qualified provider.
- Reference federation decision: PASS.
- Required reference-field routes: 18/18 selected.
- Actual L1 pipeline derivative fields: OHLCV, funding, and Open Interest available and routed for all nine candidate instruments.
- No raw L1 OHLCV payload is uploaded by this Stage 2 integration workflow.
- The run summary records only provider IDs, statuses, counts, deviation bounds, and gate results.

## 4. Explicit limitations

The following are deliberately not claimed:

- Underlying constituent overlap between the two aggregators is NOT_VERIFIED.
- Statistical independence of their underlying market inputs is NOT_CLAIMED.
- The reference pair is not an executable venue quote and is not production-eligible as a derivatives feed.
- The current nine names remain a candidate seed; the objective universe freeze is NOT_VERIFIED.
- This workflow does not prove a second independent source for spot-volume history or market-wide liquidity. CoinPaprika is the only qualified source for the current spot-volume/market-cap fields; Coin Metrics is reference-price-only in the current adapter.
- Venue-specific derivatives remain venue/instrument scoped. The live runs used OKX for the observed derivatives fields; KuCoin outage fallback is not proven by these two live runs.
- Telegram delivery is not tested by this PR workflow.
- Main-branch production revalidation is pending.

## 5. SLRP sub-gate record

### Objective
Prove that two qualified non-exchange reference providers are not only independently reachable, but are actually routed by the real C++ L1 pipeline without corrupting venue-specific derivatives scope.

### Acceptance
- Two live reference providers, 9/9 each.
- 18/18 required reference routes selected.
- Nine candidate instruments with required L1 derivative fields available and routed.
- Two consecutive successful integrated workflow runs.
- No signal or order execution enabled.

### v1
The standalone probe passed, but the first real L1 integration run failed: 0/18 reference routes selected. Diagnosis: D3 implementation — registry qualification was missing from the production reference-record construction path.

### Remediation
Applied registry qualification before routing and excluded optional OKX index diagnostics from the required reference-route denominator.

### v1 revalidation
Runs 47699414965 and 47699712730 both PASS. The L1/L2 integration sub-gate is accepted.

### v2/v3
Not built. R11 applies: v1 passed after the demonstrated implementation defect was corrected; no alternative version is justified.

### Active
v1 with the registry-qualification correction.

### Handoff
Complete spot-volume/liquidity provider qualification and universe freeze; then prove L3 Telegram delivery and main-branch revalidation. Full Stage 2 remains pending until those requirements pass.

### Budget
Zero paid services were used. The repository is public, and these validation runs used public GitHub-hosted Actions and public provider endpoints. No paid API, trial entitlement, or exchange credential was used.

## 6. Safety boundary

The provider pair remains reference-only. production_eligible=false remains unchanged. No strategy is activated, no actionable signal is enabled, no exchange account or private trading credential is used, and no order can be executed.
