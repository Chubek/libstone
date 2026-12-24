#pragma once

#include "sequentir/ir.hpp"

namespace sequentir {
// An alternative local list scheduler. Among ready cuts, it prefers those
// that retire the most live operands, then the longest latency-weighted
// dependency path, then source order. The returned schedule contains only
// orders; run a backend's select and allocate passes before emission.
// This heuristic does not guarantee a minimum slot count.
Schedule schedule_low_pressure(const Program&, const Target&);
}
