#pragma once
/// @file tape.hpp
/// @implstring Lower verified executable bytecode (`bytecode.hpp`) into the
/// VMWeave tape ABI pinned by `vmweave/ccamr_bytecode.lua` and
/// `amalgam8/Opcodes.am8`: fixed opcode numbers, one flat constant pool per
/// prototype, operand cells in the exact order the spec declares, plus
/// frames/upvalues/call/error/yield metadata. `lower_to_tape` rejects every
/// instruction whose operands the pinned tape ABI cannot carry instead of
/// emitting a tape that drops information. `verify_tape` is the runtime gate;
/// `tape_to_program` reconstructs the bytecode form for round-trip tests.
/// This is a tape representation, not native code and not complete Lua.
#include "bytecode.hpp"
#include "diagnostic.hpp"
#include "generated_opcodes.hpp"
#include "value.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ccamr {
namespace vmweave {

/// Version of the tape container/ABI package. Bumped for incompatible layout.
/// 2: real `Tape` container with operand cells (1 was the Program-level
/// runtime placeholder).
/// 3: `SETLIST` carries all four bytecode operands (`a,b,c,aux`) instead of
///    dropping `aux`; table constructors with a trailing multi-result call are
///    now lowerable rather than refused.
inline constexpr std::uint32_t kTapeAbiVersion = 3;

/// Number of real opcodes (`CCAMR_OP_COUNT` is the sentinel).
inline constexpr std::uint32_t kOpcodeCount =
    static_cast<std::uint32_t>(CCAMR_OP_COUNT);

/// Opcode name table, index == `ccamr_opcode` value. Amalgam8's
/// `amalgam8/Opcodes.am8`, `generated_opcodes.hpp` and
/// `vmweave/ccamr_bytecode.lua` must agree with this order;
/// tests/backend_test.cpp checks all four.
inline const char* opcode_name(std::uint32_t opcode) noexcept {
    static constexpr const char* names[] = {
        "NOP", "LOADK", "LOADNIL", "LOADBOOL", "MOVE", "VARARG",
        "ADD", "SUB", "MUL", "DIV", "IDIV", "MOD", "POW", "CONCAT",
        "UNM", "LEN", "BNOT", "BAND", "BOR", "BXOR", "SHL", "SHR",
        "EQ", "NE", "LT", "LE", "GT", "GE", "NOT", "NEWTABLE",
        "GETTABLE", "GETFIELD", "GETINDEX", "GETTABLERAW", "GETFIELDRAW",
        "GETINDEXRAW", "SETTABLE", "SETFIELD", "SETINDEX", "SETTABLERAW",
        "SETFIELDRAW", "SETINDEXRAW", "SETLIST", "CALL", "TAILCALL",
        "CLOSURE", "GETUPVAL", "SETUPVAL", "CLOSE", "TBC", "ERROR",
        "YIELD", "SAFEPOINT", "JMP", "BRANCH", "RETURN", "METHOD",
        "MM", "MMUN", "GETMETATABLE", "SETMETATABLE", "RESUME"};
    return opcode < kOpcodeCount ? names[opcode] : "<invalid>";
}

/// Maximum operand cells pinned by the VMWeave spec (METHOD uses five).
inline constexpr std::size_t kTapeMaxOperands = 5;

/// Operand values are non-negative cells: either an ordinary operand bounded
/// by `kMaxOperand` or the open-list sentinel. The generated VMWeave validator
/// rejects negative operands, so nothing negative is ever emitted.
inline constexpr std::int64_t kTapeOpenOperand =
    static_cast<std::int64_t>(kOpen);
inline constexpr std::int64_t kTapeMaxOperand =
    static_cast<std::int64_t>(kMaxOperand);

/// Bytecode operand fields, in the order they appear in `Instruction`.
enum TapeField : std::int8_t {
    kFieldA = 0, kFieldB = 1, kFieldC = 2, kFieldD = 3, kFieldAux = 4,
    kFieldNone = -1
};

/// Which `Instruction` fields a tape instruction carries and in what order.
/// This is the single mapping used by lowering and by `tape_to_program`; it
/// mirrors the operand column in docs/bytecode.md.
struct TapeOperandMap {
    std::uint8_t count = 0;
    std::array<std::int8_t, kTapeMaxOperands> fields = {
        kFieldNone, kFieldNone, kFieldNone, kFieldNone, kFieldNone};
};

/// Operand-count table pinned by `vmweave/ccamr_bytecode.lua`. Must agree with
/// the spec; tests/backend_test.cpp parses the spec and compares all 62.
inline std::uint32_t pinned_operand_count(std::uint32_t opcode) noexcept {
    switch (opcode) {
    case CCAMR_OP_NOP: return 0;
    case CCAMR_OP_LOADNIL: case CCAMR_OP_CLOSE: case CCAMR_OP_TBC:
    case CCAMR_OP_ERROR: case CCAMR_OP_SAFEPOINT: case CCAMR_OP_JMP: return 1;
    case CCAMR_OP_LOADK: case CCAMR_OP_LOADBOOL: case CCAMR_OP_MOVE:
    case CCAMR_OP_VARARG: case CCAMR_OP_UNM: case CCAMR_OP_LEN:
    case CCAMR_OP_BNOT: case CCAMR_OP_NOT: case CCAMR_OP_TAILCALL:
    case CCAMR_OP_CLOSURE: case CCAMR_OP_GETUPVAL: case CCAMR_OP_SETUPVAL:
    case CCAMR_OP_GETMETATABLE: case CCAMR_OP_SETMETATABLE:
    case CCAMR_OP_RETURN: case CCAMR_OP_YIELD: return 2;
    case CCAMR_OP_ADD: case CCAMR_OP_SUB: case CCAMR_OP_MUL:
    case CCAMR_OP_DIV: case CCAMR_OP_IDIV: case CCAMR_OP_MOD:
    case CCAMR_OP_POW: case CCAMR_OP_CONCAT: case CCAMR_OP_BAND:
    case CCAMR_OP_BOR: case CCAMR_OP_BXOR: case CCAMR_OP_SHL:
    case CCAMR_OP_SHR: case CCAMR_OP_EQ: case CCAMR_OP_NE: case CCAMR_OP_LT:
    case CCAMR_OP_LE: case CCAMR_OP_GT: case CCAMR_OP_GE:
    case CCAMR_OP_NEWTABLE: case CCAMR_OP_GETTABLE: case CCAMR_OP_GETFIELD:
    case CCAMR_OP_GETINDEX: case CCAMR_OP_GETTABLERAW:
    case CCAMR_OP_GETFIELDRAW: case CCAMR_OP_GETINDEXRAW:
    case CCAMR_OP_SETTABLE: case CCAMR_OP_SETFIELD: case CCAMR_OP_SETINDEX:
    case CCAMR_OP_SETTABLERAW: case CCAMR_OP_SETFIELDRAW:
    case CCAMR_OP_SETINDEXRAW: case CCAMR_OP_MMUN:
    case CCAMR_OP_BRANCH: return 3;
    case CCAMR_OP_SETLIST: case CCAMR_OP_CALL: case CCAMR_OP_MM:
    case CCAMR_OP_RESUME: return 4;
    case CCAMR_OP_METHOD: return 5;
    default: return 0xffffffffu;
    }
}

/// Field mapping for every real opcode. `count == 0xff` marks an opcode the
/// pinned tape ABI cannot represent (the caller reports it explicitly).
inline TapeOperandMap tape_operand_map(std::uint32_t opcode) noexcept {
    TapeOperandMap map;
    switch (opcode) {
    case CCAMR_OP_NOP:
        return map;
    case CCAMR_OP_LOADNIL: case CCAMR_OP_CLOSE: case CCAMR_OP_TBC:
    case CCAMR_OP_ERROR: case CCAMR_OP_SAFEPOINT: case CCAMR_OP_JMP:
        map.count = 1; map.fields[0] = kFieldA; return map;
    case CCAMR_OP_LOADK: case CCAMR_OP_LOADBOOL: case CCAMR_OP_MOVE:
    case CCAMR_OP_VARARG: case CCAMR_OP_UNM: case CCAMR_OP_LEN:
    case CCAMR_OP_BNOT: case CCAMR_OP_NOT: case CCAMR_OP_CLOSURE:
    case CCAMR_OP_GETUPVAL: case CCAMR_OP_SETUPVAL:
    case CCAMR_OP_GETMETATABLE: case CCAMR_OP_SETMETATABLE:
    case CCAMR_OP_RETURN: case CCAMR_OP_YIELD:
        map.count = 2; map.fields[0] = kFieldA; map.fields[1] = kFieldB; return map;
    case CCAMR_OP_TAILCALL:
        map.count = 2; map.fields[0] = kFieldB; map.fields[1] = kFieldAux; return map;
    case CCAMR_OP_ADD: case CCAMR_OP_SUB: case CCAMR_OP_MUL:
    case CCAMR_OP_DIV: case CCAMR_OP_IDIV: case CCAMR_OP_MOD:
    case CCAMR_OP_POW: case CCAMR_OP_CONCAT: case CCAMR_OP_BAND:
    case CCAMR_OP_BOR: case CCAMR_OP_BXOR: case CCAMR_OP_SHL:
    case CCAMR_OP_SHR: case CCAMR_OP_EQ: case CCAMR_OP_NE: case CCAMR_OP_LT:
    case CCAMR_OP_LE: case CCAMR_OP_GT: case CCAMR_OP_GE:
    case CCAMR_OP_NEWTABLE: case CCAMR_OP_GETTABLE: case CCAMR_OP_GETFIELD:
    case CCAMR_OP_GETINDEX: case CCAMR_OP_GETTABLERAW:
    case CCAMR_OP_GETFIELDRAW: case CCAMR_OP_GETINDEXRAW:
    case CCAMR_OP_SETTABLE: case CCAMR_OP_SETFIELD: case CCAMR_OP_SETINDEX:
    case CCAMR_OP_SETTABLERAW: case CCAMR_OP_SETFIELDRAW:
    case CCAMR_OP_SETINDEXRAW: case CCAMR_OP_BRANCH:
        map.count = 3;
        map.fields[0] = kFieldA; map.fields[1] = kFieldB; map.fields[2] = kFieldC;
        return map;
    case CCAMR_OP_MMUN:
        map.count = 3;
        map.fields[0] = kFieldA; map.fields[1] = kFieldB; map.fields[2] = kFieldAux;
        return map;
    case CCAMR_OP_SETLIST:
        // Bytecode SETLIST carries a=table, b=first, c=start, aux=count; ABI 3
        // pins all four cells so constructors with a trailing multi-result call
        // lower without dropping information.
        map.count = 4;
        map.fields[0] = kFieldA; map.fields[1] = kFieldB;
        map.fields[2] = kFieldC; map.fields[3] = kFieldAux;
        return map;
    case CCAMR_OP_CALL:
        map.count = 4;
        map.fields[0] = kFieldA; map.fields[1] = kFieldB;
        map.fields[2] = kFieldC; map.fields[3] = kFieldAux;
        return map;
    case CCAMR_OP_MM:
        map.count = 4;
        map.fields[0] = kFieldA; map.fields[1] = kFieldB;
        map.fields[2] = kFieldC; map.fields[3] = kFieldAux;
        return map;
    case CCAMR_OP_RESUME:
        map.count = 4;
        map.fields[0] = kFieldA; map.fields[1] = kFieldB;
        map.fields[2] = kFieldC; map.fields[3] = kFieldAux;
        return map;
    case CCAMR_OP_METHOD:
        map.count = 5;
        map.fields[0] = kFieldA; map.fields[1] = kFieldB;
        map.fields[2] = kFieldC; map.fields[3] = kFieldD;
        map.fields[4] = kFieldAux;
        return map;
    default:
        map.count = 0xff;  // unrepresentable
        return map;
    }
}

/// One tape instruction: the pinned opcode number plus its operand cells and
/// the source span. Unused cells are zero.
struct TapeInstruction {
    std::uint32_t opcode = CCAMR_OP_NOP;
    std::array<std::int64_t, kTapeMaxOperands> operands = {0, 0, 0, 0, 0};
    Span span;
};

/// Upvalue binding retained from bytecode (frames/upvalues are part of the
/// tape ABI metadata even though the shipped executor does not yet create
/// closures).
struct TapeUpvalue {
    std::string name;
    UpvalueSource source = UpvalueSource::parent_slot;
    std::uint32_t index = 0;
};

struct TapeSafepoint {
    std::uint32_t pc = 0;
    std::uint32_t root_first = 0;
    std::uint32_t root_count = 0;
};

struct TapeRegion {
    RegionKind kind = RegionKind::close_region;
    std::uint32_t begin_pc = 0;
    std::uint32_t end_pc = 0;
    std::uint32_t target_pc = 0;
};

/// One lowered prototype: code in tape cells, its own constant pool, upvalue
/// descriptors, GC safepoints and error/close/yield regions.
struct TapePrototype {
    std::string name;
    std::uint32_t parent = kNoParent;
    std::uint32_t num_params = 0;
    std::uint32_t num_slots = 1;
    std::uint32_t max_stack = 1;
    bool vararg = false;
    std::vector<TapeInstruction> code;
    std::vector<Value> constants;
    std::vector<TapeUpvalue> upvalues;
    std::vector<TapeSafepoint> safepoints;
    std::vector<TapeRegion> regions;
};

/// A complete lowered tape. `slot_limit` mirrors the spec's
/// `ccamr_slot_limit` scalar and bounds every frame's slot file.
struct Tape {
    std::uint32_t abi_version = kTapeAbiVersion;
    std::uint16_t format_version = kBytecodeVersion;
    std::string source_name;
    std::uint32_t slot_limit = 0;
    std::vector<TapePrototype> functions;
    std::uint32_t main = 0;
};

namespace tape_detail {

inline std::int64_t field_value(const Instruction& in, std::int8_t field) noexcept {
    switch (field) {
    case kFieldA: return static_cast<std::int64_t>(in.a);
    case kFieldB: return static_cast<std::int64_t>(in.b);
    case kFieldC: return static_cast<std::int64_t>(in.c);
    case kFieldD: return static_cast<std::int64_t>(in.d);
    case kFieldAux: return static_cast<std::int64_t>(in.aux);
    default: return 0;
    }
}

inline std::uint32_t operand_to_word(std::int64_t value) noexcept {
    return static_cast<std::uint32_t>(value);
}

inline bool operand_encodable(std::int64_t value) noexcept {
    return value >= 0 && (value <= kTapeMaxOperand || value == kTapeOpenOperand);
}

inline bool same_span(const Span& a, const Span& b) noexcept {
    return a.begin.offset == b.begin.offset && a.end.offset == b.end.offset;
}

inline std::vector<TapeSafepoint> to_tape(const std::vector<Safepoint>& in) {
    std::vector<TapeSafepoint> out;
    out.reserve(in.size());
    for (const Safepoint& sp : in) {
        TapeSafepoint t;
        t.pc = sp.pc; t.root_first = sp.root_first; t.root_count = sp.root_count;
        out.push_back(t);
    }
    return out;
}
inline std::vector<TapeRegion> to_tape(const std::vector<Region>& in) {
    std::vector<TapeRegion> out;
    out.reserve(in.size());
    for (const Region& r : in) {
        TapeRegion t;
        t.kind = r.kind; t.begin_pc = r.begin_pc;
        t.end_pc = r.end_pc; t.target_pc = r.target_pc;
        out.push_back(t);
    }
    return out;
}
inline std::vector<Safepoint> to_bytecode_safepoints(const std::vector<TapeSafepoint>& in) {
    std::vector<Safepoint> out;
    out.reserve(in.size());
    for (const TapeSafepoint& sp : in) {
        Safepoint t;
        t.pc = sp.pc; t.root_first = sp.root_first; t.root_count = sp.root_count;
        out.push_back(t);
    }
    return out;
}
inline std::vector<Region> to_bytecode_regions(const std::vector<TapeRegion>& in) {
    std::vector<Region> out;
    out.reserve(in.size());
    for (const TapeRegion& r : in) {
        Region t;
        t.kind = r.kind; t.begin_pc = r.begin_pc;
        t.end_pc = r.end_pc; t.target_pc = r.target_pc;
        out.push_back(t);
    }
    return out;
}

}  // namespace tape_detail

/// Lower verified bytecode into the pinned tape ABI. Every prototype and
/// instruction is checked; anything the ABI cannot carry (an opcode with more
/// bytecode operands than the spec pins, an operand outside the cell range, or
/// a JMP carrying goto/live-local metadata) is rejected with an explicit
/// `ccamr::Error` instead of a lossy tape.
inline Tape lower_to_tape(const Program& program, Limits limits = {}) {
    verify(program, limits);
    if (program.main >= program.functions.size()) {
        throw Error({}, "vmweave: invalid main prototype index",
                    ErrorCategory::internal, program.source_name);
    }
    Tape tape;
    tape.format_version = program.format_version;
    tape.source_name = program.source_name;
    tape.main = program.main;
    tape.slot_limit = static_cast<std::uint32_t>(
        std::min<std::size_t>(limits.stack, kMaxOperand));
    if (program.functions.size() > limits.instructions) {
        throw Error({}, "vmweave: prototype count exceeds Limits::instructions",
                    ErrorCategory::limit, program.source_name);
    }
    tape.functions.reserve(program.functions.size());
    for (const Prototype& fn : program.functions) {
        if (fn.code.size() > limits.instructions) {
            throw Error({}, "vmweave: instruction count exceeds Limits::instructions",
                        ErrorCategory::limit, program.source_name);
        }
        if (fn.num_slots > tape.slot_limit) {
            throw Error({}, "vmweave: slot file exceeds tape slot limit",
                        ErrorCategory::limit, program.source_name);
        }
        TapePrototype out;
        out.name = fn.name;
        out.parent = fn.parent;
        out.num_params = fn.num_params;
        out.num_slots = fn.num_slots;
        out.max_stack = fn.max_stack;
        out.vararg = fn.vararg;
        out.constants = fn.constants;
        out.safepoints = tape_detail::to_tape(fn.safepoints);
        out.regions = tape_detail::to_tape(fn.regions);
        out.upvalues.reserve(fn.upvalues.size());
        for (const UpvalueDesc& uv : fn.upvalues) {
            TapeUpvalue t;
            t.name = uv.name;
            t.source = uv.source;
            t.index = uv.index;
            out.upvalues.push_back(std::move(t));
        }
        out.code.reserve(fn.code.size());
        for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
            const Instruction& in = fn.code[pc];
            const std::uint32_t opcode = static_cast<std::uint32_t>(in.op);
            const Span where = pc < fn.spans.size() ? fn.spans[pc] : Span{};
            if (opcode >= kOpcodeCount) {
                throw Error(where, "vmweave: cannot lower unknown opcode",
                            ErrorCategory::internal, program.source_name);
            }
            const TapeOperandMap map = tape_operand_map(opcode);
            const std::uint32_t pinned = pinned_operand_count(opcode);
            if (map.count == 0xff || pinned == 0xffffffffu) {
                throw Error(where, "vmweave: cannot lower an opcode missing from the tape ABI",
                            ErrorCategory::internal, program.source_name);
            }
            if (map.count > pinned) {
                throw Error(where,
                            std::string("vmweave: cannot lower ") + opcode_name(opcode) +
                                ": needs " + std::to_string(map.count) +
                                " operand cells, tape ABI pins " + std::to_string(pinned),
                            ErrorCategory::internal, program.source_name);
            }
            if (opcode == CCAMR_OP_JMP && (in.b != 0 || in.c != 0)) {
                throw Error(where,
                            "vmweave: JMP goto/live-local metadata is not in the tape ABI",
                            ErrorCategory::internal, program.source_name);
            }
            TapeInstruction t;
            t.opcode = opcode;
            t.span = where;
            for (std::uint32_t i = 0; i < map.count; ++i) {
                const std::int64_t operand = tape_detail::field_value(in, map.fields[i]);
                if (!tape_detail::operand_encodable(operand)) {
                    throw Error(where,
                                "vmweave: operand does not fit a non-negative tape cell",
                                ErrorCategory::internal, program.source_name);
                }
                t.operands[i] = operand;
            }
            out.code.push_back(std::move(t));
        }
        tape.functions.push_back(std::move(out));
    }
    return tape;
}

