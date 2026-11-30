# CFSS Quant Research Lab — RESEARCH_ONLY

This lane is deliberately independent of the Stage 2 market-wide provider-federation gate. It uses only public OKX perpetual OHLCV for the owner-pinned nine symbols and cannot mark Stage 2 PASS, enable a production engine, or send trading signals.

## Separation of gates

- Stage 2 production/data-federation gate remains unchanged. It still requires two independent, fresh, eligible market-wide reference providers, exact nine-asset matching, field-level provenance, and L1/L2/L3 acceptance. CoinMarketCap and Coinranking are optional candidates, not indispensable dependencies; they are not counted without real authenticated access and verified eligibility.
- Research gate is independent. It requires immutable preregistration, live OKX public OHLCV, data-quality PASS for all nine instruments, and research-only backtest artifacts. It does not assert user eligibility for OKX or any other provider; production eligibility remains a separate policy decision.

## Commands

1. python -m research.lab.cli preregister
2. python -m research.lab.cli fetch --days 730
3. python -m research.lab.cli run

The fetch command uses OKX public /api/v5/market/candles and /api/v5/market/history-candles endpoints. Official OKX documentation states public market-data endpoints do not require authentication and describes history-candle pagination and candle-completion flags. Source: https://www.okx.com/docs-v5/en/.

## Current model

Ichimoku Tenkan/Kijun and cloud alignment, 4H/1D confirmation, 7-day cross-sectional relative-strength ranking, quote-volume expansion, and BTC EMA50/EMA200 regime context. The current research execution proxy enters at the next bar open and exits at that bar close. It deducts 0.12% round-trip cost (0.04% fee + 0.02% slippage per side). Funding is explicitly UNAVAILABLE and not included; no fully net perpetual PnL claim is permitted.

All artifacts carry RESEARCH_ONLY. No result can be promoted into production without a separate stage and validation gate.
