#include "jit.hpp"

#include <bit>
#include <cstddef>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>

#if defined(__x86_64__) && !defined(__ILP32__) && \
    (defined(__linux__) || defined(__FreeBSD__))
#define TRACEML_AMD64_SYSV 1
#include <sys/mman.h>
#endif

namespace limestone::traceml::jit {

const char* target_name(Target target) {
  switch (target) {
    case Target::Portable: return "portable";
    case Target::Amd64SysV: return "amd64-sysv";
  }
  return "unknown";
}

std::string backend_version() { return "traceml-amd64-sysv/1"; }

namespace detail {

struct CompiledCode {
  void* mapping = nullptr;
  size_t size = 0;
  size_t frame_slots = 0;
  std::unordered_map<uint32_t, size_t> resume_pcs;
  std::vector<size_t> ordered_resume_pcs;
  std::string listing;

  CompiledCode() = default;
  CompiledCode(const CompiledCode&) = delete;
  CompiledCode& operator=(const CompiledCode&) = delete;
  ~CompiledCode() {
#ifdef TRACEML_AMD64_SYSV
    if (mapping) munmap(mapping, size);
#endif
  }
};

} // namespace detail

Target CompiledTrace::target() const { return owner_ ? Target::Amd64SysV : Target::Portable; }
std::span<const uint8_t> CompiledTrace::code() const {
  if (!owner_) return {};
  return {static_cast<const uint8_t*>(owner_->mapping), owner_->size};
}
std::span<const size_t> CompiledTrace::resume_pcs() const {
  if (!owner_) return {};
  return owner_->ordered_resume_pcs;
}
std::string_view CompiledTrace::disassembly() const {
  if (!owner_) return {};
  return owner_->listing;
}

#ifdef TRACEML_AMD64_SYSV
namespace {

using trace_ir::DeoptSlot;
using trace_ir::GuardInfo;
using trace_ir::Inst;
using trace_ir::Op;
using trace_ir::Trace;

static_assert(sizeof(size_t) == 8 && sizeof(int64_t*) == 8);

constexpr int64_t bounds_fault = -1;
constexpr int64_t division_fault = -2;
constexpr int64_t shift_fault = -3;
constexpr int64_t overflow_fault = -4;

// The lowering uses only volatile registers: rdi is TraceContext*, rsi is
// the private spill frame, rax/rcx are operands, rdx is a temporary (or the
// implicit high dividend/remainder). There are no native calls or stack pushes.
enum Reg : uint8_t { rax = 0, rcx = 1, rdx = 2, rsi = 6, rdi = 7 };
enum Condition : uint8_t {
  overflow = 0, equal = 4, not_equal = 5, below_equal = 6, above = 7,
  less = 12, greater_equal = 13, less_equal = 14, greater = 15
};

struct Label {
  std::optional<size_t> position;
  std::vector<size_t> forward_jumps;
};

// This emitter only needs low-register REX.W forms, disp32 memory operands,
// one indexed cell operand, and rel32 branches. No external relocations.
class Emitter {
public:
  explicit Emitter(size_t limit) : limit_(limit) {}

  std::vector<uint8_t> bytes;
  std::vector<std::pair<size_t, std::string>> annotations;

  void mark(std::string name) { annotations.emplace_back(bytes.size(), std::move(name)); }

  void emit(std::initializer_list<uint8_t> data) {
    if (data.size() > limit_ - bytes.size())
      throw Error{Error::Code::ResourceLimit, "TraceML JIT code byte limit exceeded"};
    bytes.insert(bytes.end(), data);
  }

  void immediate(Reg dst, int64_t value) {
    emit({0x48, uint8_t(0xb8 + dst)}); // movabs dst, imm64
    const auto bits = std::bit_cast<uint64_t>(value);
    for (unsigned shift = 0; shift < 64; shift += 8) emit({uint8_t(bits >> shift)});
  }

  void reg(uint8_t opcode, Reg source, Reg dest) {
    emit({0x48, opcode, modrm(3, source, dest)});
  }

  void disp(uint8_t opcode, Reg field, Reg base, uint32_t displacement) {
    emit({0x48, opcode, modrm(2, field, base)});
    emit32(displacement);
  }

