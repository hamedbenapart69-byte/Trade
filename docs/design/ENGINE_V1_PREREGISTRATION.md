# Engine V1 — Pre-registration (2026-12-02)

**Status:** PREREGISTERED, NOT_TESTED. No evaluation has been run on these engines.
**Frozen file:** `docs/design/engine-v1-preregistration.json`  
**SHA-256 at registration:** `bffc05f5c005439a5929ad72bbed780a2146246f8ccfbb610acd5076a7318e49`

## Why this exists
All 38 Lab V3 configurations failed the unchanged gates on corrected stitched OOS (WR>0.5, PF>1.40, PBO<0.40, DSR_Z>1.0). The H4/H5 families were designed after seeing earlier results. This document fixes the next hypotheses *before* any evaluation so that failures cannot be quietly re-tuned.

## Engines (information sources differ from every rejected family)
| ID | Information | Configs |
|---|---|---|
| E1 funding crowding unwind | perpetual funding vs own 30d history | 6 |
| E2 volatility compression → expansion | realised-vol regime + daily trend filter | 4 |
| E3 BTC lead-lag laggard catch-up | cross-asset delay | 4 |

A regime gate may only remove trades; it must beat the ungated engine on identical windows or be discarded.

## Protocol (unchanged gates, added robustness)
- Same 17-window walk-forward, same cost (0.06%/side), same funding convention.
- DSR uses N=52 (38 + 14), declared a lower bound because the global trial count is UNAVAILABLE (F-014).
- Added requirements: PF>1.20 at +0.03%/side stress; no single-regime dependence; top 5% of trades <60% of gross profit; claims limited to the 9-symbol survivor universe.
- The 2026-04..10 period stays COMPROMISED. A clean holdout does not exist; forward shadow (≥90 days and ≥100 closed shadow trades) replaces it.

## Release
`signals_enabled=false` stays until walk-forward PASS, forward PASS and separate owner approval. No result here implies any signal quality.
