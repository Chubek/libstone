#pragma once

#include "../cesk_theta.hpp"
#include "value.hpp"
#include "tracelambda.hpp"

namespace limestone::traceml::lang {

struct TapeOrigin {
  tracelambda::NodeId node;
  tracelambda::SourceLocation location;
};

class LoweredTape {
  cesk_theta::Program tape_;
  std::vector<TapeOrigin> source_map_;

  LoweredTape(cesk_theta::Program tape, std::vector<TapeOrigin> source_map)
    : tape_(std::move(tape)), source_map_(std::move(source_map)) {}
  friend Result<LoweredTape> lower_to_cesk(const tracelambda::Module&);

public:
  // Direct CESK consumers must set ExecutionOptions::typed_closures.
  const cesk_theta::Program& tape() const { return tape_; }
  std::span<const TapeOrigin> source_map() const { return source_map_; }
};

// Verifies both IR boundaries. All top-level forms are evaluated in order and
// the final form supplies the result. No source code is run at lowering time.
// Each emitted instruction has one entry in the source map.
Result<LoweredTape> lower_to_cesk(const tracelambda::Module&);

// Executes with typed closure identities and a fresh stack. A finished
// execution leaves one value on the operand stack. Source locations are
// prepended to errors carrying a CESK PC; the underlying error code survives.
Result<cesk_theta::ExecutionResult> execute(const LoweredTape&,
                                           const cesk_theta::ExecutionOptions& = {});

// Converts the single final machine value back into the typed value model.
Result<lang::ValueRef> result_value(const tracelambda::Module&,
                                    const cesk_theta::ExecutionResult&);

// Executes and converts the result. Aggregates, floats and closures are
// reconstructed from the live heap and closure tables.
Result<lang::ValueRef> execute_typed(const tracelambda::Module&, const LoweredTape&,
                                     const cesk_theta::ExecutionOptions& = {});

} // namespace limestone::traceml::lang
