# Stage 2 Provider Federation — Live Gate Evidence

- Workflow run: `46405899060`
- Artifact: `15370459992` (`v21-provider-federation-live-evidence`)
- Classification: production provider-federation gate; result is not a research-lab gate.
- Outcome: `FAIL / PROVIDER_DISCOVERY_PARTIAL`

## Measured result

| Field | Observed |
|---|---:|
| Live providers | 1 |
| Fresh production-eligible providers | 1 |
| Matched assets | 0 |
| Matched two-provider price routes | 0 |
| Frozen production universe | 9 assets |
| Provider-pair independence | NOT_ESTABLISHED |

All nine assets had only one eligible source identity match. Every field route was `REAL_SINGLE_SOURCE`, with `eligible_provider_count=1` and `independence_basis=NOT_ESTABLISHED`. Price deviation between independent providers was therefore `UNAVAILABLE`.

## Provider disposition

- **CoinPaprika:** sole fresh production-eligible source in this run; HTTP 200; personal-use-only scope; raw ticker payloads are not redistributed.
- **CoinMarketCap:** disabled by policy; account eligibility pending; zero requests attempted.
- **Coinranking:** disabled by policy; account eligibility pending; zero requests attempted.
- **CoinGecko:** disabled by provider terms; zero requests attempted.
- **Coin Metrics Community:** research-only candidate under CC BY-NC 4.0; not production eligible and not counted in the provider pair.
- **LiveCoinWatch:** candidate disabled pending account and regional validation.
- **Mobula:** research cross-check only; disabled because its token-level volume scope is not established as comparable global market volume and terms/jurisdiction remain unverified.
- **CoinLore:** disabled because official API documentation and Terms of Use do not establish a compatible licence for scheduled automated polling; written clarification is required.

## Engineering interpretation

This is a provider-federation-specific Stage 2 failure, not a blocker to the independent RESEARCH_ONLY lab. The production gate remains unchanged: no second eligible independent provider, no matched price routes, no Stage 2 PASS. The correct response is to keep optional sources disabled until their own eligibility and data-quality checks pass, while continuing unrelated research and C++ contract work.

No personal eligibility attestation was made. No exchange trading account, trading key or order endpoint was used.
