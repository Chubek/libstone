#pragma once

#include <cstddef>

namespace ccamr {
class State;
}

namespace quoinstone::postscript::detail {
// The zlib allocations are outside the CCAMR heap. Bound their number per
// session with the default, fixed zlib window and memory settings.
struct FlateBudget {
    std::size_t active = 0;
};

void install_flate(ccamr::State& state, FlateBudget& budget);
}
