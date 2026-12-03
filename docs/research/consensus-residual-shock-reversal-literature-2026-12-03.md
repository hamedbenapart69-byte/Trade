# Conduct a rigorous literature review to identify genuinely distinct…

**Question:** Conduct a rigorous literature review to identify genuinely distinct, falsifiable quantitative strategy mechanisms suitable for a zero-cost public-data cryptocurrency perpetual-futures signal system. Binding constraints: V21.0 rejects and forbids recycling LRT liquidity-sweep/reversion, NMT narrative momentum, and VTM volume-triggered momentum; new research must not be a cosmetic variant. Production universe exactly nine canonical assets including BTC; public data only; no exchange-account keys or trade execution; all trades are manual. Data available or being qualified: 1h OHLCV up to 2y on OKX for nine assets; funding about 30d; OI about 30d (OKX), KuCoin daily OI 30d and 1h OHLCV/funding 7d, with KuCoin 2y hourly OHLCV incomplete. Order-book depth/liquidations and long history of funding/OI are not reliably available. Costs must include commission 0.04% and slippage 0.02%, with one-way vs round-trip ambiguity explicitly sensitivity-tested. Need a research recommendation and pre-registered hypothesis for a distinct mechanism; evaluate cross-sectional residual shock reversal (asset return residual to BTC/common factor), carry/funding dislocation, intraday seasonality, volatility-state transition, and other candidates. For each: mechanism, causal/behavioral rationale, required data and feasibility, specific falsification, leakage/survivorship controls, expected holding horizon, execution feasibility for manual two-leg hedges, regime dependence, multiple-testing risks, and how to test with 6m train/2m OOS/1m step. Use peer-reviewed papers first, identify conflicting findings and publication dates; do not claim a crypto edge from equities/FX evidence. Recommend the smallest experiment with highest information value. Do not use LRT/NMT/VTM as engines, do not relax gates, and do not fabricate data. Return a cited synthesis and exact pre-registration outline.

# **Cross-Sectional Residual Shock Reversal** Is the Highest-Information Distinct Mechanism for a Nine-Asset Public-Data Perp System

The literature supports one genuinely distinct, falsifiable engine that survives your constraints: a **cross-sectional residual shock reversal** on 1h bars, where each asset's return residual to a BTC/common-factor fit is the signal and the trade is a dollar-neutral long-shockers/short-winners pair. Funding-carry and intraday-seasonality candidates are either infeasible on 30 days of funding history or already falsified at your cost level, and volatility-state transition is a conditioning layer rather than a standalone engine.

## Candidate Mechanisms Compared

| Mechanism | Core rationale | Data feasibility | Falsification test | Manual two-leg execution |
|---|---|---|---|---|
| **Residual shock reversal** | Compensated liquidity provision after idiosyncratic shocks | 1h OHLCV, 2y, nine assets — **fully feasible** | Residual IC ≤ 0 net of 12 bp round trip | Feasible: 2 legs, 1–4h hold |
| **Funding/carry dislocation** | Funding anchors perp to spot; extremes mean-revert | **30d funding only** — infeasible for 6m train | Extreme-funding forward return ≈ 0 | Feasible but data-starved |
| **Intraday seasonality** | Session-boundary flow and funding-clock effects | 1h OHLCV feasible | Session rule fails SPA test | Feasible, low turnover |
| **Volatility-state transition** | Vol regimes shift reversal/momentum sign | 1h OHLCV feasible | Regime-conditional edge ≈ unconditional | Conditioning layer, not engine |

Directional mean reversion at short horizons is far stronger and more pervasive in crypto than in US equities: under one matched out-of-sample protocol, **90% of 183 Binance pairs** carry significant directional reversal versus 2.7% of 187 US stocks and ETFs [[1.1]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/). The signal lives in signs, not magnitudes — lag-one autocorrelation is near zero on major coins, yet betting against the previous candle captures most of the effect [[1.2]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/). Critically for your cost gate, the gross edge peaks near **1.3 bp per trade against a 5 bp round-trip cost** [[1.3]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/), which is why the residual (not raw) version and a longer hold are the only defensible framing.