  void load(Reg dst, uint32_t vreg) { disp(0x8b, dst, rsi, vreg * 8); }
  void save(uint32_t vreg) { disp(0x89, rax, rsi, vreg * 8); }

  // mov rax, [rdx + rcx*8] or mov [rdx + rcx*8], rax.
  void cell(uint8_t opcode) { emit({0x48, opcode, 0x04, uint8_t(0xc0 | (rcx << 3) | rdx)}); }

  void set(Condition condition, Reg dst) {
    emit({0x0f, uint8_t(0x90 + condition), modrm(3, 0, dst)}); // setcc dst.low
    emit({0x0f, 0xb6, modrm(3, dst, dst)}); // movzx dst.dword, dst.low
  }

  void branch(Condition condition, Label& target) {
    emit({0x0f, uint8_t(0x80 + condition)});
    relative(target);
  }

  void jump(Label& target) {
    emit({0xe9});
    relative(target);
  }

  void bind(Label& label) {
    label.position = bytes.size();
    for (size_t from : label.forward_jumps) patch(from, *label.position);
  }

  void status(int64_t value) {
    immediate(rax, value);
    emit({0xc3}); // ret
  }

private:
  size_t limit_;

  static uint8_t modrm(unsigned mode, unsigned field, Reg base) {
    return uint8_t((mode << 6) | (field << 3) | base);
  }

  void emit32(uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) emit({uint8_t(value >> shift)});
  }

  void patch(size_t from, size_t to) {
    // The code limit caps both offsets at INT32_MAX.
    const auto delta = static_cast<uint32_t>(int64_t(to) - int64_t(from + 4));
    for (unsigned i = 0; i < 4; ++i) bytes[from + i] = uint8_t(delta >> (i * 8));
  }

  void relative(Label& label) {
    const size_t from = bytes.size();
    emit32(0);
    if (label.position) patch(from, *label.position);
    else label.forward_jumps.push_back(from);
  }
};

class Lowering {
public:
  Lowering(size_t limit, const Trace& trace) : out(limit) {
    for (const GuardInfo& guard : trace.guards) guards_.emplace(guard.id, &guard);
  }

  Emitter out;

  void emit_trace(const Trace& trace) {
    out.mark("entry");
    out.emit({0xf3, 0x0f, 0x1e, 0xfa}); // endbr64 (for CET indirect branch tracking)
    for (const Inst& inst : trace.code) {
      out.mark(trace_ir::op_name(inst.op));
      emit_inst(inst);
    }
    emit_fault(bounds_, bounds_fault, "bounds fault");
    emit_fault(division_, division_fault, "division fault");
    emit_fault(shift_, shift_fault, "shift fault");
    emit_fault(overflow_, overflow_fault, "overflow fault");
  }

private:
  std::unordered_map<uint32_t, const GuardInfo*> guards_;
  Label bounds_, division_, shift_, overflow_;

  void address_cell(bool store, uint64_t index, bool check) {
    constexpr auto max_index = (std::numeric_limits<std::ptrdiff_t>::max() / sizeof(int64_t)) - 1;
    if (check && index > max_index) {
      out.jump(bounds_);
      return;
    }
    const auto ptr_offset = store ? offsetof(TraceContext, store) : offsetof(TraceContext, stack);
    const auto size_offset = store ? offsetof(TraceContext, store_size) : offsetof(TraceContext, stack_size);
    out.immediate(rcx, std::bit_cast<int64_t>(index));
    if (check) {
      out.disp(0x39, rcx, rdi, size_offset); // cmp [ctx.size], rcx
      out.branch(below_equal, bounds_);
    }
    out.disp(0x8b, rdx, rdi, ptr_offset);
    if (check) {
      out.reg(0x85, rdx, rdx); // test rdx, rdx
      out.branch(equal, bounds_);
    }
  }

