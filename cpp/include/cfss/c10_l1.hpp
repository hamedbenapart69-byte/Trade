#pragma once

// Deprecated compatibility header.
// C10 does not classify market data independently. The authoritative seven-state
// classification remains in l1_contract.hpp; c10_report.hpp only validates and
// serializes those existing L2 states.
#include "cfss/c10_report.hpp"
