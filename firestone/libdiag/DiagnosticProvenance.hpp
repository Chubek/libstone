#pragma once
#include "Info.hpp"
#include <vector>

namespace firestone::diag {
// Ordered links supplied by frontend or analyzer (macro expansion,
// template instantiation, constraint origin, lowering, and so forth).
struct ProvenanceFrame {
    std::string phase;
    Info detail;
    bool operator==(const ProvenanceFrame& other) const {
        return phase == other.phase && detail == other.detail;
    }
};
using DiagnosticProvenance = std::vector<ProvenanceFrame>;
} // namespace firestone::diag
