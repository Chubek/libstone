#include "trace_jit.h"

#if defined(XTL_NATIVE_TRACE) && defined(__linux__) && defined(__x86_64__) && \
    __SIZEOF_LONG__ == 8 && __SIZEOF_POINTER__ == 8

#include "../runtime/internal.h"
#include <SandSLAB.hpp>
#include "xtl_trace_isa.hpp"
#ifdef XTL_TRACE_DYNAMO
#include <dynamo/normalize.hpp>
#endif

#include <array>
#include <atomic>
#include <charconv>
#include <cstring>
#include <mutex>
#include <new>
#include <sys/mman.h>

namespace {

constexpr size_t MaxSteps = 24;
constexpr size_t CacheSites = 128;
constexpr size_t NoPc = static_cast<size_t>(-1);

/* Native code uses only caller-saved registers and this private scratch
 * buffer. It neither dereferences Tcl objects nor calls into the runtime. */
struct Slot {
    long value = 0;
    long valid = 0;
};

struct Input {
    int temp;
    size_t slot;
};

struct TempSlot {
    size_t index;
    bool liveIn;
    bool known = false;
    long value = 0;
};

struct Output {
    size_t pc;
    int temp;
    size_t slot;
    bool literal;
    int lineBefore;
};

struct Exit {
    size_t pc;
    size_t outputCount;
    bool sideExit;
    int line;
};

struct Trace {
    using Entry = size_t (*)(Slot *);
    void *mapping = MAP_FAILED;
    size_t length = 0;
    Entry enter = nullptr;
    std::vector<Input> inputs;
    std::vector<Output> outputs;
    std::vector<Exit> exits;
    size_t identities = 0;

#if defined(__clang__)
    // Machine code has no compiler-emitted function type metadata.
    __attribute__((no_sanitize("function", "cfi-icall")))
#endif
    size_t run(Slot *slots) const { return enter(slots); }

    ~Trace() {
        if (mapping != MAP_FAILED) munmap(mapping, length);
    }

