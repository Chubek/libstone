#pragma once

// Native trace compilation (W4).
//
// The portable CESK-Theta trace engine is always available and remains the
// reference semantics. This interface adds an *optional* native tier. A target
// either compiles a verified trace_ir::Trace into executable memory and runs it,
// or reports Unsupported; it never silently degrades to a different semantics.
//
// Native lowering supports straight-line integer and Boolean trace IR, fixed
// store/stack accesses, and guards with scalar recovery slots. Foreign calls,
// loops, and operations requiring hidden CESK-Theta state are unsupported.
// The total trace cost must fit the default portable execution step budget.
// The native entry ABI is internal to run(); code() is for inspection.

#include "trace_ir.hpp"

namespace limestone::traceml::jit {

enum class Target : uint8_t { Portable, Amd64SysV };
const char* target_name(Target);
// True when this build can actually emit and execute code for the target.
// Portable execution is provided by trace_ir::run, not this backend.
bool available(Target);

struct Limits {
  size_t code_bytes = 1u << 20;
  size_t stack_bytes = 64u << 10; // Per-run spill/result frame, on the host heap.
  size_t max_traces = 64;        // Reserved for a trace cache; compile() has no cache.
};

// Live red state handed to generated code. The layout is fixed and mirrored by
// the generated prologue; changing it requires a new ABI version.
struct TraceContext {
  int64_t* store = nullptr;
  size_t store_size = 0;
  int64_t* stack = nullptr;
  size_t stack_size = 0;
  int64_t* scratch = nullptr; // Reserved; native spills use a private frame.
  size_t scratch_size = 0;
};

// Foreign helper callable from generated code: (ctx, args, count, out) -> 0|err.
using Helper = int (*)(TraceContext*, const int64_t*, size_t, int64_t*);

struct CompileOptions {
  Limits limits;
  std::vector<Helper> helpers; // Reserved; Op::Call is unsupported.
};

enum class OutcomeKind { Completed, GuardExit, Error };
struct Outcome {
  OutcomeKind kind = OutcomeKind::Completed;
  uint32_t guard_id = 0;
  size_t resume_pc = 0;
  int64_t result = 0;
  std::string message;
};

namespace detail { struct CompiledCode; }

class CompiledTrace {
public:
  CompiledTrace() = default;
  Target target() const;
  std::span<const uint8_t> code() const;
  std::span<const size_t> resume_pcs() const; // Ascending guard-id order.
  std::string_view disassembly() const;       // Bytes grouped by trace IR operation.

private:
  explicit CompiledTrace(std::shared_ptr<const detail::CompiledCode> owner)
      : owner_(std::move(owner)) {}
  std::shared_ptr<const detail::CompiledCode> owner_;

  friend Result<CompiledTrace> compile(const trace_ir::Trace&, Target, const CompileOptions&);
  friend Result<Outcome> run(const CompiledTrace&, TraceContext&);
};

Result<CompiledTrace> compile(const trace_ir::Trace&, Target, const CompileOptions& = {});

// Executes a compiled trace once. Store and stack must be writable extents
// of their stated lengths and stable for the call. Out-of-bounds accesses
// return Conflict without committing that access; prior effects remain.
// Guard exits apply recovery slots and return the interpreter resume PC.
Result<Outcome> run(const CompiledTrace&, TraceContext&);

// Version string of the native backend, for feature discovery.
std::string backend_version();

} // namespace limestone::traceml::jit
