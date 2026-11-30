#pragma once

// Native trace compilation (W4).
//
// The portable CESK-Theta trace engine is always available and remains the
// reference semantics. This interface adds an *optional* native tier. A target
// either compiles a verified trace_ir::Trace into executable memory and runs it,
// or reports Unsupported; it never silently degrades to a different semantics.
//
// ABI (documented, AMD64 System V):
//   int64_t trace_entry(TraceContext *ctx)
//     rdi = ctx, returns 0 on normal completion, or the guard id that failed.
//   The generated code may read/write ctx->store / ctx->stack only through the
//   accessors below; the JIT never assumes a particular C++ layout beyond it.

#include "trace_ir.hpp"

namespace limestone::traceml::jit {

enum class Target : uint8_t { Portable, Amd64SysV };
const char* target_name(Target);
// True when this build can actually emit and execute code for the target.
bool available(Target);

struct Limits {
  size_t code_bytes = 1u << 20;
  size_t stack_bytes = 64u << 10;
  size_t max_traces = 64;
};

// Live red state handed to generated code. The layout is fixed and mirrored by
// the generated prologue; changing it requires a new ABI version.
struct TraceContext {
  int64_t* store = nullptr;
  size_t store_size = 0;
  int64_t* stack = nullptr;
  size_t stack_size = 0;
  int64_t* scratch = nullptr; // 64 spill slots owned by the caller
  size_t scratch_size = 0;
};

// Foreign helper callable from generated code: (ctx, args, count, out) -> 0|err.
using Helper = int (*)(TraceContext*, const int64_t*, size_t, int64_t*);

struct CompiledTrace {
  Target target = Target::Portable;
  std::shared_ptr<const void> owner; // keeps the mapping alive
  const uint8_t* code = nullptr;
  size_t size = 0;
  // Guard id -> interpreter resume pc, in guard-id order.
  std::vector<size_t> resume_pcs;
  std::string disassembly;
};

struct CompileOptions {
  Limits limits;
  std::vector<Helper> helpers; // indexed by Inst::imm for Op::Call
};

Result<CompiledTrace> compile(const trace_ir::Trace&, Target, const CompileOptions& = {});

enum class OutcomeKind { Completed, GuardExit, Error };
struct Outcome {
  OutcomeKind kind = OutcomeKind::Completed;
  uint32_t guard_id = 0;
  size_t resume_pc = 0;
  int64_t result = 0;
  std::string message;
};

// Executes a compiled trace once. The caller supplies live red state; the JIT
// validates bounds before every access and reports Conflict on violation.
Result<Outcome> run(const CompiledTrace&, TraceContext&);

// Version string of the native backend, for feature discovery.
std::string backend_version();

} // namespace limestone::traceml::jit