  void emit_guard_exit(uint32_t id) {
    const auto& deopt = guards_.at(id)->deopt;
    // Validate all destinations first: failed materialization must not commit
    // only a prefix of the recovery writes.
    for (const DeoptSlot& slot : deopt) {
      if (slot.is_store) address_cell(true, slot.store_slot, true);
      if (slot.is_stack) address_cell(false, slot.stack_slot, true);
    }
    for (const DeoptSlot& slot : deopt) {
      out.load(rax, slot.vreg);
      if (slot.is_store) {
        address_cell(true, slot.store_slot, false);
        out.cell(0x89);
      }
      if (slot.is_stack) {
        address_cell(false, slot.stack_slot, false);
        out.cell(0x89);
      }
    }
    out.status(id);
  }

  void emit_guard(const Inst& inst) {
    Label pass;
    out.load(rax, inst.inputs[0]);
    if (inst.op == Op::Guard) {
      out.immediate(rcx, inst.imm);
      out.reg(0x39, rcx, rax); // cmp rax, rcx
      out.branch(equal, pass);
    } else {
      out.reg(0x85, rax, rax); // test rax, rax
      out.branch(not_equal, pass);
    }
    emit_guard_exit(inst.aux);
    out.bind(pass);
  }

  void emit_fault(Label& label, int64_t status, const char* name) {
    if (label.forward_jumps.empty()) return;
    out.mark(name);
    out.bind(label);
    out.status(status);
  }

  void divide(bool remainder) {
    out.reg(0x85, rcx, rcx); // test divisor for zero
    out.branch(equal, division_);
    Label safe;
    out.emit({0x48, 0x83, 0xf9, 0xff}); // cmp rcx, -1
    out.branch(not_equal, safe);
    out.immediate(rdx, std::numeric_limits<int64_t>::min());
    out.reg(0x39, rdx, rax); // cmp rax, rdx
    out.branch(equal, division_);
    out.bind(safe);
    out.emit({0x48, 0x99, 0x48, 0xf7, 0xf9}); // cqo; idiv rcx
    if (remainder) out.reg(0x89, rdx, rax);
  }

