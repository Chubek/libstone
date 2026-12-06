#pragma once

#include "../limestone/foundation.hpp"
#include "lang/value.hpp"

#include <map>
#include <memory>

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
  // Heap aggregates. Handles carry provenance separate from integer bits.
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
  // Apply0 consumes a callee without binding an argument. Swap and Drop
  // manipulate operands inside the current continuation's stack frame.
  Apply0, Swap, Drop,
  // Unlike the wrapping arithmetic instructions, these trap on overflow.
  CheckedAdd, CheckedSub, CheckedMul, CheckedNeg,
  // Consume arguments/callee, discard the current frame's remaining operands,
  // and enter the callee with the caller's existing continuation.
  TailApply0, TailApply1, TailApply2, TailApply3,
  // --- v3, append-only ---------------------------------------------------
  // Boxed IEEE-754 binary64 values. A float literal is emitted as Constant
  // (its bit pattern) followed by BoxFloat; float arithmetic consumes and
  // produces boxed handles so that floats stay distinct from integers.
  BoxFloat, FAdd, FSub, FMul, FDiv, FNeg, FEq, FLt, FLe, FGt, FGe,
  // Lexical binding without a call. Bind pops one value, allocates a store
  // cell for it and pushes that address onto the environment; Unbind removes
  // the innermost binding. They make let/letrec lowering direct.
  Bind, Unbind,
  // Duplicate the top operand inside the current frame.
  Dup,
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
  // Missing tags denote integers. Reference cells contain zero-based indices
  // into this execution's heap or closure table.
  enum class ValueKind : uint8_t { Integer, Heap, Closure };
  using Tags = std::map<size_t, ValueKind>;
  struct HeapObject {
    enum class Kind : uint8_t { Tuple, Record, Variant, Float } kind = Kind::Tuple;
    std::vector<Cell> fields;
    Cell tag = 0;
    Tags field_tags;
    bool operator==(const HeapObject&) const = default;
  };
  std::vector<HeapObject> heap;
  // Pending unhandled guest exception, set by Throw.
  std::optional<Cell> exception;
  Tags stack_tags, store_tags;
  ValueKind output_kind = ValueKind::Integer;
  ValueKind exception_kind = ValueKind::Integer;
  bool typed_closures = false;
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
  // Dynamic storage limits, in entries. Zero means "unlimited" (bounded by
  // the host). The environment bound applies per environment; an out-of-range
  // lexical instruction is invalid even if that instruction is unreachable.
  struct Limits {
    size_t stack = 512, store = 256, environment = 64, closures = 64,
           continuations = 128, heap = 0;
  } limits;
  // Stop before the next instruction after this many commits in this
  // execution segment. Stop and explicit suspension take priority on their
  // own commit. Zero disables budget suspension.
  size_t suspend_after_steps = 0;
  // Retry a store/closure/heap allocation once after compacting typed state.
  // Requires typed closures and no foreign callbacks.
  bool collect_on_pressure = false;
  // Foreign operations, indexed by Opcode::CallForeign's operand. Inputs and
  // outputs are integers. A callback may inspect state during the call. An
  // operation declared may_throw can raise GuestThrow to terminate the guest.
  struct GuestThrow { Cell value; };
  struct ForeignOp {
    std::string name;
    size_t arity = 0;
    bool may_throw = false;
    bool observable = true; // all foreign calls are current trace barriers
    std::function<Result<Cell>(std::span<const Cell>, const MachineState&)> apply;
  };
  std::vector<ForeignOp> foreigns;
  // Called after each committed guest instruction, in both tiers. Exceptions
  // thrown by the observer abort execution with Internal.
  std::function<void(const StepObservation&)> step_observer;
  // In this mode only Lambda can produce a callable closure reference.
  bool typed_closures = false;
  // Make cancellation resumable instead of returning Interrupted.
  bool suspend_on_cancellation = false;
  // Try native AMD64 code for supported recorded paths. Per-step callbacks
  // select prebound replay so callback timing is identical to interpretation.
  bool native_loops = false;
  // Record an alternate path after this many matching side exits. Zero
  // disables bridging. Each bridge returns to its parent loop's header.
  size_t bridge_threshold = 0;
  size_t max_bridges = 32;
  // Optional OSR entry policy. Called on backward interpreter edges before
  // counting hotness; an empty callback preserves the default policy.
  std::function<bool(size_t header_pc)> trace_header;
};

enum class SuspendReason : uint8_t { Budget = 0, Cancellation = 1, ForeignCall = 2, GuestException = 3 };

class Suspension;

struct ExecutionResult {
  MachineState state;
  size_t steps = 0, interpreted_steps = 0, traced_steps = 0;
  size_t trace_entries = 0, completed_trace_iterations = 0, abandoned_recordings = 0;
  std::vector<LoopTrace> traces;
  std::vector<SideExit> side_exits;
  // Set on a suspension or unhandled guest exception rather than Stop. An
  // unhandled guest exception does not carry a resumable checkpoint.
  std::optional<SuspendReason> suspended;
  size_t collections = 0, reclaimed_cells = 0;
  // Immutable, reusable continuation of a budget/cancellation/Suspend exit.
  std::shared_ptr<const Suspension> checkpoint;
  size_t native_steps = 0, native_entries = 0;
  size_t native_compilations = 0, native_rejections = 0;
  size_t installed_bridges = 0, bridge_entries = 0;
};

// Starts at pc 0 with an empty CESK state except for the supplied operand stack
// (bottom first). The tape and trace cache are private to this invocation.
Result<ExecutionResult> execute(const Program&, std::span<const Cell> initial_stack = {},
                                const ExecutionOptions& = {});

// Continue from an owning checkpoint, unaffected by edits to result.state or
// the original Program. State, tape, and the closure value mode come from the
// checkpoint; limits, foreign callbacks and observers come from options.
// Counters and traces describe only the new execution segment. Reusing a
// checkpoint runs that segment again, including any foreign effects.
Result<ExecutionResult> resume(const ExecutionResult&, const ExecutionOptions& = {});

// Compact unreachable entries in typed state, tracing references from the
// operand stack, environments, continuations, output and pending exception.
// External copies of raw indices are not roots. Returns entries reclaimed.
Result<size_t> collect(MachineState&, const ExecutionOptions& = {});

// Structural verifier with unrestricted lexical indices; runtime checks value
// provenance and bound slots. `foreign_count` bounds CallForeign operands.
Result<int> verify_extended(std::span<const Instruction>, size_t foreign_count);

} // namespace limestone::traceml::cesk_theta
