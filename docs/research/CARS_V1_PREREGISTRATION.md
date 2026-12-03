# CARS V1 — Pre-Registration
**Research branch:** `research/cars-residual-shock-v1-20261203`  
**Date frozen:** 2026-12-03  
**Status:** PRE-REGISTERED / RESEARCH ONLY / NOT PRODUCTION-ELIGIBLE  
**Evidence companion:** `docs/research/consensus-residual-shock-reversal-literature-2026-12-03.md`

## 1. Strategy identity and anti-recycling declaration

**Name:** Cross-Asset Residual Shock Reversal (CARS).

CARS tests whether an asset-specific return shock, after removing its contemporaneous BTC market-factor exposure, reverses relative to other assets over the next 1–4 hours.

This is not LRT: it does not detect liquidity sweeps, stop runs, order-book imbalance, liquidation pools, or support/resistance zones. It is not NMT: it does not forecast narrative or trend continuation. It is not VTM: it does not use volume-triggered breakouts or momentum continuation. Its tradable object is a cross-sectional, beta-neutral residual spread between two distinct altcoin contracts.

**Why the prior rejections do not directly falsify CARS:** the rejected engines depend on liquidity-event identification, narrative/trend continuation, or volume-triggered continuation. CARS instead tests conditional cross-sectional residual correction after removing BTC common-factor exposure. It remains a mean-reversion hypothesis in the broad statistical sense, so the distinction must be demonstrated by its factor construction, two-leg portfolio, and independent OOS evidence—not by its name.

## 2. Frozen hypothesis

**H1:** At an hourly decision close, among the eight non-BTC production-candidate assets, the asset with the most negative BTC-orthogonalized hourly return residual will outperform the asset with the most positive residual over the next 1–4 hours, after beta-neutral sizing and transaction costs.

The hypothesized mechanism is temporary idiosyncratic overreaction / liquidity provision relative to a common market factor. This mechanism is a research hypothesis, not an established fact.

**Primary falsification:** reject CARS if the primary OOS portfolio has non-positive mean net return after the conservative cost scenario, or fails any V21 statistical gate:
- OOS win rate > 50%
- OOS profit factor > 1.40
- PBO < 0.40
- DSR_Z > 1.00

No threshold will be relaxed.

## 3. Data contract

- Frequency: closed 1-hour bars.
- Research cohort: BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK, AVAX. This is the current nine-asset candidate cohort, not proof that the V21.1 universe-freeze gate has passed.
- BTC is the common-factor benchmark; only the eight non-BTC assets are ranked.
- Required fields: timestamp, open, close, canonical asset ID, venue/instrument identity, source ID, source quality, and closed-bar status.
- Only synchronized observations with all nine assets and BTC present at the decision timestamp are eligible.
- No unfinished candles, synthetic candles, forward-filled prices, or cross-venue contract substitution.
- A provider or universe qualification failure blocks production promotion. Research outputs remain isolated from production.
- Funding is a required cost input for a full acceptance backtest. If historical funding is unavailable or not aligned to settlement timestamps, report fee/slippage-only results as PRELIMINARY and set net EV / final gate status to NOT_CALCULATED. Do not assume funding cost is zero.

**Liquidity and production admission:** the research screen does not silently infer USD liquidity from USDT quote turnover. Before any production promotion, every selected leg must pass the repository's verified USD-notional liquidity gate (>$10M) using a timestamp-aligned, qualified conversion. If verified USD notional is unavailable, the production risk gate must block the candidate. The current nine-asset list remains a candidate cohort until the V21.1 dated universe-freeze evidence is accepted.

## 4. Signal construction

For each non-BTC asset (i) at decision time (t):

1. Compute hourly log returns (r_{i,t} = \ln(C_{i,t}/C_{i,t-1})), and BTC return (r_{B,t}).
2. Estimate (\beta_{i,t}) by OLS with intercept over the **168 immediately preceding valid hourly return pairs**, ending at (t-1). The current return at (t) is excluded from the beta fit.
3. Compute the point-in-time residual (\epsilon_{i,t}=r_{i,t}-\hat\alpha_{i,t}-\hat\beta_{i,t}r_{B,t}).
4. Rank the eight residuals from lowest to highest.
5. For each pre-registered basket size (K \in \{1,2,3\}), select the (K) lowest-residual assets as the long basket and the (K) highest-residual assets as the short basket. No asset may appear on both sides.
6. Let (\bar\beta_L) and (\bar\beta_S) be the equal-weight average beta of the selected long and short baskets. Require both to be finite and strictly positive. Set total long notional (w_L=\bar\beta_S/(\bar\beta_L+\bar\beta_S)) and total short notional (w_S=\bar\beta_L/(\bar\beta_L+\bar\beta_S)). Divide each side's total notional equally across its (K) assets. This makes the portfolio first-order BTC-beta-neutral and normalizes gross notional to 1.
7. If fewer than 168 valid prior return pairs exist for any selected asset, timestamps are misaligned, or either basket's mean beta is non-positive, emit NO_TRADE / INSUFFICIENT_DATA for that timestamp.

