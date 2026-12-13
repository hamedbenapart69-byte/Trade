# Stage 1 controlled replay trigger

**Revision:** 5  
**Purpose:** trigger the second qualifying main-branch Stage 1 run after the first run on the current production source-tree hash completed.

This is an operational evidence marker only. It does not alter production C++ logic, contracts, configuration, provider policy, strategy logic, thresholds, acceptance criteria, signal permissions, or order-execution capability.

The Stage 1 workflow watches this exact path on main-branch pushes. This file is excluded from production source-tree hash inputs. Advancing the marker therefore creates a new main workflow execution while preserving the production implementation identity.

## First current-source run completed

- Workflow run ID: `48987111285`
- Production source-tree SHA-256: `dff7b3ee9f07e493f2154e5d29e7ffa911a3be51ace1a5e1f782e6f17756dbd0`
- L1 collection and exact nine-asset C10 coverage: PASS
- L1/L2 schemas and manifests: PASS
- Telegram outbound: DELIVERED with persisted receipt
- Signals/history/status artifacts and signals-branch persistence: PASS
- Final gate result: PENDING because only one qualifying run exists for this source hash.

## Required unchanged gate

The next main run must preserve the same production source-tree hash and the gate must verify the latest two consecutive main runs:
- same production source-tree hash;
- distinct run IDs and scan IDs;
- exact nine-asset L1 and nine C10 rows;
- no actionable signal and NOT_CALIBRATED confidence;
- actual Telegram delivery with separate persisted positive message IDs;
- all required run, L1/L2, provider, release, history, coverage and system-status evidence.

This marker does not grant acceptance or manufacture a PASS. If the second run fails, Stage 1 remains blocked and the required consecutive-run condition must be satisfied again without changing thresholds.

**Replay sequence:** revision 2 initiated an earlier source run; revisions 3 and 4 were prior controlled markers. Revision 5 initiates the second run for production source hash `dff7b3ee9f07e493f2154e5d29e7ffa911a3be51ace1a5e1f782e6f17756dbd0` after the first run completed.
