#pragma once

#include "cesk_theta.hpp"
#include "jit.hpp"

namespace limestone::traceml::cesk_theta::detail {

// Native recorded paths make changes to a private scalar frame. Only a
// successful return or guard exit publishes writes to the live CESK state.
class NativeLoop {
public:
  struct Exit {
    size_t committed;
    std::optional<Guard> actual;
  };

  static bool supports(Opcode);
  static Result<NativeLoop> compile(size_t header, std::span<const TraceStep>, size_t entry_depth);
  std::optional<Exit> run(MachineState&, size_t stack_limit) const;

private:
  jit::CompiledTrace code_;
  std::vector<size_t> locals_;
  struct Boundary {
    size_t depth;
    size_t pc;
    size_t committed;
    std::optional<Guard> actual;
    bool wrote_output;
  };
  std::vector<Boundary> guards_;
  Boundary completion_{};
  size_t entry_depth_ = 0, maximum_depth_ = 0;
  size_t first_touched_ = 0;
};

} // namespace limestone::traceml::cesk_theta::detail
