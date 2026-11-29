# Stage 1 controlled replay trigger

**Revision:** 2  
**Purpose:** trigger the second genuine main-branch Stage 1 execution on the unchanged production source-tree hash established by the first replay run.

This is an operational evidence marker only. It does not alter C++ production logic, contracts, configuration, provider policy, strategy logic, thresholds, acceptance criteria, signal permissions, or order-execution capability.

The Stage 1 workflow watches this exact path on main-branch pushes. This file is excluded from the production source-tree hash inputs. Therefore, advancing this marker creates a new main workflow execution while preserving the production source identity.

The existing gate must independently verify both latest consecutive main runs:
- same production source-tree hash;
- distinct run IDs and scan IDs;
- exact nine-asset L1 and nine C10 rows;
- no actionable signal and NOT_CALIBRATED confidence;
- actual Telegram delivery with distinct persisted positive message IDs;
- all required manifest and evidence persistence.

This marker does not grant acceptance or manufacture a PASS.

**Replay sequence:** revision 1 triggered the first post-workflow-change main run. Revision 2 triggers the second main run against the same production source tree.