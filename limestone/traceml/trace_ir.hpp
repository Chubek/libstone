#pragma once

// Structured trace IR shared by the tracer (W3) and the native backend (W4).
//
// The encoding is append-only. Executors may support subsets and must reject
// operations outside their subset before execution.
//
// Model:
//   * Values live in virtual registers (vregs) numbered from 1. vreg 0 is void.
//   * Values are raw signed 64-bit CESK cells. Arithmetic wraps except for
//     division, remainder and shifts with invalid operands. Boolean results
//     are 0 or 1. Live state is accessed through explicit operations.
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
  ConstFloat,   // reserved; raw CESK cells have no float representation here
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
  GuardType,    // reserved; the raw cell interface exposes no type tags
  Call,         // dst = foreign[imm](inputs...)
  Jump,         // imm = target index inside code
  Return,       // return inputs[0]
  Exit,         // imm = exit id; leave the trace unconditionally
  LoadOperand,  // dst = stack[top - imm], imm is depth relative to current frame
  PushOperand,  // stack.push(inputs[0]), respecting the runtime stack limit
  DropOperands, // drop imm cells from the current frame
  LoadLocal,    // dst = store[environment[innermost - imm]]
  StoreLocal,   // store[environment[innermost - imm]] = inputs[0]
  LoadFlag,     // dst = CESK condition flag
  SetFlag,      // flag = inputs[0] != 0
  SetOutput,    // output = inputs[0]
  Advance,      // pc = imm after the preceding operations commit one CESK step
  Finish,       // complete with no result (result field is zero)
  ReplaceOperands, // replace imm top frame operands with inputs[0] (imm > 0)
  CheckedAdd, CheckedSub, CheckedMul, CheckedNeg,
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
  // Instruction budget already consumed by pure operations removed here.
  size_t skipped_before = 0;
};

// One red-state binding recovered at a guard exit.
struct DeoptSlot {
  uint32_t vreg = 0;       // virtual register holding the value
  uint32_t store_slot = 0; // CESK store cell to write when is_store
  uint32_t stack_slot = 0; // operand-stack index to write when is_stack
  bool is_store = false, is_stack = false;
};

struct GuardInfo {
  uint32_t id = 0;
  size_t code_index = 0;   // index of the owning Guard, GuardTrue or Exit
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

// Structural verifier: checks operands, definitions, termination, guard
// ownership and deopt bindings at every exit that uses them.
Result<int> verify(const Trace&);
// Canonical textual form (stable, diffable, used by tests and diagnostics).
std::string print(const Trace&);

// Folds constant expressions, propagates copies, removes unused total
// operations and proven passing guards. Invalid traces and traces ending in
// an in-trace Jump are left unchanged.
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
  // Only used by PushOperand. Zero means unlimited, like CESK limits.
  size_t stack_limit = 512;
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

// True for raw integer state without heap, active exception or typed closures.
bool supports_state(const cesk_theta::MachineState&);

// Verify first, then run against live raw red state. A failed guard applies its
// recovery writes (after checking all bounds) and updates state.pc to resume_pc.
// Execution faults return Result::err; preceding effects remain committed.
// The step limit counts trace operations, including operations optimized away.
Result<TraceRun> run(const Trace&, cesk_theta::MachineState&, const TraceRuntime& = {});

// Builds a trace from a closed recorded path. `steps` must begin at `header`
// and end with a branch/jump back to `header`. One invocation of the resulting
// trace executes one iteration, or exits before a mismatched branch. The caller
// supplies the matching header state and its stack limit. The supported subset
// is raw-cell constants, lexical loads/stores, integer arithmetic and compares,
// Test, Print, Drop, Branch and Jump.
Result<Trace> build_trace(uint32_t id, size_t header,
                          std::span<const cesk_theta::StepObservation> steps);

} // namespace limestone::traceml::trace_ir
