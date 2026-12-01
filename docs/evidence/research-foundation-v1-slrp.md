# Research Foundation V1 — SLRP and Evidence Record

**Status at implementation start:** DESIGNED  
**Implementation branch:** feat/v21-research-foundation-v1-20261201  
**Base commit:** a02a3cc4ec06fa40335b2eb12e6dbf6a2a6f8b1d  
**Scope:** research experiment registration, immutable event ledger, provenance validation and CI evidence.  
**Non-scope:** strategy execution, backtesting, live signals, production promotion, Telegram signal delivery, exchange credentials or order execution.

## Objective

Create a C++20 research foundation that records each experiment before execution, requires a falsifiable hypothesis and explicit data provenance, preserves the V21 transaction-cost assumptions without silently resolving their basis, and produces a tamper-evident append-only trial ledger.

## Acceptance criteria

1. C++20 targets research_foundation and research_foundation_tests compile on the repository's Ubuntu 24.04 CI toolchain.
2. At least 20 deterministic test assertions cover schema validation, data-class honesty, immutable cost assumptions, next-bar execution, holdout policy, duplicate registration, event-chain integrity and tamper detection.
3. Invalid or incomplete experiments are rejected before append.
4. Duplicate experiment_id registration is rejected.
5. Every ledger event has a monotonic sequence number, previous-event SHA-256 and event SHA-256; the complete chain verifies before further append.
6. The unresolved one-way/round-trip cost basis is retained as UNRESOLVED; the registry must report execution_eligible=false.
7. PROXY and UNAVAILABLE records cannot become execution-eligible. REAL records require provider identity, verified provenance and verified snapshot hash.
8. CI runs the CLI against a clearly labelled non-market fixture and uploads the ledger plus verification output as a GitHub Actions artifact.
9. No signal or order execution is enabled.

## Version 1

Implemented as a C++20 header-only registry contract, CLI and deterministic test target. Event append uses an exclusive file lock, append-only writes and fsync. The ledger is hash-chained.

**Important limitation:** SHA-256 chaining is tamper-evident for ordinary accidental or partial edits; it is not a digital signature and cannot prevent an actor with write access from rewriting the entire ledger and recomputing every hash. Git commit history and retained CI artifacts provide additional independent evidence.

## L1 — Data

- Data snapshot ID, URI, SHA-256, hash status, provider IDs, UTC coverage and REAL/PROXY/UNAVAILABLE classification are required.
- A REAL record requires provider identity, verified provenance and a verified snapshot hash.
- PROXY/UNAVAILABLE require an explicit limitation statement and never qualify for execution.
- The CI fixture is explicitly PROXY and is not market data.

## L2 — Compute

- C++20 validates experiment definitions.
- C++ writes and verifies the append-only, hash-chained ledger.
- Duplicate experiment IDs and invalid chains fail closed.
- Cost values remain 0.04% commission and 0.02% slippage. Their one-way/round-trip interpretation remains unresolved; no effective execution cost is calculated.

## L3 — Delivery

- GitHub Actions executes deterministic tests and the CLI.
- The ledger, registration output, verification output and machine-readable CI summary are retained as a seven-day workflow artifact.
- This is an engineering evidence artifact, not a user trading signal. No Telegram message is sent and no Telegram secret is read by this workflow.

## Diagnosis and version policy

- D1 Data, D2 Assumption, D3 Implementation, D4 Threshold/Calibration, D5 Regime and D6 Expectations are recorded only if a real V1 failure is observed.
- V2 and V3 are not prebuilt. They may be created only after V1 fails and a specific diagnosis is supported by evidence.
- Maximum versions: three. No acceptance threshold may be relaxed.

## Self-critique

1. Future information: no market observations are used by the CI fixture.
2. Test-set tuning: no strategy or threshold optimization occurs.
3. Costs: exact baseline values are enforced; the basis remains explicitly unresolved.
4. No-signal case: this stage creates no signals; fail-closed flags are asserted.
5. Weakest assumption: a local append-only ledger plus hash chain is not a signature-backed immutable database.
6. Reproducibility: exact branch, commit, CMake target, CTest command and workflow artifact will be recorded after CI.
7. Real-data status: no real market dataset is claimed by the fixture.
8. Approval boundary: this implementation does not promote providers, strategies or signals.

## SLRP result

Pending actual GitHub Actions execution. Do not mark PASS based on code creation or successful commit alone.

## Execution evidence — 2026-12-01

**Current implementation commit:** 6979dc9bc699f2db2e204f2d52d17aac7b1d399b  
**Base provider-federation commit:** a02a3cc4ec06fa40335b2eb12e6dbf6a2a6f8b1d  
**Dedicated C++ workflow:** run 46642230439 — SUCCESS  
**Repository CI:** run 46642230202 — SUCCESS  
**C++ compiler:** GNU 13.3.0  
**CMake-reported libcurl:** 8.5.0  
**CTest:** 1/1 passed; 20 deterministic assertions reported by the test executable  
**CLI:** registration accepted; execution_eligible=false; lifecycle REGISTERED_NOT_EXECUTED; ledger verification PASS  
**Artifact:** research-foundation-v1-46642230439, ID 15486103456  
**Artifact ZIP SHA-256:** 3d28d012df5dda5584f1724f00a2b0085bb27c6706ffc0198db91c72e791c4bd

### Initial failure and diagnosis

The first dedicated workflow run (46642107649) failed during CMake configuration because the workflow omitted libcurl development headers/libraries, while the repository-level CMake configuration requires CURL globally. This is **D3 — implementation/build-environment integration**, not a data or statistical failure. The same V1 was corrected by installing libcurl4-openssl-dev and initializing the evidence directory before build steps. No V2 or V3 was created.

### SLRP disposition

- V1 initial attempt: FAIL — D3, missing CMake dependency.
- V1 corrected attempt: PASS — build, 20 assertions, CLI registration, hash-chain verification and artifact upload all succeeded.
- V2: NOT BUILT — R11; corrected V1 passed.
- V3: NOT BUILT — R11.
- Active: V1.
- Technical acceptance: PASS for the Research Foundation registry slice.
- Owner stage acceptance: PENDING.
- Handoff: stop here; no strategy research, provider promotion, production signal activation or next stage is started without owner approval.

### Remaining limitations

1. The CI input is a PROXY test fixture, not market data; no live data ingestion or market-data quality claim is made by this stage.
2. The registry validates the shape and declared status of provenance fields. It does not independently fetch or hash arbitrary snapshot URIs; upstream snapshot-hash verification must be implemented and tested at the data-ingestion boundary.
3. The owner_approval_ref field is recorded but this V1 does not authenticate the referenced approval.
4. SHA-256 hash chaining is tamper-evident, not signature-backed immutability.
5. Commission/slippage basis remains UNRESOLVED; no experiment is execution-eligible.
6. No Telegram notification was sent because this stage emits no trading signal and does not require Telegram credentials.

