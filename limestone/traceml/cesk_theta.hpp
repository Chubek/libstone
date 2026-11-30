#pragma once

#include "../limestone/foundation.hpp"
#include "lang/value.hpp"

namespace limestone::traceml::cesk_theta {

// Typed instruction tape, not TraceLambda: closures and store cells are
// explicit. Targets are absolute instruction indices.
using Cell = int64_t;
enum class Opcode : uint8_t {
  Constant, Load, Store, Lambda, Apply1, Apply2, Apply3, Return,
  Test, Branch, Jump, Add, Sub, Mul, Div, Neg, Eq, Ne, Lt, Le, Gt, Ge, Print, Stop,
  // --- v2, append-only ---------------------------------------------------
  // Integer bit operations. Operands as for Add.
  Mod, BitAnd, BitOr, BitXor, Shl, Shr,
  // Heap aggregates. Handles are negative cells: -(index + 1) into the heap.
  MakeTuple,   // operand = arity: pops N cells, pushes a tuple handle
  TupleGet,    // operand = index: pops a handle, pushes the element
  MakeRecord,  // operand = arity: pops N cells, pushes a record handle
  RecordGet,   // operand = index: pops a handle, pushes the field
  MakeVariant, // operand = tag: pops a payload, pushes a variant handle
  VariantTag,  // pops a variant handle, pushes its tag
  VariantValue,// pops a variant handle, pushes its payload
  // Foreign operations and observable effects.
  CallForeign, // operand = index into ExecutionOptions::foreigns
  Throw,       // pops a value and raises it as a guest exception
  // Cooperative suspension point. operand = reason code (see SuspendReason).
  Suspend,
};

struct Instruction {
  Opcode opcode = Opcode::Stop;
  Cell operand = 0;     // Constant value, lexical index, or taken/jump/lambda target.
  Cell alternative = 0; // Branch's false target only.
  bool operator==(const Instruction&) const = default;
};

using Program = std::vector<Instruction>;
Result<int> verify(std::span<const Instruction>);

struct Closure {
  size_t entry_pc = 0;
  std::vector<size_t> environment; // Store addresses, not captured values.
  bool operator==(const Closure&) const = default;
};

struct Continuation {
  size_t return_pc = 0, stack_base = 0;
  std::vector<size_t> environment;
  bool operator==(const Continuation&) const = default;
};

struct MachineState {
  size_t pc = 0; // Next instruction, including after Stop.
  std::vector<size_t> environment; // Newest binding last.
  std::vector<Cell> store;
  std::vector<Continuation> continuations;
  std::vector<Closure> closures;
  std::vector<Cell> stack;
  bool flag = false;
  Cell output = 0; // Last Print; initially zero.
  // v2: heap aggregates. A handle is -(index + 1), so 0 and positive cells
  // remain plain integers and existing tapes keep their meaning.
  struct HeapObject {
    enum class Kind : uint8_t { Tuple, Record, Variant } kind = Kind::Tuple;
    std::vector<Cell> fields;
    Cell tag = 0;
    bool operator==(const HeapObject&) const = default;
  };
  std::vector<HeapObject> heap;
  // v2: pending guest exception, set by Throw and cleared by the host.
  std::optional<Cell> exception;
  bool operator==(const MachineState&) const = default;
};

enum class GuardKind { Branch, CallTarget, ReturnTarget };
struct Guard {
  GuardKind kind = GuardKind::Branch;
  size_t expected = 0; // 0/1 for Branch; absolute pc otherwise.
  bool operator==(const Guard&) const = default;
};

struct TraceStep {
  size_t pc = 0, successor = 0;
  Instruction instruction;
  std::optional<Guard> guard;
  bool operator==(const TraceStep&) const = default;
};

struct LoopTrace {
  size_t header = 0;
  std::vector<TraceStep> steps;
  bool operator==(const LoopTrace&) const = default;
};

struct SideExit {
  size_t trace_index = 0;
  size_t resume_pc = 0; // Interpreter resumes BEFORE this instruction.
  size_t steps = 0;     // Total guest instructions already committed.
  Guard guard;
  size_t actual = 0;   // Same encoding as guard.expected.
  bool operator==(const SideExit&) const = default;
};

// One committed guest transition, reported to a synchronous observer. The
// machine state is borrowed, read-only and valid only for the call. This is the
// stable hook through which the metatracing layer (W3) records traces without
// reaching into the engine.
struct StepObservation {
  size_t pc = 0;
  size_t successor = 0;
  Instruction instruction;
  std::optional<Guard> guard;
  const MachineState* state = nullptr;
  bool traced = false; // true when the step was executed by a portable trace
};

struct ExecutionOptions {
  size_t step_limit = 100000;
  size_t hot_threshold = 3;     // Interpreted backward arrivals before recording.
  size_t max_trace_length = 256;
  size_t max_traces = 64;
  // Setting any trace limit or the hot threshold to zero disables metatracing.
  // Called once before each guest instruction, regardless of execution tier.
  std::function<bool()> cancelled;
  // --- v2 ---------------------------------------------------------------
  // Dynamic storage limits. Zero means "unlimited" (bounded by the host);
  // exceeding a non-zero limit is a ResourceLimit error, never a crash.
  struct Limits {
    size_t stack = 0, store = 0, environment = 0, closures = 0,
           continuations = 0, heap = 0;
  } limits;
  // Cooperative suspension: stop cleanly after this many guest steps and
  // return a resumable MachineState. Zero disables suspension.
  size_t suspend_after_steps = 0;
  // Reclaim unreachable store cells, closures and heap objects when a limit is
  // approached. Disabled by default so that cell identities stay stable.
  bool collect_on_pressure = false;
  // Foreign operations, indexed by Opcode::CallForeign's operand.
  struct ForeignOp {
    std::string name;
    size_t arity = 0;
    bool may_throw = false;
    bool observable = true; // never reordered or eliminated by a trace
    std::function<Result<Cell>(std::span<const Cell>, MachineState&)> apply;
  };
  std::vector<ForeignOp> foreigns;
  // Called after each committed guest instruction, in both tiers. Exceptions
  // thrown by the observer abort execution with Internal.
  std::function<void(const StepObservation&)> step_observer;
};

enum class SuspendReason : uint8_t { Budget = 0, Cancellation = 1, ForeignCall = 2 };

struct ExecutionResult {
  MachineState state;
  size_t steps = 0, interpreted_steps = 0, traced_steps = 0;
  size_t trace_entries = 0, completed_trace_iterations = 0, abandoned_recordings = 0;
  std::vector<LoopTrace> traces;
  std::vector<SideExit> side_exits;
  // v2: set when execution stopped at a suspension point instead of Stop.
  std::optional<SuspendReason> suspended;
  size_t collections = 0, reclaimed_cells = 0;
};

// Starts at pc 0 with an empty CESK state except for the supplied operand stack
// (bottom first). The tape and trace cache are private to this invocation.
Result<ExecutionResult> execute(const Program&, std::span<const Cell> initial_stack = {},
                                const ExecutionOptions& = {});

// v2: continue a suspended execution. The state is copied, so the caller keeps
// ownership of the suspension record. Trace caches are not preserved across a
// suspension boundary; the interpreter restarts tracing from the resumed pc.
Result<ExecutionResult> resume(const MachineState&, const ExecutionOptions& = {});

// v2: mark-sweep reclamation over the documented root set (operand stack, store
// cells reachable from environments and continuations, closures, heap objects).
// Store cells are compacted and every environment/continuation index is
// remapped. Returns the number of reclaimed cells. Semantics are preserved.
Result<size_t> collect(MachineState&, const ExecutionOptions& = {});

// v2: structural verifier for the extended tape (arity, handle use, foreign
// indices). `foreign_count` bounds CallForeign operands.
Result<int> verify_extended(std::span<const Instruction>, size_t foreign_count);

} // namespace limestone::traceml::cesk_theta