/// Structural gate for the shipped tape runtime. Rejects wrong ABI/format
/// versions, unknown opcodes, operand arity above the pinned count, negative
/// or out-of-range cells, bad jump/label targets, out-of-range constant and
/// prototype references, and malformed frame/safepoint/region metadata.
inline void verify_tape(const Tape& tape, Limits limits = {}) {
    if (tape.abi_version != kTapeAbiVersion) {
        throw Error({}, "vmweave: unsupported tape ABI version",
                    ErrorCategory::internal, tape.source_name);
    }
    if (tape.format_version != kBytecodeVersion) {
        throw Error({}, "vmweave: unsupported bytecode format version",
                    ErrorCategory::internal, tape.source_name);
    }
    if (tape.functions.empty() || tape.main >= tape.functions.size()) {
        throw Error({}, "vmweave: invalid main prototype index",
                    ErrorCategory::internal, tape.source_name);
    }
    if (tape.functions.size() > limits.instructions) {
        throw Error({}, "vmweave: prototype count exceeds Limits::instructions",
                    ErrorCategory::limit, tape.source_name);
    }
    if (tape.slot_limit == 0 || tape.slot_limit > kMaxOperand) {
        throw Error({}, "vmweave: tape slot limit out of range",
                    ErrorCategory::internal, tape.source_name);
    }
    for (const TapePrototype& fn : tape.functions) {
        if (fn.num_slots > tape.slot_limit || fn.num_slots == 0) {
            throw Error({}, "vmweave: tape slot file exceeds slot limit",
                        ErrorCategory::limit, tape.source_name);
        }
        if (fn.code.empty()) {
            throw Error({}, "vmweave: empty tape prototype",
                        ErrorCategory::internal, tape.source_name);
        }
        if (fn.code.size() > limits.instructions) {
            throw Error({}, "vmweave: instruction count exceeds Limits::instructions",
                        ErrorCategory::limit, tape.source_name);
        }
        if (fn.parent != kNoParent && fn.parent >= tape.functions.size()) {
            throw Error({}, "vmweave: prototype parent out of range",
                        ErrorCategory::internal, tape.source_name);
        }
        if (fn.num_params > fn.num_slots) {
            throw Error({}, "vmweave: parameter count exceeds slot file",
                        ErrorCategory::internal, tape.source_name);
        }
        for (const TapeSafepoint& sp : fn.safepoints) {
            if (sp.pc >= fn.code.size()) {
                throw Error({}, "vmweave: safepoint pc out of range",
                            ErrorCategory::internal, tape.source_name);
            }
        }
        for (const TapeRegion& region : fn.regions) {
            if (region.begin_pc > region.end_pc || region.end_pc > fn.code.size()) {
                throw Error({}, "vmweave: region range out of range",
                            ErrorCategory::internal, tape.source_name);
            }
            if (region.kind != RegionKind::close_region &&
                region.target_pc >= fn.code.size()) {
                throw Error({}, "vmweave: region target out of range",
                            ErrorCategory::internal, tape.source_name);
            }
        }
        for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
            const TapeInstruction& in = fn.code[pc];
            const Span where = in.span;
            const std::uint32_t opcode = in.opcode;
            if (opcode >= kOpcodeCount) {
                throw Error(where, "vmweave: unknown tape opcode",
                            ErrorCategory::internal, tape.source_name);
            }
            const std::uint32_t pinned = pinned_operand_count(opcode);
            const TapeOperandMap map = tape_operand_map(opcode);
            if (map.count == 0xff || pinned == 0xffffffffu) {
                throw Error(where, "vmweave: tape opcode not in the pinned ABI",
                            ErrorCategory::internal, tape.source_name);
            }
            for (std::size_t i = 0; i < kTapeMaxOperands; ++i) {
                const std::int64_t value = in.operands[i];
                if (i >= map.count) {
                    if (value != 0) {
                        throw Error(where, "vmweave: operand cell beyond pinned arity",
                                    ErrorCategory::internal, tape.source_name);
                    }
                    continue;
                }
                if (!tape_detail::operand_encodable(value)) {
                    throw Error(where, "vmweave: negative or out-of-range operand cell",
                                ErrorCategory::internal, tape.source_name);
                }
            }
            const auto operand = [&](std::size_t i) {
                return tape_detail::operand_to_word(in.operands[i]);
            };
            const auto need_slot = [&](std::uint32_t slot) {
                if (slot >= fn.num_slots) {
                    throw Error(where, "vmweave: tape slot operand out of range",
                                ErrorCategory::internal, tape.source_name);
                }
            };
            const auto need_pc = [&](std::uint32_t target) {
                if (target >= fn.code.size()) {
                    throw Error(where, "vmweave: tape jump target out of range",
                                ErrorCategory::internal, tape.source_name);
                }
            };
            const auto need_constant = [&](std::uint32_t index) {
                if (index >= fn.constants.size()) {
                    throw Error(where, "vmweave: tape constant index out of range",
                                ErrorCategory::internal, tape.source_name);
                }
            };
            switch (opcode) {
            case CCAMR_OP_LOADK: need_constant(operand(1)); break;
            case CCAMR_OP_JMP: need_pc(operand(0)); break;
            case CCAMR_OP_BRANCH: need_pc(operand(1)); need_pc(operand(2)); break;
            case CCAMR_OP_CLOSURE:
                if (operand(1) >= tape.functions.size() ||
                    operand(1) == tape.main) {
                    throw Error(where, "vmweave: tape closure prototype out of range",
                                ErrorCategory::internal, tape.source_name);
                }
                break;
            case CCAMR_OP_GETUPVAL: case CCAMR_OP_SETUPVAL:
                if (operand(opcode == CCAMR_OP_SETUPVAL ? 0 : 1) >= fn.upvalues.size()) {
                    throw Error(where, "vmweave: tape upvalue index out of range",
                                ErrorCategory::internal, tape.source_name);
                }
                break;
            case CCAMR_OP_METHOD: need_constant(operand(3)); break;
            case CCAMR_OP_GETFIELD: case CCAMR_OP_GETINDEX:
            case CCAMR_OP_GETFIELDRAW: case CCAMR_OP_GETINDEXRAW:
                need_constant(operand(2));
                break;
            case CCAMR_OP_SETFIELD: case CCAMR_OP_SETINDEX:
            case CCAMR_OP_SETFIELDRAW: case CCAMR_OP_SETINDEXRAW:
                need_constant(operand(1));
                break;
            default:
                // Slot operands are checked by the executor against the
                // allocated frame before use; no other opcode has a label.
                break;
            }
            (void)need_slot;
        }
    }
}

