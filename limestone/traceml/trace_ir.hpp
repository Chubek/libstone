#pragma once

// Structured trace IR shared by the tracer (W3) and the native backend (W4).
//
// This is the *contract* header: the opcode set, operand encoding and metadata
// layout are fixed so that a producer and a consumer can be developed
// independently. W3 owns trace_ir.cpp (recording, optimization, deoptimization
// metadata, bridges); W4 owns jit.cpp (lowering to machine code). Additions are
// allowed (new opcodes appended, new fields appended) but existing encodings
// must not change.
//
// Model:
//   * Values live in virtual registers (vregs) numbered from 1. vreg 0 is void.
//   * "Red" state (store cells, operand stack, heap) is never baked into the
//     trace; it is read and written through explicit slot operations.
//   * Every control decision that depends on red state is a Guard with an id.
//   * A guard failure transfers control to the interpreter at `resume_pc`
//     before the guarded instruction executes, using DeoptInfo to rebuild the
//     machine state. No effect of the guarded instruction has been committed.

#include "lang/value.hpp"

namespace limestone::traceml::cesk_theta {
struct MachineState;
struct StepObservation;
} // namespace limestone::traceml::cesk_theta

namespace limestone::traceml::trace_ir {

using lang::TypeRef;

enum class Op : uint8_t {
  Nop = 0,
  ConstInt,     // dst = imm
  ConstBool,    // dst = imm != 0
  ConstFloat,   // dst = fimm
  Copy,         // dst = inputs[0]
  Add, Sub, Mul, Div, Mod, Neg,
  Eq, Ne, Lt, Le, Gt, Ge,
  And, Or, Not,
  BitAnd, BitOr, BitXor, Shl, Shr,
  LoadSlot,     // dst = store[imm]
  StoreSlot,    // store[imm] = inputs[0]
  LoadStack,    // dst = stack[imm] (absolute index)
  StoreStack,   // stack[imm] = inputs[0]
  Guard,        // if inputs[0] != imm -> exit(aux); no result
  GuardTrue,    // if inputs[0] == 0 -> exit(aux)
  GuardType,    // if type_tag(inputs[0]) != imm -> exit(aux)
  Call,         // dst = foreign[imm](inputs...)
  Jump,         // imm = target index inside code
  Return,       // return inputs[0]
  Exit,         // imm = exit id; leave the trace unconditionally
};

const char* op_name(Op op);
bool is_terminator(Op op);
bool has_result(Op op);

struct Inst {
  Op op = Op::Nop;
  uint32_t dst = 0;              // 0 means "no result"
  std::vector<uint32_t> inputs;  // vregs
  int64_t imm = 0;               // constant, slot index or target
  double fimm = 0.0;             // ConstFloat payload
  uint32_t aux = 0;              // guard id or foreign index
  // Source provenance, copied from the recorded CESK instruction.
  size_t pc = 0;
  uint32_t line = 0, column = 0, offset = 0;
};

// One red-state binding recovered at a guard exit.
struct DeoptSlot {
  uint32_t vreg = 0;       // virtual register holding the value
  uint32_t store_slot = 0; // CESK store cell to write (0 = not a store slot)
  uint32_t stack_slot = 0; // operand-stack index to write (0 = not a stack slot)
  bool is_store = false, is_stack = false;
};

struct GuardInfo {
  uint32_t id = 0;
  size_t code_index = 0;   // index of the Guard instruction
  size_t resume_pc = 0;    // interpreter resumes before this CESK pc
  size_t header = 0;       // trace header pc, for diagnostics
  std::vector<DeoptSlot> deopt;
};

struct Trace {
  uint32_t id = 0;
  size_t header = 0;             // CESK pc of the loop header
  std::vector<Inst> code;
  std::vector<GuardInfo> guards;
  uint32_t next_vreg = 1;
  size_t recorded_steps = 0;
};

// Structural verifier: vregs are defined before use, terminators are last,
// guard ids are unique, and every exit id has a guard.
Result<int> verify(const Trace&);
// Canonical textual form (stable, diffable, used by tests and diagnostics).
std::string print(const Trace&);

// Optimization passes. Each returns the number of changes applied and must be
// semantics-preserving for the declared contract (guards are never removed
// unless provably redundant; effectful operations are never reordered).
struct OptimizationReport {
  size_t constants_folded = 0;
  size_t copies_propagated = 0;
  size_t dead_operations = 0;
  size_t redundant_guards = 0;
};
OptimizationReport optimize(Trace&);

// --- portable trace execution (contract) --------------------------------
//
// The trace IR has its own reference interpreter. It is the semantic baseline
// for the native tier: a native trace must agree with `run()` on the resulting
// machine state, or report Unsupported.

struct TraceRuntime {
  // Foreign operation dispatch, indexed by Inst::imm for Op::Call.
  std::function<Result<int64_t>(uint32_t foreign, std::span<const int64_t>)> call;
  size_t step_limit = 100000;
};

enum class RunKind { Completed, GuardExit, Error };
struct TraceRun {
  RunKind kind = RunKind::Completed;
  uint32_t guard_id = 0;
  size_t resume_pc = 0;
  size_t steps = 0;
  int64_t result = 0;
  std::string message;
};

// Runs `trace` against live red state. On GuardExit the guarded instruction has
// not been executed; `resume_pc` is the interpreter pc to continue from.
Result<TraceRun> run(const Trace&, cesk_theta::MachineState&, const TraceRuntime& = {});

// Builds a trace from a closed recorded path. `steps` must begin at `header`
// and the last step must branch back to `header`.
Result<Trace> build_trace(uint32_t id, size_t header,
                          std::span<const cesk_theta::StepObservation> steps);

} // namespace limestone::traceml::trace_ir