Mean out-of-sample AUC vs. sampling interval ( ± SE across assets, focal panel). The signal is strongest at the highest frequency and decays to no-skill within hours; the class ordering (crypto &gt; FX &gt; US-listed) holds at every horizon. Per-instrument 15-minute values: Table 2. [[1]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/)

*How to read: Each point is the mean out-of-sample AUC across assets at one sampling interval, with standard-error bars. Higher AUC means better directional discrimination; the curve falls toward no-skill as the horizon lengthens.*
**Figure 1:** Reversal signal strength decays with sampling interval

## Why the Alternatives Fail Your Gates

**Funding/carry dislocation** has the strongest theoretical pedigree — perpetuals are not guaranteed to converge to spot, and funding is the anchoring mechanism [[2.1]](https://consensus.app/papers/he-manela-fundamentals-of-perpetual-futures/w:2263012f-b2bd-4b1a-8148-32855f54eb3e/) [[2.2]](https://consensus.app/papers/he-manela-fundamentals-of-perpetual-futures/w:2263012f-b2bd-4b1a-8148-32855f54eb3e/), with deviations from no-arbitrage prices in crypto larger than in traditional currency markets and comoving across currencies [[2.3]](https://consensus.app/papers/he-manela-fundamentals-of-perpetual-futures/w:2263012f-b2bd-4b1a-8148-32855f54eb3e/). But your 30-day funding window cannot support a 6m/2m/1m walk-forward, and the empirical funding-return relation is asymmetric and horizon-dependent rather than linear [[3.1]](https://consensus.app/papers/memon-anklesariadalal-extreme-perpetual-futures-funding-and-subsequent/w:22d91b9b-a211-45d1-be53-7d99d3e49b5b/): extreme negative funding precedes a 0.506% 24h return while extreme positive funding shows no comparable effect [[3.2]](https://consensus.app/papers/memon-anklesariadalal-extreme-perpetual-futures-funding-and-subsequent/w:22d91b9b-a211-45d1-be53-7d99d3e49b5b/) [[3.3]](https://consensus.app/papers/memon-anklesariadalal-extreme-perpetual-futures-funding-and-subsequent/w:22d91b9b-a211-45d1-be53-7d99d3e49b5b/). That asymmetry is a real finding, but it was estimated on seven years of Binance data [[3.4]](https://consensus.app/papers/memon-anklesariadalal-extreme-perpetual-futures-funding-and-subsequent/w:22d91b9b-a211-45d1-be53-7d99d3e49b5b/) — you have 30 days.

**Intraday seasonality** is the weakest candidate. Perpetual futures exhibit u-shaped curves, seasonal effects, and opening effects despite lacking opening and closing hours [[4.1]](https://consensus.app/papers/blasis-webb-arbitrage-contract-design-and-market-structure-in/w:9ac83206-086a-41e3-923d-0a5ebf0bcefe/), and session-split rules do generate higher terminal wealth than buy-and-hold [[5.1]](https://consensus.app/papers/wu-pinsky-on-the-performance-of-lagged-momentum-and-reversal/w:e4eb1cc0-a51a-47fa-8653-a9335fcc6d0c/). However, those differences are **not statistically significant** in paired bootstrap tests, and Hansen's Superior Predictive Ability test does not reject the null after accounting for 300 cutoff–strategy combinations [[5.2]](https://consensus.app/papers/wu-pinsky-on-the-performance-of-lagged-momentum-and-reversal/w:e4eb1cc0-a51a-47fa-8653-a9335fcc6d0c/); a chronological holdout shows the BTC training-selected rule underperforms buy-and-hold [[5.3]](https://consensus.app/papers/wu-pinsky-on-the-performance-of-lagged-momentum-and-reversal/w:e4eb1cc0-a51a-47fa-8653-a9335fcc6d0c/). This is a textbook multiple-testing trap and should be treated as a conditioning variable, not an engine.

**Cross-sectional alpha screening on OHLCV plus funding has already been falsified** at your exact horizon: on ten USDT-margined perps, a naive linear model produced a mean Rank IC of −0.0097 and net Sharpe of −3.22, and even a gradient-boosted ranker with positive IC (+0.0243) destroyed capital with a −95.6% drawdown [[6.1]](https://consensus.app/papers/junior-failure-of-crosssectional-alpha-screening-on/w:edad0c5d-bf77-4955-8811-39957bc38b22/) [[6.2]](https://consensus.app/papers/junior-failure-of-crosssectional-alpha-screening-on/w:edad0c5d-bf77-4955-8811-39957bc38b22/). The authors explicitly reject the hypothesis that OHLCV and funding signals contain exploitable cross-sectional alpha for large-cap crypto perps at an eight-hour horizon [[6.3]](https://consensus.app/papers/junior-failure-of-crosssectional-alpha-screening-on/w:edad0c5d-bf77-4955-8811-39957bc38b22/). Your residual-shock design must therefore differ structurally: it is a **shock-conditioned reversal with a BTC-orthogonalized signal**, not a rank-sorted composite.

## Evidence Coverage Across Candidate Mechanisms

| | 1h OHLCV | Funding history | Out-of-sample test | Cost-adjusted net | Manual execution |
|---|---|---|---|---|---|
| Residual shock reversal |  |  |  |  |  |
| Funding carry |  |  |  |  |  |
| Intraday seasonality |  |  |  |  |  |
| Volatility transition |  |  |  |  |  |
| Cross-sectional ranking |  |  |  |  |  |

The most striking gap is that **no retrieved study tests residual-to-BTC shock reversal on a nine-asset universe with realistic 12 bp round-trip costs** — the closest evidence is the 15-minute reversal measurement, which is gross-cost-bounded and single-exchange [[1.4]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/), and the statistical-arbitrage literature, which uses 4-hour bars and 67 assets with a 0.05% fee assumption [[7.1]](https://consensus.app/papers/lee-chang-an-endtoend-deep-learning-model-for/w:1ec80bdd-8212-4c02-b40c-e49153c5cb77/) [[7.2]](https://consensus.app/papers/lee-chang-an-endtoend-deep-learning-model-for/w:1ec80bdd-8212-4c02-b40c-e49153c5cb77/). The gap persists because most crypto factor work either assumes institutional execution or ignores funding alignment entirely. A second gap: funding-carry studies rely on multi-year samples [[8.1]](https://consensus.app/papers/pindza-centralized–decentralized-exchange-funding-rate/w:ea546234-cb8f-4b7e-af79-d1f23d4e049f/), so the 30-day regime you can observe is essentially untested.

## Pre-Registration Outline

The smallest highest-information experiment is a **single pre-registered residual-shock reversal test** on nine assets, 1h bars, with a frozen specification and one OOS pass.

1. **Hypothesis (H1).** Assets whose 1h return residual to a rolling BTC-factor regression is in the bottom decile subsequently outperform those in the top decile over a 1–4h hold, net of 12 bp round-trip cost.
2. **Signal construction.** Fit `r_i,t = α + β·r_BTC,t + ε_i,t` on a trailing 168h window; rank ε_i,t cross-sectionally; long bottom decile, short top decile, dollar-neutral.
3. **Walk-forward.** 6m train / 2m OOS / 1m step, purged with a 4h embargo to prevent overlap leakage [[9.1]](https://consensus.app/papers/bieganowski-ślepaczuk-explainable-patterns-in-cryptocurrency/w:6abff35e-c0c8-4d85-b210-52bb2e4fadc3/).
4. **Primary metric.** Net Sharpe and mean net return per round trip; report both one-way (6 bp) and round-trip (12 bp) cost scenarios explicitly.
5. **Falsification.** Reject H1 if OOS net mean return per trade ≤ 0, or if the residual IC is indistinguishable from a sign-randomized surrogate null [[1.5]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/).
6. **Leakage controls.** Point-in-time availability masking, no unfinished bars, funding aligned by availability time [[10.1]](https://consensus.app/papers/zeng-yang-pointintime-audit-before-alpha-publicarchive/w:4557654f-ac4a-4be3-b103-0c988708d683/) [[10.2]](https://consensus.app/papers/zeng-yang-pointintime-audit-before-alpha-publicarchive/w:4557654f-ac4a-4be3-b103-0c988708d683/); freeze the specification before the single OOS pass.
7. **Multiple-testing budget.** Pre-commit to ≤ 6 specifications (2 hold horizons × 3 decile cutoffs); apply Benjamini–Hochberg at q = 0.05 [[1.6]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/).

Two design cautions are non-negotiable. First, **cost realism dominates**: fee-only and zero-cost backtests materially inflate apparent performance relative to fully costed runs with funding and slippage [[11.1]](https://consensus.app/papers/deng-autoquant-an-auditable-expertsystem-framework-for/w:eda37667-8342-4be2-b348-7995cda5839b/), and two-stage screening more often surfaces lower-drawdown alternatives than higher returns [[11.2]](https://consensus.app/papers/deng-autoquant-an-auditable-expertsystem-framework-for/w:eda37667-8342-4be2-b348-7995cda5839b/). Second, **audit before alpha**: a point-in-time audit of public perp archives reduced mean false passes from 0.2910 to 0.0625 across null-signal paths [[10.3]](https://consensus.app/papers/zeng-yang-pointintime-audit-before-alpha-publicarchive/w:4557654f-ac4a-4be3-b103-0c988708d683/), and in a one-time holdout all evaluated runs had positive IC but **negative net Sharpe under primary costs** [[10.4]](https://consensus.app/papers/zeng-yang-pointintime-audit-before-alpha-publicarchive/w:4557654f-ac4a-4be3-b103-0c988708d683/) — a scoped negative result you should expect and pre-commit to reporting.

Retired exact-grid and revised masked-core availability (different sample definitions); the dashed line marks the 365-day admission gate [[10]](https://consensus.app/papers/zeng-yang-pointintime-audit-before-alpha-publicarchive/w:4557654f-ac4a-4be3-b103-0c988708d683/)

*How to read: Two horizontal bars show how many complete days each data-admission rule retained; the dashed vertical line marks the 365-day minimum gate. Bars to the right of the line pass admission.*
**Figure 2:** Point-in-time data availability under strict versus revised admission rules

## Regime Dependence and Execution Reality

Reversal strength is regime-sensitive: the crypto-versus-equity gap held in 24 of 24 coin-years from 2021–2026 [[1.5]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/), but the six-month holdout confirms survival, not stationarity [[1.7]](https://consensus.app/papers/kitron-wengrowicz-shorthorizon-mean-reversion-in-cryptocurrency/w:519e4275-b21c-40d2-9dfc-3a2ae2c3c7d4/). Volatility regimes dominate liquidation hazard and interact with leverage [[8.2]](https://consensus.app/papers/pindza-centralized–decentralized-exchange-funding-rate/w:ea546234-cb8f-4b7e-af79-d1f23d4e049f/), so a volatility-state filter belongs as a **conditioning layer** on the reversal engine, not as a separate strategy. For manual execution, a dollar-neutral two-leg pair on nine liquid assets is operationally tractable at 1–4h holds, but the delta-neutral structure's protection against directional moves [[8.1]](https://consensus.app/papers/pindza-centralized–decentralized-exchange-funding-rate/w:ea546234-cb8f-4b7e-af79-d1f23d4e049f/) does not protect against funding-spread compression or imperfect cross-venue hedging [[8.3]](https://consensus.app/papers/pindza-centralized–decentralized-exchange-funding-rate/w:ea546234-cb8f-4b7e-af79-d1f23d4e049f/). Finally, treat any positive result skeptically: across the examined public record, no general architecture is shown to deliver persistent, cross-regime, capacity-aware net alpha [[12.1]](https://consensus.app/papers/zhu-cai-artificial-intelligence-in-equity-and-crypto/w:b259e677-8b5d-436c-b887-bd1d1ee871e1/), and technical capability is not evidence of investment profitability [[12.2]](https://consensus.app/papers/zhu-cai-artificial-intelligence-in-equity-and-crypto/w:b259e677-8b5d-436c-b887-bd1d1ee871e1/).

**Recommendation:** run the residual-shock reversal experiment above as the sole new engine. It is distinct from LRT/NMT/VTM (it trades a BTC-orthogonalized idiosyncratic shock, not a liquidity sweep, narrative, or volume trigger), it is fully feasible on your 2y OKX 1h data, and its falsification is a single clean OOS pass. Defer funding-carry until you have ≥6 months of funding history, and treat intraday seasonality and volatility transition as conditioning variables only.
 
_These search results were found and analyzed using Consensus, an AI-powered search engine for research. Try it at https://consensus.app. © 2026 Consensus NLP, Inc. Personal, non-commercial use only; redistribution requires copyright holders’ consent._
 
## References
 
`1.` Kitron NA, Wengrowicz JM. Short-horizon mean reversion in cryptocurrency markets: a matched cross-market measurement. *arXiv.* 2026. doi:10.48550/arxiv.2608.21888
 
> [1.1] At 15-minute horizons, directional mean reversion is far stronger and more pervasive in cryptocurrency markets than in US equities: scored under one matched, strictly out-of-sample protocol, 90% of 183 Binance pairs carry significant directional reversal against 2.7% of 187 US stocks and ETFs, in every focal coin-year since 2021. (Abstract)
 
> [1.2] The signal lives in signs, not magnitudes: lag-one return autocorrelation is near zero on the major coins, yet simply betting against the previous candle captures most of the effect. (Abstract)
 
> [1.3] The gross edge peaks near 1.3 bp per trade against a 5 bp round-trip cost: large enough to detect, too small to clear benchmark spot capture costs. (Abstract)
 
> [1.4] Limitations and falsification The wide crypto cross-section is single-exchange and 14 months long, and even the ex-ante specification conditions on pairs surviving to the download date (§3); the focal coins replicate across venues and years. (Discussion)
 
> [1.5] 002 | | Bid-ask bounce | quote-midprice bars (bid/ask average) | unchanged (BTC 0.529, ETH 0.537) | | Return convention | close-to-close, VWAP variants | identical to third decimal | | Quarter-hour clock effects | bars rebuilt at + 1 /+ 2 /+ 5 /+ 7min offsets (focal coins, 1 s data) | 𝑅 strongly negative at every offset | | Pipeline manufacture | shuffled labels, all 370 assets | 0/370 significant after FDR | | Magnitude structure | sign-randomized surrogates, | 𝑟 | path fixed | 0/14 significant; crypto mean 0.496 | | Regime dependence | per-year walk-forward 2021-2026 | 24/24 coin-years significant | | Sample-tuned choices | frozen pipeline on post-sample 2026-02-2026-08 data | gap + 0 . (Results)
 
> [1.6] 0033; per-asset conjunction 𝑝 ∩ = max ( 𝑝 constr , 𝑝 free ) ; Benjamini-Hochberg FDR at 𝑞 = 0 . (Methods)
 
> [1.7] The six-month holdout is one window: it confirms survival, not stationarity, and extending it as data accrue costs nothing but time. (Discussion)
 
`2.` He S, Manela A, Ross O, Von Wachter V. Fundamentals of Perpetual Futures. *SSRN Electronic Journal.* 2022. doi:10.2139/ssrn.4301150
 
> [2.1] Unlike fixed-maturity futures, perpetuals are not guaranteed to converge to the spot price. (Abstract)
 
> [2.2] To minimize the gap between perpetual and spot prices, long investors periodically pay shorts a funding rate proportional to this difference. (Abstract)
 
> [2.3] Empirically, deviations from these prices in crypto are larger than in traditional currency markets, comove across currencies, and diminish over time. (Abstract)
 
`3.` Memon H, Anklesaria-Dalal K, Mishra R. Extreme Perpetual Futures Funding and Subsequent Bitcoin Returns: Intraday Evidence from Binance. *Advanced International Journal of Multidisciplinary Research.* 2026;4. doi:10.62127/aijmr.2026.v04i04.1493
 
> [3.1] The evidence suggests that funding-rate information is nonlinear, asymmetric and horizon dependent rather than adequately represented by a simple linear relation between funding and future returns. (Abstract)
 
> [3.2] The main result is concentrated in the negative tail: extreme negative funding is followed by an average 24-hour Bitcoin return of 0.506%, significant under t, Wilcoxon and directional-frequency tests and robust to false-discovery-rate adjustment. (Abstract)
 
> [3.3] Extreme positive funding does not exhibit a comparable 24-hour effect. (Abstract)
 
> [3.4] Binance BTCUSDT perpetual funding observations from 10 September 2019 to 10 August 2026 are aligned with Binance BTCUSDT spot prices sampled at 15-minute frequency. (Abstract)
 
`4.` De Blasis R, Webb A. Arbitrage, contract design, and market structure in Bitcoin futures markets. *Journal of Futures Markets.* 2022;42:492-524. doi:10.1002/fut.22305
 
> [4.1] We find perpetual futures exhibit multiple “u‐shaped” curves, seasonal effects, and opening effects despite lacking opening and closing hours. (Abstract)
 
`5.` Wu Z, Pinsky E. On the Performance of Lagged Momentum and Reversal Strategies Across Daytime and Overnight Sessions in Bitcoin and Ethereum Cryptocurrencies. *Journal of risk and financial management.* 2026;19:692-692. doi:10.3390/jrfm19090692
 
> [5.1] The selected rules generate higher realized terminal wealth and more favorable drawdown and Sharpe-ratio outcomes than buy-and-hold along the observed full-sample path. (Abstract)
 
> [5.2] These realized differences, however, are not statistically significant in paired bootstrap tests, and Hansen’s Superior Predictive Ability test does not reject the null after accounting for the search over 300 cutoff–strategy combinations. (Abstract)
 
> [5.3] A chronological holdout exercise, in which selection uses only 2016–2020 and evaluation uses 2021–2025, further shows that the ETH rule persists, but the BTC training-selected rule underperforms buy-and-hold. (Abstract)
 
`6.` Fayez A. Failure of Cross-Sectional Alpha Screening on Cryptocurrency Perpetual Futures: A Quantitative Post-Mortem Using OHLCV and Funding Rate Signals. *SSRN Electronic Journal.* 2026. doi:10.2139/ssrn.6701738
 
> [6.1] The naive linear model (Model A), which contains no estimated parameters and serves as an honest alpha detector, produces a mean Rank Information Coefficient of-0.0097 (t =-1.54) and a net Sharpe ratio of-3.22. (Abstract)
 
> [6.2] The gradient-boosted ranker (Model C) achieves a weakly positive IC of +0.0243 (t = 3.55), yet still destroys capital (net Sharpe =-2.91, maximum drawdown =-95.6%). (Abstract)
 
> [6.3] The evidence compels rejection of the hypothesis that the employed OHLCV and funding rate signals contain exploitable crosssectional alpha for large-cap crypto perpetual futures at an eight-hour horizon. (Abstract)
 
`7.` Lee H, Chang W. An End-to-End Deep Learning Model for Clustering-Based Statistical Arbitrage. *IEEE Access.* 2026;14:47301-47318. doi:10.1109/access.2026.3678064
 
> [7.1] Following prior research that demonstrated the effectiveness of intraday statistical arbitrage in the cryptocurrency market [16], [18], we utilized 4-hour interval data. (Methods)
 
> [7.2] The Binance futures market offers trading fees of 0.03% for makers and 0.05% for takers, and we set the transaction fee to c = 0.05% for experiments to ensure a conservative assessment of trading performance. (Methods)
 
`8.` Pindza E. Centralized–decentralized exchange funding rate arbitrage as a basis trade: risk decomposition, stress testing, and portfolio construction under venue uncertainty. *Digital Finance.* 2026;8:48. doi:10.1007/s42521-026-00213-3
 
> [8.1] The sample period captures several distinct market regimes, including the latestage bull market of early 2021, the May 2021 crash that saw Bitcoin decline over 50% from its peak, the extended bear market of 2022 punctuated by the FTX exchange collapse in November, the recovery period of 2023, and the renewed bull market of 2024 driven by ETF approvals. (Methods)
 
> [8.2] Funding and residual market risk account for the largest variance shares, leverage and volatility regime dominate liquidation hazard, and stress tests show that counterparty-risk episodes are more damaging than purely directional price crashes. (Abstract)
 
> [8.3] Funding rate arbitrage between centralized and decentralized cryptocurrency exchanges is often described as a low-risk carry strategy, but this description is incomplete because the trade can fail through funding-spread compression, imperfect cross-venue hedging, execution frictions, forced liquidation, and settlement or smart-contract disruption. (Abstract)
 
`9.` Bieganowski B, Ślepaczuk R. Explainable Patterns in Cryptocurrency Microstructure. *arXiv.* 2026. doi:10.48550/arxiv.2602.00776
 
> [9.1] To further mitigate overlapping information between training and test sets, combinatorial purged cross-validation methods have been introduced, explicitly accounting for the non-IID nature of financial returns [8]. (Introduction)
 
`10.` Zeng B, Yang J, Han P, He K. Point-in-Time Audit Before Alpha: Public-Archive Availability and a Negative Matched-Budget Study on BTC Perpetual Futures. *arXiv.* 2026;abs/2608.25348. doi:10.48550/arxiv.2608.25348
 
> [10.1] A valid study must therefore establish not only what an observation represents, but when it could have been used. (Introduction)
 
> [10.2] The revised core consists of trade, mark, index, and realized funding aligned by availability time; OI is optional because its publication time is unverified. (Introduction)
 
> [10.3] Across ten null-signal paths, full auditing reduced mean false passes from 0.2910 to 0.0625 (78.5%; paired path-bootstrap difference -0.2285, 95% interval [-0.2595, -0.2012]). (Abstract)
 
> [10.4] In the one-time historical holdout, all evaluated runs had positive IC but negative net Sharpe under primary costs. (Abstract)
 
`11.` Deng K. AutoQuant: An auditable expert-system framework for execution-constrained auto-tuning in cryptocurrency perpetual futures. *Expert Systems with Applications.* 2026;333:133924-133924. doi:10.1016/j.eswa.2026.133924
 
> [11.1] Empirically, fee-only and zero-cost backtests materially inflate apparent performance relative to fully costed runs with funding and slippage. (Abstract)
 
> [11.2] Two-stage screening does not guarantee higher returns; in the BTC anchor case and several replications, it more often surfaces lower-drawdown or less extreme alternatives under identical strict semantics. (Abstract)
 
`12.` Zhu L, Cai M. Artificial Intelligence in Equity and Crypto Markets: Progress, Profitability Evidence, and the Limits of Automated Investing. *arXiv.* 2026;abs/2609.04917. doi:10.48550/arxiv.2609.04917
 
> [12.1] Within the public evidence examined here, no general AI architecture is shown to deliver persistent, cross-regime, capacity-aware net alpha. (Abstract)
 
> [12.2] Technical capability, however, is not evidence of investment profitability. (Abstract)