  void emit_inst(const Inst& inst) {
    switch (inst.op) {
      case Op::Nop: out.emit({0x90}); return;
      case Op::Return:
        out.load(rax, inst.inputs[0]);
        out.save(0);
        out.status(0);
        return;
      case Op::Finish: out.status(0); return;
      case Op::Guard: case Op::GuardTrue: emit_guard(inst); return;
      case Op::Exit: emit_guard_exit(static_cast<uint32_t>(inst.imm)); return;
      case Op::StoreSlot: case Op::StoreStack:
        address_cell(inst.op == Op::StoreSlot, inst.imm, true);
        out.load(rax, inst.inputs[0]);
        out.cell(0x89);
        return;
      default: break;
    }

    if (!inst.inputs.empty()) out.load(rax, inst.inputs[0]);
    if (inst.inputs.size() == 2) out.load(rcx, inst.inputs[1]);
    switch (inst.op) {
      case Op::ConstInt: out.immediate(rax, inst.imm); break;
      case Op::ConstBool: out.immediate(rax, inst.imm != 0); break;
      case Op::Copy: break;
      case Op::Add: case Op::CheckedAdd: out.reg(0x01, rcx, rax); break;
      case Op::Sub: case Op::CheckedSub: out.reg(0x29, rcx, rax); break;
      case Op::Mul: case Op::CheckedMul: out.emit({0x48, 0x0f, 0xaf, 0xc1}); break; // imul
      case Op::Neg: case Op::CheckedNeg: out.emit({0x48, 0xf7, 0xd8}); break; // neg
      case Op::Div: case Op::Mod: divide(inst.op == Op::Mod); break;
      case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge: {
        constexpr Condition cc[]{equal, not_equal, less, less_equal, greater, greater_equal};
        out.reg(0x39, rcx, rax); // cmp rax, rcx
        out.set(cc[static_cast<unsigned>(inst.op) - static_cast<unsigned>(Op::Eq)], rax);
        break;
      }
      case Op::Not:
        out.reg(0x85, rax, rax);
        out.set(equal, rax);
        break;
      case Op::And: case Op::Or:
        out.reg(0x85, rax, rax);
        out.set(not_equal, rax);
        out.reg(0x85, rcx, rcx);
        out.set(not_equal, rcx);
        out.reg(inst.op == Op::And ? 0x21 : 0x09, rcx, rax);
        break;
      case Op::BitAnd: out.reg(0x21, rcx, rax); break;
      case Op::BitOr: out.reg(0x09, rcx, rax); break;
      case Op::BitXor: out.reg(0x31, rcx, rax); break;
      case Op::Shl: case Op::Shr:
        out.emit({0x48, 0x83, 0xf9, 63}); // cmp rcx, 63
        out.branch(above, shift_); // unsigned comparison rejects negative counts too
        out.emit({0x48, 0xd3, uint8_t(inst.op == Op::Shl ? 0xe0 : 0xf8)}); // shl/sar rax, cl
        break;
      case Op::LoadSlot: case Op::LoadStack:
        address_cell(inst.op == Op::LoadSlot, inst.imm, true);
        out.cell(0x8b);
        break;
      default:
        throw Error{Error::Code::Unsupported,
                    std::string("TraceML JIT cannot lower ") + trace_ir::op_name(inst.op)};
    }
    if (inst.op >= Op::CheckedAdd && inst.op <= Op::CheckedNeg)
      out.branch(overflow, overflow_);
    out.save(inst.dst);
  }
};

std::string listing(const Emitter& out) {
  std::ostringstream text;
  text << std::hex << std::setfill('0');
  for (size_t i = 0; i < out.annotations.size(); ++i) {
    const auto& [offset, name] = out.annotations[i];
    const size_t end = i + 1 < out.annotations.size() ? out.annotations[i + 1].first : out.bytes.size();
    text << std::setw(6) << offset << "  " << name << ':';
    for (size_t j = offset; j < end; ++j) text << ' ' << std::setw(2) << unsigned(out.bytes[j]);
    text << '\n';
  }
  return text.str();
}

Result<int> load_code(detail::CompiledCode& owner, std::span<const uint8_t> code) {
  void* mapping = mmap(nullptr, code.size(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mapping == MAP_FAILED)
    return Result<int>::err({Error::Code::Unsupported, "TraceML JIT could not allocate writable code"});
  if (!mapping) {
    munmap(mapping, code.size());
    return Result<int>::err({Error::Code::Unsupported, "TraceML JIT received a null mapping"});
  }
  owner.size = code.size();
  owner.mapping = mapping;
  std::memcpy(mapping, code.data(), code.size());
  auto* begin = static_cast<char*>(mapping);
  __builtin___clear_cache(begin, begin + code.size());
  if (mprotect(owner.mapping, code.size(), PROT_READ | PROT_EXEC) != 0)
    return Result<int>::err({Error::Code::Unsupported, "TraceML JIT could not make code executable"});
  return Result<int>::ok(0);
}

} // namespace
#endif

bool available(Target target) {
#ifdef TRACEML_AMD64_SYSV
  if (target == Target::Amd64SysV) {
    // Some otherwise supported hosts prohibit making a private mapping executable.
    static const bool executable = [] {
      detail::CompiledCode probe;
      constexpr uint8_t ret[]{0xc3};
      return bool(load_code(probe, ret));
    }();
    return executable;
  }
#else
  (void)target;
#endif
  return false;
}

Result<CompiledTrace> compile(const trace_ir::Trace& trace, Target target, const CompileOptions& options) {
#ifdef TRACEML_AMD64_SYSV
  if (available(target)) {
    if (trace.recorded_steps)
      return Result<CompiledTrace>::err({Error::Code::Unsupported, "recorded trace requires full CESK-Theta state"});
    try {
      const auto valid = trace_ir::verify(trace);
      if (!valid) return Result<CompiledTrace>::err(valid.error());

      constexpr auto max_displacement = size_t(std::numeric_limits<int32_t>::max());
      if (trace.next_vreg > std::min(options.limits.stack_bytes, max_displacement) / sizeof(int64_t))
        return Result<CompiledTrace>::err({Error::Code::ResourceLimit, "TraceML JIT spill frame limit exceeded"});
      // The maximum cost of a straight-line trace is statically known, even
      // after portable optimization has folded or removed instructions.
      size_t step_budget = trace_ir::TraceRuntime{}.step_limit;
      for (const auto& inst : trace.code) {
        if (inst.skipped_before >= step_budget)
          return Result<CompiledTrace>::err({Error::Code::ResourceLimit,
                                            "TraceML JIT trace exceeds the portable default step limit"});
        step_budget -= inst.skipped_before + 1;
      }

      Lowering lowering(std::min(options.limits.code_bytes, max_displacement), trace);
      lowering.emit_trace(trace);
      auto owner = std::make_shared<detail::CompiledCode>();
      owner->frame_slots = trace.next_vreg;
      std::vector<std::pair<uint32_t, size_t>> guards;
      for (const auto& guard : trace.guards) {
        owner->resume_pcs.emplace(guard.id, guard.resume_pc);
        guards.emplace_back(guard.id, guard.resume_pc);
      }
      std::sort(guards.begin(), guards.end());
      for (const auto& [id, pc] : guards) owner->ordered_resume_pcs.push_back(pc);
      owner->listing = listing(lowering.out);
      const auto loaded = load_code(*owner, lowering.out.bytes);
      if (!loaded) return Result<CompiledTrace>::err(loaded.error());
      return Result<CompiledTrace>::ok(CompiledTrace(std::move(owner)));
    } catch (const Error& error) {
      return Result<CompiledTrace>::err(error);
    } catch (const std::bad_alloc&) {
      return Result<CompiledTrace>::err({Error::Code::ResourceLimit, "TraceML JIT ran out of memory while compiling"});
    }
  }
#else
  (void)trace;
  (void)target;
  (void)options;
#endif
  return Result<CompiledTrace>::err({Error::Code::Unsupported, "requested TraceML JIT target is unavailable"});
}

#if defined(TRACEML_AMD64_SYSV) && defined(__clang__)
// The generated entry has no Clang indirect-call sanitizer type metadata.
__attribute__((no_sanitize("function")))
#endif
Result<Outcome> run(const CompiledTrace& compiled, TraceContext& context) {
#ifdef TRACEML_AMD64_SYSV
  const auto owner = compiled.owner_;
  if (!owner) return Result<Outcome>::err({Error::Code::InvalidArgument, "empty TraceML JIT handle"});

  std::vector<int64_t> frame;
  try {
    frame.resize(owner->frame_slots);
  } catch (const std::bad_alloc&) {
    return Result<Outcome>::err({Error::Code::ResourceLimit, "could not allocate the TraceML JIT spill frame"});
  }
  // Internal SysV ABI: rdi points to the context, rsi to the per-run frame.
  // rax returns 0 on success (frame[0] holds the result), a positive guard
  // id on exit, or a negative fault code.
  using Entry = int64_t (*)(const TraceContext*, int64_t*);
  const auto entry = reinterpret_cast<Entry>(owner->mapping);
  const TraceContext slots = context;
  const auto status = entry(&slots, frame.data());
  switch (status) {
    case 0: return Result<Outcome>::ok({OutcomeKind::Completed, 0, 0, frame[0], {}});
    case bounds_fault:
      return Result<Outcome>::err({Error::Code::Conflict, "TraceML JIT store or stack access is out of bounds"});
    case division_fault:
      return Result<Outcome>::err({Error::Code::InvalidArgument, "TraceML JIT invalid signed division or remainder"});
    case shift_fault:
      return Result<Outcome>::err({Error::Code::InvalidArgument, "TraceML JIT shift count is outside [0, 63]"});
    case overflow_fault:
      return Result<Outcome>::err({Error::Code::InvalidArgument, "TraceML JIT signed integer overflow"});
    default: break;
  }
  if (status > 0 && status <= std::numeric_limits<uint32_t>::max()) {
    const auto id = static_cast<uint32_t>(status);
    const auto guard = owner->resume_pcs.find(id);
    if (guard != owner->resume_pcs.end())
      return Result<Outcome>::ok({OutcomeKind::GuardExit, id, guard->second, 0, {}});
  }
  return Result<Outcome>::err({Error::Code::Internal, "TraceML JIT returned an unknown status"});
#else
  (void)compiled;
  (void)context;
  return Result<Outcome>::err({Error::Code::Unsupported, "TraceML JIT target is unavailable"});
#endif
}

} // namespace limestone::traceml::jit
