# Stage 1 live replay trigger marker

This inert marker is intentionally placed under `.github/scripts/`,
which is watched by the Stage 1 workflow's push path filter but is not
included in the production source-tree hash.

Purpose: trigger a new trusted main-branch Stage 1 live run after merge,
so run #626 can be paired with a second independent run on the same
production source tree.

No executable behavior, C++ source, contracts, production config,
acceptance thresholds, credentials, or trading behavior are changed.

The next main run must independently fetch data, compute all nine C10
rows, persist its own manifests, and deliver a Telegram report with
message IDs. A failed or degraded data state remains visible and does not
enable signals. This marker does not imply or pre-assert acceptance.
