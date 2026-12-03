# ADR-0004 — Scope of Reference-Provider Independence

**Date:** 2026-12-03  
**Status:** Accepted for provider-pipeline qualification only  
**Applies to:** CoinPaprika + Coin Metrics market-wide reference prices

## Context

V21.1 requires at least two independent market-wide reference sources for overlapping reference-price fields. Earlier registry logic treated unknown overlap between underlying exchange constituents as proof that the provider pair was not independent. That interpretation conflated three different properties:

1. independence of provider organizations and their data-acquisition/calculation pipelines;
2. overlap between the underlying exchange markets used by those providers;
3. statistical independence of resulting prices or returns.

These properties are not interchangeable.

## Evidence reviewed

- CoinPaprika's official methodology v2.0, effective 2026-08-17, describes direct spot-exchange market collection and a volume-weighted reference price with outlier/confidence filtering: https://coinpaprika.com/methodology
- Coin Metrics' official Hourly Reference Rates methodology v2.9 describes approved constituent exchange markets and volume-weighted median/time-weighted aggregation, and states that Coin Metrics does not rely on third parties to determine the rates: https://coinmetrics.io/wp-content/uploads/2021/05/reference-rates-methodology.pdf

The Coin Metrics method document is dated 2021 and therefore requires periodic revalidation. The evidence supports separate vendor pipelines and distinct calculation methodologies; it does not prove disjoint constituent exchange sets.

## Decision

Treat CoinPaprika and Coin Metrics as **provider-pipeline independent** for market-wide reference-price validation. Do not claim that their underlying exchange constituents are disjoint. Do not claim statistical independence of their prices or returns.

The code must continue to enforce:
- two non-exchange provider classes;
- exact 9/9 unique canonical asset coverage;
- explicit USD/USD comparison;
- timestamp skew <= 300,000 ms;
- finite deviation <= 2.0% as a gross-error sanity bound, not a calibrated threshold;
- source identity and observation timestamps preserved.

## Consequences

- The pair may satisfy the V21.1 requirement for two independent market-wide reference-provider pipelines.
- `underlying_constituent_overlap_status` remains `NOT_VERIFIED`.
- `statistical_independence_status` remains `NOT_CLAIMED`.
- Reference-price comparison is not a substitute for venue-specific derivatives data.
- OHLCV, funding, OI, basis, liquidation, trade and order-book fields retain exact venue/contract/instrument scope unless a separately qualified aggregator supplies a documented cross-venue aggregate.
- No raw provider data is redistributed.
- If either provider changes its methodology or data-acquisition process, the assessment must be re-reviewed and can be revoked.

## Confidence

**Medium-high** for distinct provider-pipeline methodology; **low/unverified** for constituent-market disjointness; **not claimed** for statistical independence.
