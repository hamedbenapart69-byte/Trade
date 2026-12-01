# Stage 1 controlled replay trigger

**Revision:** 4  
**Purpose:** trigger the second qualifying main-branch Stage 1 run after the first run on the current production source-tree hash completes.

This is an operational evidence marker only. It does not alter production C++ logic, contracts, configuration, provider policy, strategy logic, thresholds, acceptance criteria, signal permissions, or order-execution capability.

The Stage 1 workflow watches this exact path on main-branch pushes. This file is excluded from production source-tree hash inputs. Advancing the marker therefore creates a new main workflow execution while preserving the production implementation identity.

The unchanged Stage 1 gate must verify the latest two consecutive main runs:
- same production source-tree hash;
- distinct run IDs and scan IDs;
- exact nine-asset L1 and nine C10 rows;
- no actionable signal and NOT_CALIBRATED confidence;
- actual Telegram delivery with separate persisted positive message IDs;
- all required run, L1/L2, provider, release, history, coverage and system-status evidence.

This marker does not grant acceptance or manufacture a PASS.

**Replay sequence:** revision 2 initiated the first current-source main run. Revision 3 was an earlier replay marker; revision 4 initiates the next run only after that first run has completed, preserving the required consecutive-run comparison.