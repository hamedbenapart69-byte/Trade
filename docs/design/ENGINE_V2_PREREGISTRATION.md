# Engine V2 pre-registration (order-flow hypotheses)

Registered 2026-12-05, **before** any V2 implementation or evaluation. Machine-readable source:
`docs/design/engine-v2-preregistration.json`.

SHA-256 of the JSON: `10b908a06487a596d7f66b7ae3bfaa537e1138bb3024f8ef1b975769cf85bf95`

- E4 flow absorption reversal (6 configs) and E5 market-wide flow capitulation (4 configs); both use `taker_buy_base`, unused in V1.
- Gates, robustness, costs, windows and data are unchanged from V1. N trials for DSR = 62 (lower bound).
- E1-E3 and all earlier rejected strategies are banned; no re-tuning after the single official run.
- Failure is a legitimate outcome; signals remain disabled unless an engine passes everything and later survives forward shadow validation.
