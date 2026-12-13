#ifndef LLSYNTH_SOLVER_BACKEND_HPP
#define LLSYNTH_SOLVER_BACKEND_HPP

#include <string>
#include <string_view>

namespace llsynth::solver {

// Accepts the already validated, normalized SMT-LIB 2 script. Returns the
// regular replies on success and throws on backend failure.
std::string run_external(std::string_view backend, std::string_view script);

} // namespace llsynth::solver

#endif
