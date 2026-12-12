# Coinalyze data-only provider candidate — 2026-12-12

## Decision status

**CANDIDATE ONLY — NOT PRODUCTION QUALIFIED.**

The adapter is read-only and has no exchange account, order, execution or trading capability. It does not enter the active provider registry and does not feed signals. It only probes public market metadata when the owner supplies a Coinalyze API key through the GitHub Actions secret `COINALYZE_API_KEY`.

## Officially documented API capabilities

Official API documentation: https://api.coinalyze.net/v1/doc/

The API documents:
- current and historical open interest;
- current, predicted and historical funding rates;
- liquidation history, split into long and short liquidation volume;
- long/short ratio history;
- OHLCV history, including total volume, buy volume, total trades and buy trades;
- exchange and futures-market metadata, including perpetual status, margin type and field-availability flags.

Official OpenAPI specification: https://api.coinalyze.net/v1/doc/api-spec.json

The OpenAPI schema explicitly defines:
- sell volume as total volume minus buy volume;
- sell trades as total trades minus buy trades;
- long and short liquidation volumes;
- long and short percentages and ratio.

## Cost and retention limits

The provider documentation states:
- API is free;
- API key required;
- 40 API calls per minute per key;
- up to 20 symbols in one request, with each symbol consuming one API call;
- intraday granularities retain approximately 1,500–2,000 points and old intraday data is deleted daily;
- daily history is not deleted.

The client uses a conservative 38-symbol-call budget per minute and honours the documented `Retry-After` response header.

## Feasibility boundaries

| Dimension | Current status | Reason |
|---|---|---|
| Free tier | VERIFIED FROM OFFICIAL API DOCS | API documentation states the API is free |
| API key | REQUIRED | Key is sent in the `api_key` header; never logged or committed |
| Runtime access | NOT_PROBED | Requires owner-created key and a live GitHub Actions run |
| Iran availability | NOT_VERIFIED | No official evidence establishing Iran availability was found in the reviewed API docs |
| Data-use licence | NOT_VERIFIED | The API docs request source attribution for public use but do not settle every private/derived-use condition |
| Underlying exchange constituent independence | NOT_VERIFIED | Coinalyze aggregates data from exchange markets; constituent overlap must not be presented as statistical independence |
| Production eligibility | FALSE | No promotion until runtime, coverage, freshness, terms and source-scope checks pass |

## History limitation

The intraday retention ceiling means this provider cannot, by itself, satisfy a two-year hourly history requirement. Daily history may support longer research horizons, while intraday history is supplementary. The existing production history must not be replaced or silently shortened.

## Integration design

1. Probe exchanges and futures-market metadata against the current nine-asset candidate universe (selection freeze NOT_VERIFIED).
2. Preserve each exchange's symbol, contract type, margin type and denomination.
3. Do not merge different exchange contracts into one interchangeable derivative series.
4. Keep raw OI, funding, liquidation, long/short and OHLCV/buy-sell measurements separately typed.
5. Label any cross-exchange aggregate as an aggregate with constituent independence NOT_VERIFIED.
6. Only after owner key setup, live probes and terms review may a separate PR propose L1/L2 integration.
7. No Telegram signal or C10 status is changed by this candidate probe.

## Required owner action

Create a free account at https://coinalyze.net/, generate an API key from the official API documentation page, then add it to repository Actions secrets as `COINALYZE_API_KEY`. Do not send the key in chat.

## References

- https://api.coinalyze.net/v1/doc/
- https://api.coinalyze.net/v1/doc/api-spec.json
- https://coinalyze.net/
