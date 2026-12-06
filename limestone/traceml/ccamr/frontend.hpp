#pragma once

#include "../cesk_theta.hpp"
#include <map>

namespace limestone::traceml::ccamr_frontend {

// One argument has exactly one stage. Green and blue arguments are supplied
// at lowering time; only red arguments reach the CESK operand stack.
enum class Role { Green, Red, Blue };
using Bindings = std::map<std::string, cesk_theta::Cell, std::less<>>;

struct SourceLocation {
  size_t offset = 0, line = 1, column = 1;
};

struct Parameter {
  std::string name;
  Role role;
  SourceLocation source;
};

struct Module {
  std::string function;
  std::vector<Parameter> parameters;
  Bindings specialization;
  cesk_theta::Program tape;
  std::vector<SourceLocation> source;
  std::vector<size_t> merge_points;
  std::vector<size_t> explicit_guards;
  size_t slots = 0;
  bool returns_boolean = false;
};

// Validate and lower the annotated CCAMR scalar dialect. Results own all
// memory; a Module can be reused with different red inputs.
Result<Module> lower(std::string_view source, std::string_view function,
                     const Bindings& specialization);
Result<cesk_theta::ExecutionResult> execute(const Module&, const Bindings& red,
                                           cesk_theta::ExecutionOptions = {});
// A deterministic listing for diagnostics/artifact capture, not an input
// format or the embeddable integer-tape wire protocol.
std::string print(const Module&);

} // namespace limestone::traceml::ccamr_frontend