No LFS, NSS, liquidity-zone, order-book, funding-extreme, volume-breakout, or narrative score is an input to CARS.

## 5. Frozen experiment grid

Exactly six specifications; no additional parameter search:

| ID | Hold horizon | Assets per side (K) | Role |
|---|---:|---:|---|
| CARS-1 | 1h | 1 | Sensitivity |
| CARS-2 | 1h | 2 | Sensitivity |
| CARS-3 | 1h | 3 | Sensitivity |
| CARS-4 | 4h | 1 | **Primary** |
| CARS-5 | 4h | 2 | Sensitivity |
| CARS-6 | 4h | 3 | Sensitivity |

The primary candidate is frozen as **CARS-4**. Sensitivity variants are included only to expose instability and estimate multiple-testing risk; they must not be searched or selected on OOS results.

## 6. Execution and cost model

- Signal uses the completed candle at (t).
- Entry: next hourly candle Open at (t+1).
- Exit: Open immediately after the specified number of complete holding bars. No same-close fills.
- No overlapping portfolio positions: a new portfolio is not opened until the previous one has exited.
- Report two explicit interpretations of the V21 cost inputs:
  - **Cost-A:** 0.04% commission + 0.02% slippage are total round-trip costs per unit gross notional.
  - **Cost-B (conservative primary):** 0.04% commission + 0.02% slippage are per-side rates, so round-trip cost is doubled.
- Apply costs to both long and short legs, weighted by each leg's notional. No zero-cost result may be called net performance.
- Funding cashflows must be applied for every settlement crossed by a position, using point-in-time funding records and exact contract settlement timestamps. If these are absent, label the backtest PRELIMINARY and do not evaluate final EV or promote.
- No leverage, liquidation simulation, or order execution is claimed by this research experiment.

## 7. Validation protocol

- Walk-forward: 6 months warm-up/train / 2 months OOS / 1 month step.
- All model parameters and the six-specification grid are frozen before the first OOS run.
- OLS beta is updated point-in-time using only the preceding 168 valid return pairs.
- OOS outcomes are never used to tune beta windows, holding horizons, basket sizes, cost assumptions, or sample filters.
- Report each OOS window separately and pooled: trade count, win rate, average win/loss, PF, net return, Sharpe, max drawdown, DSR_Z, PBO, and cost/funding coverage.
- Apply multiple-testing correction across the six frozen specifications; report raw and adjusted p-values. CARS-4 remains the only primary candidate.
- Include sign-randomized and time-block permutation nulls, plus buy-and-hold / BTC-relative baselines.
- Report results by BTC volatility and trend regime as descriptive breakdowns only. No regime filter is added in V1.

## 8. Required evidence and hard stops

A successful compile, unit test, or positive gross return is not a strategy PASS.

CARS remains RESEARCH_ONLY until:
1. The input dataset passes point-in-time, synchronization, completeness, and source-provenance audits.
2. Full cost coverage, including funding settlement cashflows, is available for the evaluated OOS periods.
3. Every V21 statistical gate passes on OOS evidence.
4. Results are stable across OOS windows and not dominated by a few symbols or dates.
5. Multiple-testing correction and DSR/PBO are independently reproducible.
6. A separate risk and manual-signal contract is validated.

If the primary CARS-4 fails, do not tune its thresholds or rename it. Record the specific D-code and follow the V21 SLRP/Innovation Protocol. No actionable signal, Telegram trade alert, or production enablement is permitted from this research branch.

## 9. Self-critique checklist

- Future information used? Must be NO.
- Data leakage? Must be NO.
- Parameters tuned on OOS? Must be NO.
- Fees, slippage and funding included? Funding must be verified; otherwise final gate is NOT_CALCULATED.
- No-signal and missing-data states tested? Must be YES.
- Weakest assumption: BTC beta removes the relevant common market component and residual extremes represent temporary, tradable dislocations rather than permanent information.
- Reproducible from immutable input hashes and exact commit? Must be YES.

**Disposition:** pre-registration only. No edge is claimed. No strategy is enabled.