    bool publish(const std::vector<uint8_t> &bytes) {
        length = bytes.size();
        mapping = mmap(nullptr, length, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapping == MAP_FAILED) return false;
        std::memcpy(mapping, bytes.data(), length);
        if (mprotect(mapping, length, PROT_READ | PROT_EXEC) != 0) return false;
        enter = reinterpret_cast<Entry>(mapping);
        return true;
    }
};

struct Site {
    size_t pc = NoPc;
    unsigned hits = 0;
    std::shared_ptr<const Trace> trace;
};

struct BranchSample {
    size_t pc = NoPc;
    size_t successor = NoPc;
};

struct Profile {
    std::array<Site, CacheSites> sites;
    std::array<BranchSample, CacheSites> branches;
};

/* The VM is authoritative about numeric syntax. Guard on canonical decimal
 * only, so whitespace, base prefixes, leading zeroes, and values outside long
 * all go through its original conversion and diagnostic paths. */
bool decodeInteger(const char *text, size_t length, long &value) {
    if (!text || !length) return false;
    const char *end = text + length;
    const char *digits = text + (*text == '-');
    if (digits != end && *digits == '0' && digits + 1 != end) return false;
    auto parsed = std::from_chars(text, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

const char *arithmetic(Xtl_ILOp op) {
    switch (op) {
        case XTL_IL_ADD: return "add";
        case XTL_IL_SUB: return "sub";
        case XTL_IL_MUL: return "imul";
        case XTL_IL_AND: return "and";
        case XTL_IL_OR: return "or";
        case XTL_IL_XOR: return "xor";
        default: return nullptr;
    }
}

bool candidate(Xtl_ILOp op) {
    if (op == XTL_IL_JUMP || op == XTL_IL_JUMP_IF_FALSE) return true;
    return op == XTL_IL_CONST || arithmetic(op);
}

/* Dynamo reasons modulo 2^64. Only these identities also preserve Tcl's
 * unbounded integer result and cannot overflow a signed long. */
bool identity(Xtl_ILOp op, long value) {
#ifdef XTL_TRACE_DYNAMO
    using namespace dynamo::sem;
    namespace nz = dynamo::sem::normalize;
    Op semOp;
    nz::Rule rule;
    if (op == XTL_IL_ADD && value == 0) {
        semOp = Op::Add; rule = nz::Rule::AddZero;
    } else if (op == XTL_IL_SUB && value == 0) {
        semOp = Op::Sub; rule = nz::Rule::SubZero;
    } else if (op == XTL_IL_MUL && value == 1) {
        semOp = Op::Mul; rule = nz::Rule::MulOne;
    } else return false;
    auto rewritten = nz::apply_rule(rule, e_bin(semOp, e_var("x", 64),
                                                e_const(value, 64)));
    return rewritten && rewritten->op == Op::Var &&
           rewritten->width == 64 && rewritten->name == "x";
#else
    (void)op;
    (void)value;
    return false;
#endif
}

std::string slotMemory(size_t slot, size_t member = offsetof(Slot, value)) {
    return "[rdi+" + std::to_string(slot * sizeof(Slot) + member) + "]";
}

std::string exitLabel(size_t exit) {
    return "exit_" + std::to_string(exit);
}

void branch(sandslab::Program &code, const char *op, size_t exit) {
    code.emit(sandslab::Instruction{op, {}},
              {{"offset", exitLabel(exit), sandslab::RelativeBase::next_instruction}});
}

std::shared_ptr<const Trace> compileTrace(const Xtl_ILUnit &unit, size_t start,
                                         const Profile &profile) {
    static const auto target = sandslab::isa::parse(xtlTraceIsa);
    sandslab::Program code(target);
    auto trace = std::make_shared<Trace>();
    std::map<int, TempSlot> slots;
    size_t nextSlot = 0;
    size_t pc = start;
    int line = 0;
    bool emittedOperation = false;
    code.emit("endbr64");

    auto addExit = [&](size_t resume, bool sideExit) {
        const size_t index = trace->exits.size();
        trace->exits.push_back({resume, trace->outputs.size(), sideExit, line});
        return index;
    };
    auto load = [&](int temp, const char *reg, size_t exit) {
        auto [it, inserted] = slots.try_emplace(temp, TempSlot{nextSlot, true});
        if (inserted) trace->inputs.push_back({temp, nextSlot++});
        const auto &slot = it->second;
        if (slot.liveIn) {
            code.emit("mov_load", {{"rd", reg},
                                  {"mem", slotMemory(slot.index, offsetof(Slot, valid))}});
            code.emit("test", {{"rd", reg}, {"rs1", reg}});
            branch(code, "je", exit);
        }
        code.emit("mov_load", {{"rd", reg}, {"mem", slotMemory(slot.index)}});
    };

    for (size_t step = 0; step < MaxSteps && pc < unit.count; ++step) {
        const auto &insn = unit.insns[pc];
        if (insn.op == XTL_IL_JUMP) {
            const size_t from = pc;
            pc = insn.target;
            if (pc <= from) break;
            continue;
        }
        if (insn.op == XTL_IL_JUMP_IF_FALSE) {
            load(insn.src1, "rax", addExit(pc, true));
            code.emit("test", {{"rd", "rax"}, {"rs1", "rax"}});
            const auto &sample = profile.branches[pc % CacheSites];
            const bool taken = sample.pc == pc && sample.successor == insn.target;
            const size_t predicted = taken ? insn.target : pc + 1;
            const size_t alternate = taken ? pc + 1 : insn.target;
            if (insn.line > 0) line = insn.line;
            branch(code, taken ? "jne" : "je", addExit(alternate, true));
            emittedOperation = true;
            const size_t from = pc;
            pc = predicted;
            if (pc <= from) break;
            continue;
        }
        long constant = 0;
        if (insn.op == XTL_IL_CONST) {
            if (!insn.text || !decodeInteger(insn.text, std::strlen(insn.text), constant))
                break;
            code.emit("mov_imm", {{"rd", "rax"}, {"imm", constant}});
        } else if (const char *op = arithmetic(insn.op)) {
            const size_t exit = addExit(pc, true);
            auto rhs = slots.find(insn.src2);
            const bool simplified = rhs != slots.end() && rhs->second.known &&
                                    identity(insn.op, rhs->second.value);
            load(insn.src1, "rax", exit);
            if (simplified) {
                trace->identities++;
            } else {
                load(insn.src2, "rcx", exit);
                code.emit(op, {{"rd", "rax"}, {"rs1", "rcx"}});
                branch(code, "jo", exit);
            }
            emittedOperation = true;
        } else {
            break;
        }

        const size_t dst = nextSlot++;
        slots.insert_or_assign(insn.dst, TempSlot{dst, false,
                                                 insn.op == XTL_IL_CONST, constant});
        code.emit("mov_store", {{"rs1", "rax"}, {"mem", slotMemory(dst)}});
        bool literal = insn.op == XTL_IL_CONST;
        trace->outputs.push_back({pc, insn.dst, dst, literal, line});
        if (!literal && insn.line > 0) line = insn.line;
        ++pc;
    }

    if (!emittedOperation) return {};
    branch(code, "jmp", addExit(pc, false));
    for (size_t exit = 0; exit < trace->exits.size(); ++exit) {
        code.label(exitLabel(exit));
        code.emit("mov_eax_imm32", {{"imm", exit}});
        code.emit("ret");
    }

    if (!trace->publish(code.compile().bytes)) return {};
    return trace;
}

} // namespace

struct Xtl_TraceCache {
    std::mutex mutex;
    std::unique_ptr<Profile> profile;
    std::atomic<size_t> compiled{0};
    std::atomic<size_t> entered{0};
    std::atomic<size_t> sideExits{0};
    std::atomic<size_t> identities{0};
};

Xtl_TraceCache *Xtl_TraceCacheCreate(void) {
    return new (std::nothrow) Xtl_TraceCache;
}

void Xtl_TraceCacheClear(Xtl_TraceCache *cache) {
    if (!cache) return;
    std::lock_guard lock(cache->mutex);
    cache->profile.reset();
}

void Xtl_TraceCacheDestroy(Xtl_TraceCache *cache) {
    delete cache;
}

int Xtl_TraceNativeAvailable(void) {
    void *probe = mmap(nullptr, 1, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (probe == MAP_FAILED) return 0;
    int supported = mprotect(probe, 1, PROT_READ | PROT_EXEC) == 0;
    munmap(probe, 1);
    return supported;
}

Xtl_TraceStats Xtl_TraceCacheStats(const Xtl_TraceCache *cache) {
    if (!cache) return {};
    return {cache->compiled.load(std::memory_order_relaxed),
            cache->entered.load(std::memory_order_relaxed),
            cache->sideExits.load(std::memory_order_relaxed),
            cache->identities.load(std::memory_order_relaxed)};
}

void Xtl_TraceObserveBranch(const Xtl_ILUnit *unit, size_t pc, size_t successor) {
    auto *cache = unit->traceCache;
    if (!cache) return;
    std::lock_guard lock(cache->mutex);
    if (cache->profile) cache->profile->branches[pc % CacheSites] = {pc, successor};
}

size_t Xtl_TraceDispatch(const Xtl_ILUnit *unit, size_t pc,
                         Xtl_Obj **tmps, int *last, int *errorLine) {
    auto *cache = unit->traceCache;
    if (!cache || !candidate(unit->insns[pc].op)) return pc;

    std::shared_ptr<const Trace> trace;
    try {
        std::lock_guard lock(cache->mutex);
        if (!cache->profile) cache->profile = std::make_unique<Profile>();
        auto &profile = *cache->profile;
        auto &site = profile.sites[pc % CacheSites];
        if (site.pc != pc) site = Site{pc, 0, {}};
        if (site.hits < XTL_TRACE_HOT_THRESHOLD &&
            ++site.hits == XTL_TRACE_HOT_THRESHOLD) {
            site.trace = compileTrace(*unit, pc, profile);
            if (site.trace) {
                cache->compiled.fetch_add(1, std::memory_order_relaxed);
                cache->identities.fetch_add(site.trace->identities, std::memory_order_relaxed);
            }
        }
        trace = site.trace;
    } catch (...) {
        return pc;
    }
    if (!trace) return pc;

    std::array<Slot, MaxSteps * 3> slots{};
    for (const auto &input : trace->inputs) {
        Xtl_Obj *obj = tmps[input.temp];
        /* Do not force a string conversion or invoke a custom object callback
         * before the interpreter would have consumed the operand. */
        if (obj && !obj->hasDouble && !obj->stringInvalid && !obj->byteArrayDirty &&
            obj->length > 0 && decodeInteger(obj->bytes, obj->length, slots[input.slot].value))
            slots[input.slot].valid = 1;
    }

    cache->entered.fetch_add(1, std::memory_order_relaxed);
    const Exit &exit = trace->exits[trace->run(slots.data())];
    for (size_t i = 0; i < exit.outputCount; ++i) {
        const auto &output = trace->outputs[i];
        const auto &insn = unit->insns[output.pc];
        if (errorLine && output.lineBefore > 0) *errorLine = output.lineBefore;
        Xtl_Obj *obj = output.literal
            ? Xtl_NewStringObj(insn.text, -1)
            : Xtl_NewIntObj(slots[output.slot].value);
        if (!obj) {
            cache->sideExits.fetch_add(1, std::memory_order_relaxed);
            return output.pc;
        }
        Xtl_DecrRefCount(tmps[output.temp]);
        tmps[output.temp] = obj;
        *last = output.temp;
    }
    if (errorLine && exit.line > 0) *errorLine = exit.line;
    if (exit.sideExit) cache->sideExits.fetch_add(1, std::memory_order_relaxed);
    return exit.pc;
}

#else

Xtl_TraceCache *Xtl_TraceCacheCreate(void) { return nullptr; }
void Xtl_TraceCacheClear(Xtl_TraceCache *) {}
void Xtl_TraceCacheDestroy(Xtl_TraceCache *) {}
int Xtl_TraceNativeAvailable(void) { return 0; }
Xtl_TraceStats Xtl_TraceCacheStats(const Xtl_TraceCache *) { return {}; }
size_t Xtl_TraceDispatch(const Xtl_ILUnit *, size_t pc, Xtl_Obj **, int *, int *) { return pc; }
void Xtl_TraceObserveBranch(const Xtl_ILUnit *, size_t, size_t) {}

#endif
