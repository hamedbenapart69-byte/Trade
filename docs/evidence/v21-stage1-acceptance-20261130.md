# V21 Stage 1 Controlled Acceptance — 2026-11-30

- Acceptance manifest: `signals:cpp_runtime/stage1-acceptance-677-attempt-1.json`
- Acceptance status: `PASS`
- Acceptance workflow run: `46358256967` (run number 677)
- Accepted repository commit: `2fb7b1cb0b1acad6f1590104c040f1304ce5faca`
- Production source-tree SHA256: `2469fe21f1415d9085bd8eb13abf84fe08554b3a6680ee4e6aeab2006e70773a`
- Required consecutive main runs: 2; verified runs: 654 and 677.

## Verified two-run evidence

| Field | Run 654 | Run 677 |
|---|---|---|
| Run ID | `okx-cpp-1795991157066` | `okx-cpp-1796015823003` |
| Repository commit | `2fb7b1cb0b1acad6f1590104c040f1304ce5faca` | `2fb7b1cb0b1acad6f1590104c040f1304ce5faca` |
| Run status | `DATA_DEGRADED` | `DATA_DEGRADED` |
| Selected symbols / target | 9 / 9 | 9 / 9 |
| Telegram outbound | `DELIVERED` | `DELIVERED` |
| Telegram message ID | 124 | 125 |
| Active strategy engines | none | none |

## Acceptance boundary

The V21 Stage 1 acceptance manifest records PASS for the exact-nine C++ L1/L2/L3 reporting and Telegram outbound path. This is a controlled infrastructure acceptance only.

It does **not** mean:
- provider federation has passed;
- the nine-asset universe selection is frozen/validated;
- market data is fully healthy;
- any strategy engine is active, calibrated or profitable;
- actionable signals are enabled;
- production release is approved.

The acceptance manifest explicitly records:
- `signals_enabled=false`
- `active_strategy_engines=[]`
- `manual_execution_only=true`
- `order_execution_enabled=false`
- `provider_federation_status=DEFERRED_TO_STAGE_2`
- `universe_selection_freeze_status=NOT_VERIFIED`

## Data degradation observed

The latest run's provider probe reported:
- OKX primary endpoint reachable (HTTP 200).
- Bybit endpoint unreachable (HTTP 403).
- Binance endpoint unreachable (HTTP 451).
- KuCoin public probe available only partially: 168 OHLCV rows, 90 funding rows and 157 OI rows over 6.5 days; hourly OI history retention was 7 days, so the 30-day OI requirement remained partial.
- MEXC and Bitget endpoints reachable, but adapter live-equivalence was not proven.

The run therefore remained `DATA_DEGRADED`. KuCoin remains a venue-specific Class B source and cannot be counted as a Class A market-wide reference provider under the controlling V21 source.

## Retention limitation

The run manifest records an 83,488,797-byte L1 snapshot and its SHA256, but the raw L1 snapshot was not retained in the signals branch or workflow artifacts. L2 status and public signals/history/status artifacts were retained. This is a reproducibility/forensic-retention limitation to address separately; it does not alter the recorded Stage 1 acceptance manifest result.

The per-run system-status snapshot was generated at 05:17:34Z and still shows `stage1_acceptance_status=INCOMPLETE`; the separate acceptance manifest was written at 05:17:42Z. The acceptance manifest is the later, authoritative two-run gate result. The system-status value is a pre-acceptance snapshot, not a second acceptance decision.

## Handoff

Stage 1 controlled acceptance: PASS.
Stage 2 provider federation: NOT STARTED / GATED; its independent market-wide provider requirement remains mandatory.
No production strategy activation or release.