/// Reconstruct bytecode from a tape. Used by round-trip tests and by callers
/// that need the bytecode form back; verifies the tape first.
inline Program tape_to_program(const Tape& tape, Limits limits = {}) {
    verify_tape(tape, limits);
    Program program;
    program.format_version = tape.format_version;
    program.source_name = tape.source_name;
    program.main = tape.main;
    program.functions.reserve(tape.functions.size());
    for (const TapePrototype& fn : tape.functions) {
        Prototype out;
        out.name = fn.name;
        out.parent = fn.parent;
        out.num_params = fn.num_params;
        out.num_slots = fn.num_slots;
        out.max_stack = fn.max_stack;
        out.vararg = fn.vararg;
        out.constants = fn.constants;
        out.safepoints = tape_detail::to_bytecode_safepoints(fn.safepoints);
        out.regions = tape_detail::to_bytecode_regions(fn.regions);
        for (const TapeUpvalue& uv : fn.upvalues) {
            UpvalueDesc desc;
            desc.name = uv.name;
            desc.source = uv.source;
            desc.index = uv.index;
            out.upvalues.push_back(std::move(desc));
        }
        out.code.reserve(fn.code.size());
        out.spans.reserve(fn.code.size());
        for (const TapeInstruction& in : fn.code) {
            const TapeOperandMap map = tape_operand_map(in.opcode);
            Instruction decoded;
            decoded.op = static_cast<ccamr_opcode>(in.opcode);
            for (std::uint32_t i = 0; i < map.count; ++i) {
                const std::uint32_t word =
                    tape_detail::operand_to_word(in.operands[i]);
                switch (map.fields[i]) {
                case kFieldA: decoded.a = word; break;
                case kFieldB: decoded.b = word; break;
                case kFieldC: decoded.c = word; break;
                case kFieldD: decoded.d = word; break;
                case kFieldAux: decoded.aux = word; break;
                default: break;
                }
            }
            out.code.push_back(decoded);
            out.spans.push_back(in.span);
        }
        // Slot lifetime info is conservative metadata (first/last pc); the
        // tape carries no register-allocation decisions, so rebuild the
        // widest-possible ranges the bytecode verifier accepts.
        out.slots.resize(out.num_slots);
        for (std::uint32_t i = 0; i < out.num_slots; ++i) {
            out.slots[i].first_pc = 0;
            out.slots[i].last_pc = static_cast<std::uint32_t>(out.code.size() - 1);
            out.slots[i].parameter = i < out.num_params;
        }
        program.functions.push_back(std::move(out));
    }
    return program;
}

}  // namespace vmweave
}  // namespace ccamr
