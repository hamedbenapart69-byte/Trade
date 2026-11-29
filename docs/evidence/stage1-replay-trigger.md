# Stage 1 controlled replay trigger

**Purpose:** produce an additional genuine main-branch Stage 1 execution without changing production C++ logic, data contracts, configuration, or acceptance thresholds.

This is an operational evidence marker only. The Stage 1 workflow watches this exact path for controlled reruns. The file is intentionally outside the production source-tree hash inputs, so changing this marker does not change the identity of the production implementation.

A qualifying run must still independently pass the existing unchanged requirements:
- C++20 build and all CTest tests.
- Exact nine-asset L1 and nine-row C10 reporting.
- No actionable signal; confidence remains NOT_CALIBRATED.
- Actual Telegram outbound delivery with a persisted positive message_id.
- Persisted run, provider, L2, universe, release, coverage, history and system-status artifacts.
- Distinct run_id and scan_id across the two consecutive main runs.
- Same production source-tree hash across both runs.

This marker does not grant acceptance, alter a gate, enable signals, or authorize order execution.

**Replay sequence:** first main push run after the trigger-path change; then a second main push run after this marker is advanced to the next revision.