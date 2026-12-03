#ifndef DYNAMO_PROGRAM_LOWERING_HPP
#define DYNAMO_PROGRAM_LOWERING_HPP

// ===========================================================================
// W10 — Executable WHOLE-PROGRAM cross-IR lowering: Forge(graph/SSA) ->
//       Mirth(linear three-address) -> StackVM(slot stack machine).
//
// Header-only, C++20, standard-library-only. Consumes the FROZEN canonical
// model <dynamo/semantic.hpp> (dynamo::sem) plus <dynamo/lowering.hpp> (a09).
//
// TWO DISTINCT LEVELS OF CORRESPONDENCE — DO NOT CONFLATE THEM
// -----------------------------------------------------------
// L1  OPERATION correspondence — a09::verify_lowering / a09::lift.
//     Input: two `SemanticModel` DECLARATIONS. It proves that one operation of
//     IR A means the same thing as one operation of IR B (sound canonical
//     form + reflexivity). It knows NOTHING about a program: there is no
//     ordering, no data flow, no values, no stack, no whole-run behaviour.
//
// L2  WHOLE-PROGRAM lowering — THIS HEADER.
//     Input: a concrete `Program` (typed operation applications over named
//     values, with parameters, immediates and returns). It produces the target
//     REPRESENTATION and discharges obligations L1 does not have:
//       (a) SSA / data-flow validity of the source program;
//       (b) a deterministic, effect-order-preserving topological linearisation
//           (graph -> linear) — operands are rewritten to the linear form;
//       (c) stackification: every operand is rewritten to a concrete slot /
//           immediate binding and an explicit stack instruction stream is
//           emitted (linear -> stack), with a checked stack discipline;
//       (d) signature, declared type and declared effect preservation at every
//           hop;
//       (e) slot def-use correspondence: each target slot holds exactly the
//           source value it is bound to.
//     L1's per-operation obligation is REUSED as one sub-obligation of L2 — it
//     is not reimplemented and not weakened.
//
// WHAT IS PROVED vs WHAT IS EVIDENCE
// ----------------------------------
// A hop is `Certified` iff EVERY structural obligation above discharges AND
// every mapped operation pair discharges the a09 sound canonical-form
// obligation. The composition argument is stated explicitly in `detail`:
// straight-line code, instructions executed in one order, each target
// instruction computing the same operation on the same operand values as its
// source instruction, effects retained in the same order => the entire run
// (results, memory, trap) is identical. The certificate is independently
// re-derivable (`recheck_program_certificate`).
//
// Concrete execution (`execute_program` / `execute_stack`, both driving
// `dynamo::sem::eval` on the declared semantics) is used for CORRESPONDENCE
// EVIDENCE ONLY. Bounded execution is NEVER a universal-equivalence proof and
// this header never turns it into one.
//
// DELIBERATE, EXPLICIT REFUSALS (no approximation, ever)
// -----------------------------------------------------
//   * operation missing from the target IR            -> reject
//   * operation missing from the lowering contract     -> reject
//   * arity / declared-type / declared-effect mismatch -> reject
//   * multi-result operation (needs result selection)  -> reject
//   * cyclic data dependence (loops are out of scope)  -> reject
//   * effect-order conflict during linearisation       -> reject
//   * linear input that is not linearly ordered         -> reject
//   * stack slot read before write / stack underflow    -> reject
//   * immediate operand of a non-integer declared type  -> reject
// NOTHING is silently substituted, reordered, narrowed, widened or renamed.
//
// NOT IN SCOPE / NOT CLAIMED
// --------------------------
//   * NO native/binary decoding: no bytes, ELF/COFF/Mach-O, no disassembler,
//     no control-flow recovery. Programs are built in memory as op
//     applications over the canonical model (see docs/16).
//   * NO whole-program LIFTING (stack -> linear -> graph). `a09::lift` is
//     operation-level only and is exercised as a per-op gate; this module is
//     one-directional by design.
//   * NO loops, calls, recursion, interrupts, exceptions beyond the model's
//     `Trap`/undefined behaviour, and no universal-equivalence claim from
//     testing.
//   * The slot transport instructions (`PushSlot`, `StoreSlot`) are emitted by
//     this lowering and are NOT operations of the target `SemanticModel`; they
//     are pure value transport (no observable effect) and are documented as
//     such. Every `Apply` is a declared target operation evaluated by
//     `dynamo::sem::eval`.
// ===========================================================================

#include <dynamo/semantic.hpp>
#include <dynamo/lowering.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {
namespace sem {
namespace proglower {

inline constexpr const char *kProgramProtocol = "dynamo.program-lowering/v1";
inline constexpr const char *kProgramCertKind = "program_lowering";
inline constexpr const char *kProgramSolver =
    "program-structure+operation-canonical-reflexivity";
inline constexpr const char *kCompositionPrinciple =
    "StraightLineRepresentationPreservation";
inline constexpr const char *kStructurePrinciple = "ProgramStructure";

// --------------------------------------------------------------------------
// 1. Concrete program representation
//    An instruction is an operation application with typed operands (values or
//    immediates), an optional single result and its declared result type.
// --------------------------------------------------------------------------
enum class OperandKind { Value, Immediate };

struct Operand {
    OperandKind kind = OperandKind::Value;
    std::string value;        // Value: parameter or defined-value name
    std::uint64_t bits = 0;   // Immediate payload (already width-masked)
    Type type;                // Immediate: the declared operand type
};

inline Operand value_operand(std::string name) {
    Operand o;
    o.kind = OperandKind::Value;
    o.value = std::move(name);
    return o;
}
inline Operand immediate_operand(std::uint64_t bits, Type type) {
    Operand o;
    o.kind = OperandKind::Immediate;
    o.bits = bits & mask_of(type.width);
    o.type = std::move(type);
    return o;
}
inline Operand immediate_operand(std::uint64_t bits, unsigned width) {
    return immediate_operand(bits, t_int(width));
}

struct OpApplication {
    std::string op;                  // declared operation name in its own IR
    std::vector<Operand> operands;
    std::string result;              // empty iff the operation has no results
    Type result_type;                // declared result type (when result set)
};

struct Parameter {
    std::string name;
    Type type;
};

struct Program {
    std::string ir;                  // IR name, matches SemanticModel::name()
    std::string representation;      // "graph" | "linear"
    std::vector<Parameter> parameters;
    std::vector<OpApplication> instructions;
    std::vector<std::string> returns;
};

inline OpApplication app(std::string op, std::vector<Operand> operands,
                         std::string result, Type result_type) {
    OpApplication a;
    a.op = std::move(op);
    a.operands = std::move(operands);
    a.result = std::move(result);
    a.result_type = std::move(result_type);
    return a;
}

// Stack transport instruction kinds. PushSlot/StoreSlot are lowering-introduced
// value transport (no observable effect); Apply is a declared target operation.
enum class StackInstrKind { PushSlot, StoreSlot, Apply };

struct StackArg {
    bool from_stack = true;   // Apply: operand is popped, else it is immediate
    std::uint64_t bits = 0;   // immediate payload
    Type type;                // immediate declared operand type
};

struct StackInstr {
    StackInstrKind kind = StackInstrKind::Apply;
    std::size_t slot = 0;             // PushSlot / StoreSlot
    Type type;                        // StoreSlot: declared result type
    std::string op;                   // Apply: target operation name
    std::vector<StackArg> args;       // Apply: one entry per declared operand
};

struct SlotBinding {
    std::string value;   // source-program value name
    std::size_t slot = 0;
    Type type;
};

struct StackProgram {
    std::string ir;              // target IR name
    std::string source_ir;       // source IR name
    std::size_t slot_count = 0;
    std::vector<SlotBinding> parameters;  // slot i is parameter i
    std::vector<StackInstr> instructions;
    std::vector<SlotBinding> returns;
};

// --------------------------------------------------------------------------
// 2. Deterministic canonical forms (self-contained certificate witnesses).
//    Identifiers are restricted to a safe character set so that the embedding
//    in a certificate is lossless; anything else is REFUSED, never escaped.
// --------------------------------------------------------------------------
inline bool safe_identifier(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '.' ||
                        c == '$' || c == '%' || c == '-';
        if (!ok) return false;
    }
    return true;
}

inline std::string type_form(const Type &t) {
    return std::to_string(static_cast<int>(t.kind)) + ":" +
           std::to_string(t.width) + ":" + t.name;
}

inline Type type_from_form(std::string_view s) {
    const std::size_t a = s.find(':');
    if (a == std::string_view::npos) throw std::runtime_error("bad type form");
    const std::size_t b = s.find(':', a + 1);
    if (b == std::string_view::npos) throw std::runtime_error("bad type form");
    const int k = std::atoi(std::string(s.substr(0, a)).c_str());
    const unsigned w = static_cast<unsigned>(
        std::atoi(std::string(s.substr(a + 1, b - a - 1)).c_str()));
    Type t;
    t.kind = static_cast<TypeKind>(k);
    t.width = w;
    t.name = std::string(s.substr(b + 1));
    return t;
}

inline std::string operand_form(const Operand &o) {
    if (o.kind == OperandKind::Immediate)
        return "i " + std::to_string(o.bits) + " " + type_form(o.type);
    return "v " + o.value;
}

inline std::string program_form(const Program &p) {
    std::string r;
    r += "ir " + p.ir + "\n";
    r += "rep " + p.representation + "\n";
    for (const auto &pa : p.parameters)
        r += "param " + pa.name + " " + type_form(pa.type) + "\n";
    for (const auto &a : p.instructions) {
        r += "app " + a.op + " " + (a.result.empty() ? "-" : a.result) + " " +
             type_form(a.result_type) + "\n";
        for (const auto &o : a.operands) r += "arg " + operand_form(o) + "\n";
    }
    for (const auto &v : p.returns) r += "ret " + v + "\n";
    return r;
}

inline EntityId program_hash(const Program &p) {
    return stable_id(program_form(p));
}

inline std::vector<std::string> split_lines(std::string_view s) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i <= s.size()) {
        std::size_t e = s.find('\n', i);
        if (e == std::string_view::npos) e = s.size();
        out.push_back(std::string(s.substr(i, e - i)));
        if (e == s.size()) break;
        i = e + 1;
    }
    return out;
}

inline std::vector<std::string> split_spaces(const std::string &s) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && s[i] == ' ') ++i;
        std::size_t e = i;
        while (e < s.size() && s[e] != ' ') ++e;
        if (e > i) out.push_back(s.substr(i, e - i));
        i = e;
    }
    return out;
}

// Throws std::runtime_error on any malformed form (fail closed).
inline Program program_from_form(std::string_view text) {
    Program p;
    bool have_ir = false, have_rep = false;
    bool pending_app = false;
    for (const std::string &line : split_lines(text)) {
        if (line.empty()) continue;
        const std::vector<std::string> t = split_spaces(line);
        if (t.size() < 2) throw std::runtime_error("bad program form line");
        if (t[0] == "ir" && t.size() == 2) { p.ir = t[1]; have_ir = true; }
        else if (t[0] == "rep" && t.size() == 2) { p.representation = t[1]; have_rep = true; }
        else if (t[0] == "param" && t.size() == 3)
            p.parameters.push_back(Parameter{t[1], type_from_form(t[2])});
        else if (t[0] == "app" && t.size() == 4) {
            OpApplication a;
            a.op = t[1];
            a.result = (t[2] == "-") ? std::string() : t[2];
            a.result_type = type_from_form(t[3]);
            p.instructions.push_back(std::move(a));
            pending_app = true;
        } else if (t[0] == "arg" && pending_app && p.instructions.empty() == false) {
            if (t.size() == 3 && t[1] == "v")
                p.instructions.back().operands.push_back(value_operand(t[2]));
            else if (t.size() == 4 && t[1] == "i")
                p.instructions.back().operands.push_back(
                    immediate_operand(static_cast<std::uint64_t>(
                                          std::strtoull(t[2].c_str(), nullptr, 10)),
                                      type_from_form(t[3])));
            else
                throw std::runtime_error("bad program argument form");
        } else if (t[0] == "ret" && t.size() == 2)
            p.returns.push_back(t[1]);
        else
            throw std::runtime_error("unexpected program form line: " + line);
    }
    if (!have_ir || !have_rep) throw std::runtime_error("program form missing ir/rep");
    return p;
}

inline std::string stack_form(const StackProgram &sp) {
    std::string r;
    r += "ir " + sp.ir + "\n";
    r += "src " + sp.source_ir + "\n";
    r += "slots " + std::to_string(sp.slot_count) + "\n";
    for (const auto &b : sp.parameters)
        r += "param " + std::to_string(b.slot) + " " + b.value + " " +
             type_form(b.type) + "\n";
    for (const auto &i : sp.instructions) {
        if (i.kind == StackInstrKind::PushSlot)
            r += "pushslot " + std::to_string(i.slot) + "\n";
        else if (i.kind == StackInstrKind::StoreSlot)
            r += "storeslot " + std::to_string(i.slot) + " " + type_form(i.type) + "\n";
        else {
            r += "apply " + i.op + "\n";
            for (const auto &a : i.args) {
                if (a.from_stack) r += "sarg\n";
                else r += "iarg " + std::to_string(a.bits) + " " + type_form(a.type) + "\n";
            }
        }
    }
    for (const auto &b : sp.returns)
        r += "ret " + std::to_string(b.slot) + " " + b.value + " " +
             type_form(b.type) + "\n";
    return r;
}

inline EntityId stack_hash(const StackProgram &sp) {
    return stable_id(stack_form(sp));
}

inline StackProgram stack_from_form(std::string_view text) {
    StackProgram sp;
    bool have_ir = false, have_src = false, have_slots = false;
    for (const std::string &line : split_lines(text)) {
        if (line.empty()) continue;
        const std::vector<std::string> t = split_spaces(line);
        if (t.empty()) throw std::runtime_error("bad stack form line");
        if (t[0] == "ir" && t.size() == 2) { sp.ir = t[1]; have_ir = true; }
        else if (t[0] == "src" && t.size() == 2) { sp.source_ir = t[1]; have_src = true; }
        else if (t[0] == "slots" && t.size() == 2) {
            sp.slot_count = static_cast<std::size_t>(
                std::strtoull(t[1].c_str(), nullptr, 10));
            have_slots = true;
        } else if (t[0] == "param" && t.size() == 4)
            sp.parameters.push_back(SlotBinding{
                t[2], static_cast<std::size_t>(std::strtoull(t[1].c_str(), nullptr, 10)),
                type_from_form(t[3])});
        else if (t[0] == "pushslot" && t.size() == 2) {
            StackInstr i;
            i.kind = StackInstrKind::PushSlot;
            i.slot = static_cast<std::size_t>(std::strtoull(t[1].c_str(), nullptr, 10));
            sp.instructions.push_back(std::move(i));
        } else if (t[0] == "storeslot" && t.size() == 3) {
            StackInstr i;
            i.kind = StackInstrKind::StoreSlot;
            i.slot = static_cast<std::size_t>(std::strtoull(t[1].c_str(), nullptr, 10));
            i.type = type_from_form(t[2]);
            sp.instructions.push_back(std::move(i));
        } else if (t[0] == "apply" && t.size() == 2) {
            StackInstr i;
            i.kind = StackInstrKind::Apply;
            i.op = t[1];
            sp.instructions.push_back(std::move(i));
        } else if (t[0] == "sarg" && t.size() == 1) {
            if (sp.instructions.empty() || sp.instructions.back().kind != StackInstrKind::Apply)
                throw std::runtime_error("stack arg without apply");
            StackArg a;
            a.from_stack = true;
            sp.instructions.back().args.push_back(a);
        } else if (t[0] == "iarg" && t.size() == 3) {
            if (sp.instructions.empty() || sp.instructions.back().kind != StackInstrKind::Apply)
                throw std::runtime_error("stack arg without apply");
            StackArg a;
            a.from_stack = false;
            a.bits = static_cast<std::uint64_t>(std::strtoull(t[1].c_str(), nullptr, 10));
            a.type = type_from_form(t[2]);
            sp.instructions.back().args.push_back(a);
        } else if (t[0] == "ret" && t.size() == 4)
            sp.returns.push_back(SlotBinding{
                t[2], static_cast<std::size_t>(std::strtoull(t[1].c_str(), nullptr, 10)),
                type_from_form(t[3])});
        else
            throw std::runtime_error("unexpected stack form line: " + line);
    }
    if (!have_ir || !have_src || !have_slots)
        throw std::runtime_error("stack form missing ir/src/slots");
    return sp;
}

// --------------------------------------------------------------------------
// 3. Diagnostics
// --------------------------------------------------------------------------
struct Check {
    bool ok = true;
    std::vector<std::string> errors;
    std::vector<std::string> notes;
    void fail(std::string msg) {
        ok = false;
        errors.push_back(std::move(msg));
    }
    std::string error_text() const {
        std::string r;
        for (const auto &e : errors) r += (r.empty() ? "" : " | ") + e;
        return r;
    }
};

inline std::string join_errors(const Check &c) { return c.error_text(); }

inline bool value_type_supported(const Type &t) {
    if (t.kind == TypeKind::Bool) return t.width == 1;
    if (t.kind == TypeKind::Token) return false; // effect tokens: out of scope
    return t.width >= 1 && t.width <= 64;
}

// --------------------------------------------------------------------------
// 4. Structural validation of a concrete program against its declaration.
//    Checks: identifier safety, SSA (single definition), def-before-use where
//    the representation demands it, declared arity/types of every operand and
//    result, and the representability limits of this module. Everything that
//    is not representable is an explicit failure.
// --------------------------------------------------------------------------
inline Check validate_program(const Program &p, const SemanticModel &model) {
    Check c;
    if (!safe_identifier(p.ir))
        c.fail("malformed: program IR name is empty or contains unsafe characters");
    if (!safe_identifier(p.representation))
        c.fail("malformed: program representation tag is empty or unsafe");

    std::map<std::string, Type> vtypes;
    for (const auto &pa : p.parameters) {
        if (!safe_identifier(pa.name)) {
            c.fail("malformed: parameter name '" + pa.name + "' is unsafe");
            continue;
        }
        if (!value_type_supported(pa.type)) {
            c.fail("unsupported: parameter '" + pa.name + "' has unsupported type " +
                   pa.type.to_string());
            continue;
        }
        if (vtypes.count(pa.name)) {
            c.fail("malformed: duplicate parameter '" + pa.name + "'");
            continue;
        }
        vtypes[pa.name] = pa.type;
    }

    for (std::size_t i = 0; i < p.instructions.size(); ++i) {
        const OpApplication &a = p.instructions[i];
        const std::string where = "instruction #" + std::to_string(i) + " ('" + a.op + "')";
        if (!safe_identifier(a.op)) {
            c.fail("malformed: " + where + " has an unsafe operation name");
            continue;
        }
        const OperationDecl *d = model.find(a.op);
        if (!d) {
            c.fail("unsupported: operation '" + a.op + "' is not declared in IR '" +
                   model.name() + "'");
            continue;
        }
        if (d->results.size() > 1) {
            c.fail("unsupported: " + where + " is a multi-result operation; result "
                   "selection is not representable (refusing to approximate)");
            continue;
        }
        if (a.operands.size() != d->operands.size()) {
            c.fail("arity mismatch: " + where + " supplies " +
                   std::to_string(a.operands.size()) + " operand(s), IR '" +
                   model.name() + "' declares " + std::to_string(d->operands.size()));
            continue;
        }
        if (d->results.size() == 1) {
            if (!safe_identifier(a.result)) {
                c.fail("malformed: " + where + " must name its single result");
                continue;
            }
            if (vtypes.count(a.result)) {
                c.fail("SSA violation: value '" + a.result + "' is defined twice");
                continue;
            }
            if (!(a.result_type == d->results[0].type)) {
                c.fail("type mismatch: " + where + " declares result type " +
                       a.result_type.to_string() + ", IR declares " +
                       d->results[0].type.to_string());
                continue;
            }
            vtypes[a.result] = d->results[0].type;
        } else if (!a.result.empty()) {
            c.fail("malformed: " + where + " names a result but the operation has none");
        }
    }
    if (!c.ok) return c;

    // Second pass: operand resolution. Definitions are collected first, so a
    // graph-representation program may legitimately name a value that is defined
    // by a later instruction; ordering is a separate obligation
    // (canonical_order / validate_linear), not a typing one.
    for (std::size_t i = 0; i < p.instructions.size(); ++i) {
        const OpApplication &a = p.instructions[i];
        const OperationDecl *d = model.find(a.op);
        const std::string where = "instruction #" + std::to_string(i) + " ('" + a.op + "')";
        for (std::size_t j = 0; j < a.operands.size(); ++j) {
            const Operand &o = a.operands[j];
            const Type &want = d->operands[j].type;
            if (o.kind == OperandKind::Immediate) {
                if (!(want.kind == TypeKind::Int || want.kind == TypeKind::Bits)) {
                    c.fail("unsupported: " + where + " operand #" + std::to_string(j) +
                           " is an immediate of non-integer type " + want.to_string());
                    return c;
                }
                if (!(o.type == want)) {
                    c.fail("type mismatch: " + where + " operand #" + std::to_string(j) +
                           " immediate type " + o.type.to_string() + " != declared " +
                           want.to_string());
                    return c;
                }
            } else {
                if (!safe_identifier(o.value)) {
                    c.fail("malformed: " + where + " operand #" + std::to_string(j) +
                           " has an unsafe value name");
                    return c;
                }
                auto it = vtypes.find(o.value);
                if (it == vtypes.end()) {
                    c.fail("data-flow violation: " + where + " operand #" +
                           std::to_string(j) + " uses undefined value '" + o.value + "'");
                    return c;
                }
                if (!(it->second == want)) {
                    c.fail("type mismatch: " + where + " operand #" + std::to_string(j) +
                           " has type " + it->second.to_string() + " but the declaration "
                           "requires " + want.to_string());
                    return c;
                }
            }
        }
    }

    for (const auto &r : p.returns) {
        if (!safe_identifier(r)) {
            c.fail("malformed: return value name is unsafe");
            continue;
        }
        if (!vtypes.count(r))
            c.fail("data-flow violation: returned value '" + r + "' is undefined");
    }

    if (c.ok) {
        c.notes.push_back("validated " + std::to_string(p.instructions.size()) +
                          " application(s) against IR '" + model.name() + "' (" +
                          std::to_string(model.size()) + " declared operations)");
    }
    return c;
}

// Union of the declared effects of every operation the program applies.
inline EffectSet effect_union(const Program &p, const SemanticModel &model) {
    EffectSet e;
    for (const auto &a : p.instructions) {
        const OperationDecl *d = model.find(a.op);
        if (d) e.bits |= d->effects.bits;
    }
    return e;
}

inline std::string effect_csv(const EffectSet &e) {
    std::string r;
    const Effect order[] = {Effect::Pure,        Effect::ReadsMemory,
                            Effect::WritesMemory, Effect::MayTrap,
                            Effect::MayDiverge,   Effect::Observable,
                            Effect::External,     Effect::Control,
                            Effect::StateRead,    Effect::StateWrite};
    for (Effect x : order) {
        if (!e.has(x)) continue;
        if (!r.empty()) r += ",";
        r += std::string(effect_name(x));
    }
    return r.empty() ? "None" : r;
}

inline bool effectful(const EffectSet &e) { return !e.pure(); }

// --------------------------------------------------------------------------
// 5. Canonical execution order (the linearisation obligation).
//
// For a straight-line DAG the reference order is a deterministic topological
// order: repeatedly schedule the lowest-indexed ready node. A node is ready
// when every value it consumes is already defined. Effectful nodes (declared
// effects that are not pure, i.e. memory/state/trap/control) are ONLY
// scheduled in source order, so no two effectful nodes are ever exchanged.
// If a data dependence would force an effectful node to move before an earlier
// effectful node, the program is REFUSED (effect-order conflict) rather than
// silently reordered. Cyclic data dependence is REFUSED (no loops).
// --------------------------------------------------------------------------
struct OrderResult {
    bool ok = false;
    std::vector<std::size_t> order;
    std::string error;
};

inline OrderResult canonical_order(const Program &p, const SemanticModel &model) {
    OrderResult r;
    const std::size_t n = p.instructions.size();
    std::map<std::string, std::size_t> def;   // value -> defining instruction
    for (std::size_t i = 0; i < n; ++i)
        if (!p.instructions[i].result.empty()) def[p.instructions[i].result] = i;

    std::vector<std::set<std::size_t>> deps(n);
    std::vector<bool> is_eff(n, false);
    for (std::size_t i = 0; i < n; ++i) {
        const OperationDecl *d = model.find(p.instructions[i].op);
        if (!d) {
            r.error = "operation '" + p.instructions[i].op + "' is not declared in IR '" +
                      model.name() + "'";
            return r;
        }
        is_eff[i] = effectful(d->effects);
        for (const auto &o : p.instructions[i].operands) {
            if (o.kind != OperandKind::Value) continue;
            auto it = def.find(o.value);
            if (it == def.end()) continue; // parameters / unknown: reported elsewhere
            if (it->second == i) {
                r.error = "cyclic data dependence: instruction #" + std::to_string(i) +
                          " consumes its own result '" + o.value + "'";
                return r;
            }
            deps[i].insert(it->second);
        }
    }

    std::vector<bool> done(n, false);
    std::vector<std::size_t> order;
    order.reserve(n);
    for (std::size_t step = 0; step < n; ++step) {
        std::size_t pick = n;
        std::size_t ready_data_only = n;
        for (std::size_t i = 0; i < n; ++i) {
            if (done[i]) continue;
            bool deps_ok = true;
            for (std::size_t d : deps[i])
                if (!done[d]) { deps_ok = false; break; }
            if (!deps_ok) continue;
            if (ready_data_only == n) ready_data_only = i;
            if (is_eff[i]) {
                // every earlier effectful node must already be scheduled
                bool blocked = false;
                for (std::size_t j = 0; j < i; ++j)
                    if (is_eff[j] && !done[j]) { blocked = true; break; }
                if (blocked) continue;
            }
            pick = i;
            break;
        }
        if (pick == n) {
            if (ready_data_only != n) {
                r.error = "effect-order conflict: instruction #" +
                          std::to_string(ready_data_only) +
                          " is data-ready but scheduling it would reorder effectful "
                          "instructions; refusing to reorder observable effects";
            } else {
                r.error = "cyclic data dependence among instructions; loops are out of "
                          "scope for this straight-line lowering";
            }
            return r;
        }
        done[pick] = true;
        order.push_back(pick);
    }
    r.ok = true;
    r.order = std::move(order);
    return r;
}

inline bool is_identity_order(const std::vector<std::size_t> &order) {
    for (std::size_t i = 0; i < order.size(); ++i)
        if (order[i] != i) return false;
    return true;
}

// A "linear" program must be valid AND already be in canonical order, i.e. its
// declared instruction sequence is a legal schedule with def-before-use.
inline Check validate_linear(const Program &p, const SemanticModel &model) {
    Check c = validate_program(p, model);
    if (!c.ok) return c;
    OrderResult o = canonical_order(p, model);
    if (!o.ok) {
        c.fail("linearity: " + o.error);
        return c;
    }
    if (!is_identity_order(o.order)) {
        std::string seq;
        for (std::size_t i = 0; i < o.order.size(); ++i)
            seq += (i ? "," : "") + std::to_string(o.order[i]);
        c.fail("linearity: instruction sequence is not in canonical order (canonical "
               "schedule is [" + seq + "]); a linear-representation input must be "
               "def-before-use and effect-ordered");
        return c;
    }
    return c;
}

// --------------------------------------------------------------------------
// 6. Stack-program verification (independent of the producer).
//
// Simulates the operand stack and the slot file over the target declaration:
//   * every PushSlot reads a slot written earlier (no use-before-def);
//   * every slot is written at most once (parameter slots are read-only);
//   * every Apply sees exactly its declared operands, on the stack, in declared
//     order, with declared types; immediate bindings match declared types;
//   * heights never underflow, and the operand stack is empty at the end;
//   * return slots exist and carry the declared types.
// A PushSlot/StoreSlot is pure transport and is NOT a declared operation.
// --------------------------------------------------------------------------
struct StackCheck {
    bool ok = true;
    std::vector<std::string> errors;
    std::vector<std::string> notes;
    std::vector<std::size_t> height_after;
    std::size_t max_height = 0;
    std::map<std::size_t, Type> slot_types;
    void fail(std::string msg) {
        ok = false;
        errors.push_back(std::move(msg));
    }
    std::string error_text() const {
        std::string r;
        for (const auto &e : errors) r += (r.empty() ? "" : " | ") + e;
        return r;
    }
};

inline StackCheck verify_stack_program(const StackProgram &sp,
                                       const SemanticModel &model) {
    StackCheck c;
    if (!safe_identifier(sp.ir))
        c.fail("malformed: stack program IR name is unsafe");
    if (!safe_identifier(sp.source_ir))
        c.fail("malformed: stack program source IR name is unsafe");

    for (std::size_t i = 0; i < sp.parameters.size(); ++i) {
        const SlotBinding &b = sp.parameters[i];
        if (b.slot != i) {
            c.fail("malformed: parameter #" + std::to_string(i) +
                   " is bound to slot " + std::to_string(b.slot) +
                   "; parameters must occupy slots 0..n-1");
            continue;
        }
        if (!value_type_supported(b.type)) {
            c.fail("unsupported: parameter slot " + std::to_string(i) + " type " +
                   b.type.to_string());
            continue;
        }
        c.slot_types[b.slot] = b.type;
    }
    if (sp.slot_count < sp.parameters.size()) {
        c.fail("malformed: slot_count " + std::to_string(sp.slot_count) +
               " is smaller than the parameter count " +
               std::to_string(sp.parameters.size()));
        return c;
    }

    std::vector<Type> stack;
    for (std::size_t i = 0; i < sp.instructions.size(); ++i) {
        const StackInstr &in = sp.instructions[i];
        const std::string where = "stack instruction #" + std::to_string(i);
        if (in.kind == StackInstrKind::PushSlot) {
            if (in.slot >= sp.slot_count) {
                c.fail("malformed: " + where + " reads slot " +
                       std::to_string(in.slot) + " outside slot_count");
            } else if (!c.slot_types.count(in.slot)) {
                c.fail("stack underflow: " + where + " reads slot " +
                       std::to_string(in.slot) + " before it is written");
            } else {
                stack.push_back(c.slot_types[in.slot]);
            }
        } else if (in.kind == StackInstrKind::StoreSlot) {
            if (in.slot < sp.parameters.size()) {
                c.fail("SSA violation: " + where + " writes parameter slot " +
                       std::to_string(in.slot) + " (parameters are read-only)");
            } else if (in.slot >= sp.slot_count) {
                c.fail("malformed: " + where + " writes slot " +
                       std::to_string(in.slot) + " outside slot_count");
            } else if (c.slot_types.count(in.slot)) {
                c.fail("SSA violation: " + where + " writes slot " +
                       std::to_string(in.slot) + " twice");
            } else if (stack.empty()) {
                c.fail("stack underflow: " + where + " stores from an empty stack");
            } else {
                if (!(stack.back() == in.type)) {
                    c.fail("type mismatch: " + where + " stores " +
                           stack.back().to_string() + " into a slot declared " +
                           in.type.to_string());
                }
                stack.pop_back();
                c.slot_types[in.slot] = in.type;
            }
        } else {
            const OperationDecl *d = model.find(in.op);
            if (!d) {
                c.fail("unsupported: " + where + " applies operation '" + in.op +
                       "' which is not declared in IR '" + model.name() + "'");
            } else if (d->results.size() > 1) {
                c.fail("unsupported: " + where + " applies multi-result operation '" +
                       in.op + "'");
            } else if (in.args.size() != d->operands.size()) {
                c.fail("arity mismatch: " + where + " binds " +
                       std::to_string(in.args.size()) + " argument(s) but '" + in.op +
                       "' declares " + std::to_string(d->operands.size()));
            } else {
                std::size_t pops = 0;
                for (const auto &a : in.args)
                    if (a.from_stack) ++pops;
                if (stack.size() < pops) {
                    c.fail("stack underflow: " + where + " needs " +
                           std::to_string(pops) + " operand(s) but the stack holds " +
                           std::to_string(stack.size()));
                } else {
                    const std::size_t base = stack.size() - pops;
                    std::size_t consumed = 0;
                    bool types_ok = true;
                    for (std::size_t j = 0; j < in.args.size(); ++j) {
                        const StackArg &a = in.args[j];
                        const Type &want = d->operands[j].type;
                        if (a.from_stack) {
                            const Type &got = stack[base + consumed++];
                            if (!(got == want)) {
                                c.fail("type mismatch: " + where + " operand #" +
                                       std::to_string(j) + " pops " + got.to_string() +
                                       " but '" + in.op + "' declares " +
                                       want.to_string());
                                types_ok = false;
                            }
                        } else {
                            if (!(want.kind == TypeKind::Int || want.kind == TypeKind::Bits)) {
                                c.fail("unsupported: " + where +
                                       " binds an immediate to a non-integer operand of '" +
                                       in.op + "'");
                                types_ok = false;
                            } else if (!(a.type == want)) {
                                c.fail("type mismatch: " + where + " operand #" +
                                       std::to_string(j) + " immediate " +
                                       a.type.to_string() + " != declared " +
                                       want.to_string());
                                types_ok = false;
                            }
                        }
                    }
                    if (types_ok) {
                        stack.resize(base);
                        for (const auto &r : d->results) stack.push_back(r.type);
                    }
                }
            }
        }
        c.height_after.push_back(stack.size());
        c.max_height = std::max(c.max_height, stack.size());
        if (!c.ok) return c;
    }

    if (!stack.empty())
        c.fail("stack discipline: operand stack holds " + std::to_string(stack.size()) +
               " value(s) at program end; it must be empty");

    for (const auto &b : sp.returns) {
        auto it = c.slot_types.find(b.slot);
        if (it == c.slot_types.end()) {
            c.fail("data-flow violation: return slot " + std::to_string(b.slot) +
                   " (value '" + b.value + "') is never written");
            continue;
        }
        if (!(it->second == b.type)) {
            c.fail("type mismatch: return slot " + std::to_string(b.slot) + " holds " +
                   it->second.to_string() + " but is declared " + b.type.to_string());
        }
    }
    if (c.ok)
        c.notes.push_back("verified " + std::to_string(sp.instructions.size()) +
                          " stack instruction(s), " +
                          std::to_string(sp.slot_count) + " slot(s), max operand "
                          "height " + std::to_string(c.max_height));
    return c;
}

// --------------------------------------------------------------------------
// 7. Concrete execution of a concrete program / stack program.
//
// EVERY operation application is evaluated by `dynamo::sem::eval` over the
// DECLARED semantics of that operation in the model being executed. Nothing is
// re-implemented here; there is no second semantics. Memory is the model's
// `MachineState::memory` (zero-initialised), so memory is an observable.
// --------------------------------------------------------------------------
struct ProgramInputs {
    std::vector<Value> parameters;
    std::map<std::uint64_t, std::uint64_t> memory;
};

struct ProgramObservation {
    bool ok = false;                       // ran to a defined end without error
    std::string error;                     // set when ok == false
    bool defined = false;                  // every returned value is defined
    std::vector<Value> results;
    std::map<std::uint64_t, std::uint64_t> memory;
    bool trapped = false;
    std::string trap_reason;
    bool budget_exhausted = false;
    std::size_t steps = 0;
    std::vector<std::string> trace;        // effect-application trace (in order)
};

inline std::string hex_bits(std::uint64_t v) {
    char b[32];
    std::snprintf(b, sizeof b, "0x%016llx", static_cast<unsigned long long>(v));
    return std::string(b);
}

inline std::string value_text(const Value &v) {
    return hex_bits(v.bits) + "/w" + std::to_string(v.width);
}

inline std::string memory_text(const std::map<std::uint64_t, std::uint64_t> &m) {
    std::string r = "{";
    bool first = true;
    for (const auto &kv : m) {
        if (!first) r += ",";
        first = false;
        r += hex_bits(kv.first) + "=" + hex_bits(kv.second);
    }
    return r + "}";
}

inline std::string trace_text(const std::vector<std::string> &t) {
    std::string r;
    for (const auto &s : t) r += (r.empty() ? "" : ";") + s;
    return r.empty() ? "(none)" : r;
}

inline MachineState make_machine(const Budget &budget,
                                 const std::map<std::uint64_t, std::uint64_t> &memory) {
    MachineState st;
    st.max_steps = std::min<std::size_t>(budget.max_steps, 1000000);
    if (st.max_steps == 0) st.max_steps = 1;
    st.max_call_depth = std::min<std::size_t>(budget.max_depth, 64);
    if (st.max_call_depth == 0) st.max_call_depth = 1;
    st.memory = memory;
    return st;
}

inline void note_effect_trace(std::vector<std::string> &trace,
                              const OperationDecl &d,
                              const std::map<std::string, Value> &env) {
    if (d.effects.has(Effect::WritesMemory)) {
        auto a = env.find(d.operands.size() > 0 ? d.operands[0].name : std::string());
        auto v = env.find(d.operands.size() > 1 ? d.operands[1].name : std::string());
        trace.push_back("store[" + (a != env.end() ? hex_bits(a->second.bits) : "?") +
                        "]=" + (v != env.end() ? hex_bits(v->second.bits) : "?"));
    } else if (d.effects.has(Effect::ReadsMemory)) {
        auto a = env.find(d.operands.size() > 0 ? d.operands[0].name : std::string());
        trace.push_back("load[" + (a != env.end() ? hex_bits(a->second.bits) : "?") + "]");
    } else if (!d.effects.pure()) {
        trace.push_back("effect:" + std::string(effect_csv(d.effects)) + ":" + d.name);
    }
}

inline ProgramObservation execute_program(const Program &p, const SemanticModel &model,
                                          const ProgramInputs &in, const Budget &budget) {
    ProgramObservation out;
    Check v = validate_program(p, model);
    if (!v.ok) {
        out.error = "invalid program: " + v.error_text();
        return out;
    }
    OrderResult order = canonical_order(p, model);
    if (!order.ok) {
        out.error = "cannot schedule program: " + order.error;
        return out;
    }
    if (p.representation == "linear" && !is_identity_order(order.order)) {
        out.error = "linear program is not linearly ordered; refusing to invent a "
                    "schedule";
        return out;
    }
    if (in.parameters.size() != p.parameters.size()) {
        out.error = "input arity: program declares " +
                    std::to_string(p.parameters.size()) + " parameter(s), " +
                    std::to_string(in.parameters.size()) + " supplied";
        return out;
    }

    MachineState st = make_machine(budget, in.memory);
    std::map<std::string, Value> values;
    for (std::size_t i = 0; i < p.parameters.size(); ++i) {
        Value v = in.parameters[i];
        v.width = p.parameters[i].type.width;
        v.bits &= mask_of(v.width);
        values[p.parameters[i].name] = v;
    }

    for (std::size_t idx : order.order) {
        const OpApplication &a = p.instructions[idx];
        const OperationDecl *d = model.find(a.op);
        std::map<std::string, Value> env;
        for (std::size_t j = 0; j < d->operands.size(); ++j) {
            const Operand &o = a.operands[j];
            if (o.kind == OperandKind::Immediate) {
                env[d->operands[j].name] = Value{o.bits & mask_of(o.type.width),
                                                 o.type.width};
            } else {
                env[d->operands[j].name] = values.at(o.value);
            }
        }
        note_effect_trace(out.trace, *d, env);
        EvalResult r = eval(d->semantics, env, st, &model);
        if (st.trapped) {
            out.trapped = true;
            out.trap_reason = st.trap_reason;
            break;
        }
        if (st.budget_exhausted) {
            out.budget_exhausted = true;
            out.error = "budget exhausted while evaluating '" + a.op + "'";
            return out;
        }
        if (d->results.size() == 1) {
            if (!r.defined) {
                out.error = "operation '" + a.op + "' produced an undefined result "
                            "(fail-closed: undefined is not approximated)";
                return out;
            }
            Value v = r.value;
            v.bits &= mask_of(v.width);
            values[a.result] = v;
        }
    }

    if (!st.trapped) {
        out.defined = true;
        for (const auto &r : p.returns) {
            auto it = values.find(r);
            if (it == values.end()) {
                out.error = "returned value '" + r + "' was never defined";
                return out;
            }
            out.results.push_back(it->second);
        }
    }
    out.memory = st.memory;
    out.steps = st.steps;
    out.ok = true;
    return out;
}

inline ProgramObservation execute_stack(const StackProgram &sp, const SemanticModel &model,
                                        const ProgramInputs &in, const Budget &budget) {
    ProgramObservation out;
    StackCheck v = verify_stack_program(sp, model);
    if (!v.ok) {
        out.error = "invalid stack program: " + v.error_text();
        return out;
    }
    if (in.parameters.size() != sp.parameters.size()) {
        out.error = "input arity: stack program declares " +
                    std::to_string(sp.parameters.size()) + " parameter slot(s), " +
                    std::to_string(in.parameters.size()) + " supplied";
        return out;
    }

    MachineState st = make_machine(budget, in.memory);
    std::map<std::size_t, Value> slots;
    for (std::size_t i = 0; i < sp.parameters.size(); ++i) {
        const SlotBinding &b = sp.parameters[i];
        Value val = in.parameters[i];
        val.width = b.type.width;
        val.bits &= mask_of(val.width);
        slots[b.slot] = val;
    }
    std::vector<Value> stack;

    for (const StackInstr &ins : sp.instructions) {
        if (ins.kind == StackInstrKind::PushSlot) {
            stack.push_back(slots.at(ins.slot));
            continue;
        }
        if (ins.kind == StackInstrKind::StoreSlot) {
            if (stack.empty()) {
                out.error = "stack underflow at store";
                return out;
            }
            slots[ins.slot] = stack.back();
            stack.pop_back();
            continue;
        }
        const OperationDecl *d = model.find(ins.op);
        if (!d) {
            out.error = "operation '" + ins.op + "' is not declared in IR '" +
                        model.name() + "'";
            return out;
        }
        std::size_t pops = 0;
        for (const auto &a : ins.args)
            if (a.from_stack) ++pops;
        if (stack.size() < pops) {
            out.error = "stack underflow applying '" + ins.op + "'";
            return out;
        }
        const std::size_t base = stack.size() - pops;
        std::size_t consumed = 0;
        std::map<std::string, Value> env;
        for (std::size_t j = 0; j < ins.args.size(); ++j) {
            const StackArg &a = ins.args[j];
            if (a.from_stack)
                env[d->operands[j].name] = stack[base + consumed++];
            else
                env[d->operands[j].name] = Value{a.bits & mask_of(a.type.width),
                                                 a.type.width};
        }
        stack.resize(base);
        note_effect_trace(out.trace, *d, env);
        EvalResult r = eval(d->semantics, env, st, &model);
        if (st.trapped) {
            out.trapped = true;
            out.trap_reason = st.trap_reason;
            break;
        }
        if (st.budget_exhausted) {
            out.budget_exhausted = true;
            out.error = "budget exhausted while applying '" + ins.op + "'";
            return out;
        }
        if (d->results.size() == 1) {
            if (!r.defined) {
                out.error = "operation '" + ins.op + "' produced an undefined result "
                            "(fail-closed)";
                return out;
            }
            stack.push_back(r.value);
        }
    }

    if (!st.trapped) {
        out.defined = true;
        for (const auto &b : sp.returns) {
            auto it = slots.find(b.slot);
            if (it == slots.end()) {
                out.error = "return slot " + std::to_string(b.slot) + " is undefined";
                return out;
            }
            out.results.push_back(it->second);
        }
    }
    out.memory = st.memory;
    out.steps = st.steps;
    out.ok = true;
    return out;
}

// Observable equivalence: completion, definedness, returned values (bits AND
// widths), the full memory image, and trap status. Effect traces are compared
// separately by the evidence record because a stack run may execute more
// transport steps but must apply the same effects in the same order.
inline bool observations_equivalent(const ProgramObservation &a,
                                    const ProgramObservation &b, std::string *why) {
    auto set = [&](const std::string &m) { if (why) *why = m; };
    if (!a.ok || !b.ok) {
        set("execution did not complete: source='" + a.error + "' target='" + b.error + "'");
        return false;
    }
    if (a.trapped != b.trapped) {
        set("trap status differs");
        return false;
    }
    if (a.trapped && b.trapped && a.trap_reason != b.trap_reason) {
        set("trap reason differs ('" + a.trap_reason + "' vs '" + b.trap_reason + "')");
        return false;
    }
    if (a.defined != b.defined) {
        set("definedness differs");
        return false;
    }
    if (a.results.size() != b.results.size()) {
        set("result count differs");
        return false;
    }
    for (std::size_t i = 0; i < a.results.size(); ++i) {
        if (a.results[i].width != b.results[i].width) {
            set("result #" + std::to_string(i) + " width differs");
            return false;
        }
        if ((a.results[i].bits & mask_of(a.results[i].width)) !=
            (b.results[i].bits & mask_of(b.results[i].width))) {
            set("result #" + std::to_string(i) + " value differs");
            return false;
        }
    }
    if (a.memory != b.memory) {
        set("memory image differs");
        return false;
    }
    if (a.trace != b.trace) {
        set("effect trace differs");
        return false;
    }
    return true;
}

// --------------------------------------------------------------------------
// 8. Lowering contract (reuses the existing typed `dynamo.lowering-contract/v1`
//    document format and its parser from a09). The contract names the source
//    and target IR and gives one operation mapping per operation. Operation
//    pairs are the ONLY thing the contract says; the whole-program obligations
//    are this module's own.
// --------------------------------------------------------------------------
struct ProgramMapping {
    std::string source;
    std::string target;
    std::string correspondence;   // "identity" | "equivalence"
};

struct ProgramLoweringContract {
    std::string source;
    std::string target;
    std::vector<ProgramMapping> mapping;
};

inline ProgramLoweringContract parse_program_contract(std::string_view text) {
    ProgramLoweringContract c;
    a09::LoweringContract base = a09::parse_contract(text);
    c.source = base.source;
    c.target = base.target;
    for (const auto &m : base.mapping)
        c.mapping.push_back(ProgramMapping{std::get<0>(m), std::get<1>(m),
                                           std::get<2>(m)});
    return c;
}

inline const ProgramMapping *find_mapping(const ProgramLoweringContract &c,
                                          std::string_view src_op) {
    for (const auto &m : c.mapping)
        if (m.source == src_op) return &m;
    return nullptr;
}

inline std::string mapping_form(const std::vector<ProgramMapping> &ms) {
    std::string r;
    for (const auto &m : ms)
        r += (r.empty() ? "" : ",") + m.source + ">" + m.target + ">" +
             m.correspondence;
    return r;
}

inline std::vector<ProgramMapping> mapping_from_form(std::string_view csv) {
    std::vector<ProgramMapping> out;
    std::size_t st = 0;
    while (st <= csv.size()) {
        std::size_t c = csv.find(',', st);
        std::string tok(csv.substr(st, c == std::string_view::npos ? c : c - st));
        if (!tok.empty()) {
            const std::size_t a = tok.find('>');
            const std::size_t b = a == std::string::npos ? std::string::npos
                                                         : tok.find('>', a + 1);
            if (a == std::string::npos || b == std::string::npos)
                throw std::runtime_error("bad mapping form");
            out.push_back(ProgramMapping{tok.substr(0, a),
                                         tok.substr(a + 1, b - a - 1),
                                         tok.substr(b + 1)});
        }
        if (c == std::string_view::npos) break;
        st = c + 1;
    }
    return out;
}

inline std::string budget_form(const Budget &b) {
    return std::to_string(b.max_steps) + "," + std::to_string(b.max_candidates) +
           "," + std::to_string(b.max_nodes) + "," + std::to_string(b.max_depth);
}

inline Budget budget_from_form(std::string_view csv) {
    Budget b;
    unsigned long long v[4] = {0, 0, 0, 0};
    std::size_t st = 0;
    int k = 0;
    while (st <= csv.size() && k < 4) {
        std::size_t c = csv.find(',', st);
        std::string tok(csv.substr(st, c == std::string_view::npos ? c : c - st));
        if (!tok.empty())
            v[k++] = std::strtoull(tok.c_str(), nullptr, 10);
        if (c == std::string_view::npos) break;
        st = c + 1;
    }
    if (k != 4) throw std::runtime_error("bad budget form");
    b.max_steps = static_cast<std::size_t>(v[0]);
    b.max_candidates = static_cast<std::size_t>(v[1]);
    b.max_nodes = static_cast<std::size_t>(v[2]);
    b.max_depth = static_cast<std::size_t>(v[3]);
    return b;
}

// --------------------------------------------------------------------------
// 9. Bounded concrete correspondence EVIDENCE (never a proof).
// --------------------------------------------------------------------------
struct CorrespondenceSample {
    ProgramInputs inputs;
    ProgramObservation source;
    ProgramObservation target;
    bool equivalent = false;
    std::string mismatch;
};

struct CorrespondenceEvidence {
    std::size_t matched = 0;
    std::size_t total = 0;
    std::vector<CorrespondenceSample> samples;
    std::string statement;

    bool all_equivalent() const { return total > 0 && matched == total; }
    std::string summary() const {
        return std::to_string(matched) + "/" + std::to_string(total) +
               " concrete input(s) produced identical observations";
    }
};

inline std::string evidence_statement(std::size_t matched, std::size_t total) {
    return "BOUNDED CONCRETE EVIDENCE ONLY: " + std::to_string(matched) + "/" +
           std::to_string(total) + " concrete input(s) produced identical returned "
           "values, memory images, trap status and effect traces when both programs "
           "were executed under dynamo::sem::eval. This is differential evidence for "
           "the sampled inputs; it is NOT a universal-equivalence proof and it is not "
           "used as one. The proof, when granted, is the structural + per-operation "
           "obligation set certified separately.";
}

inline CorrespondenceEvidence correspondence_programs(
    const Program &source, const SemanticModel &source_ir, const Program &lowered,
    const SemanticModel &lowered_ir, const std::vector<ProgramInputs> &inputs,
    const Budget &budget) {
    CorrespondenceEvidence ev;
    for (const auto &in : inputs) {
        CorrespondenceSample s;
        s.inputs = in;
        s.source = execute_program(source, source_ir, in, budget);
        s.target = execute_program(lowered, lowered_ir, in, budget);
        s.equivalent = observations_equivalent(s.source, s.target, &s.mismatch);
        if (s.equivalent) ++ev.matched;
        ++ev.total;
        ev.samples.push_back(std::move(s));
    }
    ev.statement = evidence_statement(ev.matched, ev.total);
    return ev;
}

inline CorrespondenceEvidence correspondence_stack(
    const Program &source, const SemanticModel &source_ir, const StackProgram &lowered,
    const SemanticModel &lowered_ir, const std::vector<ProgramInputs> &inputs,
    const Budget &budget) {
    CorrespondenceEvidence ev;
    for (const auto &in : inputs) {
        CorrespondenceSample s;
        s.inputs = in;
        s.source = execute_program(source, source_ir, in, budget);
        s.target = execute_stack(lowered, lowered_ir, in, budget);
        s.equivalent = observations_equivalent(s.source, s.target, &s.mismatch);
        if (s.equivalent) ++ev.matched;
        ++ev.total;
        ev.samples.push_back(std::move(s));
    }
    ev.statement = evidence_statement(ev.matched, ev.total);
    return ev;
}

// --------------------------------------------------------------------------
// 10. Hop results and the operation-level sub-obligation.
// --------------------------------------------------------------------------
struct LinearHopOutcome {
    bool ok = false;
    Verdict verdict = Verdict::Unknown;
    Program program;                        // linear three-address output
    std::vector<ProgramMapping> mapping_used;
    std::vector<std::size_t> schedule;      // canonical order used
    Check checks;
    Certificate certificate;
    std::string detail;
};

struct StackHopOutcome {
    bool ok = false;
    Verdict verdict = Verdict::Unknown;
    StackProgram program;
    std::vector<ProgramMapping> mapping_used;
    std::vector<SlotBinding> bindings;      // every source value -> target slot
    StackCheck checks;
    Certificate certificate;
    std::string detail;
};

inline std::size_t program_node_count(const Program &p) {
    std::size_t n = p.parameters.size() + 1;
    for (const auto &a : p.instructions) n += 1 + a.operands.size();
    return n;
}

// The per-operation sub-obligation. This is the ONLY semantic equivalence
// establisher and it is exactly a09's sound canonical-form reflexivity; it is
// reused, not re-derived here.
inline bool operation_obligation(const OperationDecl &s, const OperationDecl &t,
                                 const std::string &corr,
                                 const std::set<Op> &comm, std::string *why) {
    auto set = [&](const std::string &m) { if (why) *why = m; };
    if (corr != "identity" && corr != "equivalence") {
        set("unknown correspondence tag '" + corr + "'");
        return false;
    }
    if (s.operands.size() != t.operands.size()) {
        set("operand count " + std::to_string(s.operands.size()) + " -> " +
            std::to_string(t.operands.size()));
        return false;
    }
    if (s.results.size() != t.results.size()) {
        set("result count " + std::to_string(s.results.size()) + " -> " +
            std::to_string(t.results.size()));
        return false;
    }
    for (std::size_t j = 0; j < s.operands.size(); ++j) {
        if (!(s.operands[j].type == t.operands[j].type)) {
            set("operand #" + std::to_string(j) + " type " +
                s.operands[j].type.to_string() + " -> " +
                t.operands[j].type.to_string());
            return false;
        }
    }
    for (std::size_t j = 0; j < s.results.size(); ++j) {
        if (!(s.results[j].type == t.results[j].type)) {
            set("result #" + std::to_string(j) + " type " +
                s.results[j].type.to_string() + " -> " +
                t.results[j].type.to_string());
            return false;
        }
    }
    if (s.effects.bits != t.effects.bits) {
        set("declared effects " + effect_csv(s.effects) + " -> " +
            effect_csv(t.effects));
        return false;
    }
    a09::CanonicalizationResult cs = a09::canonicalize(s.semantics, comm);
    a09::CanonicalizationResult ct = a09::canonicalize(t.semantics, comm);
    if (cs.sexp != ct.sexp) {
        set("canonical forms differ: " + cs.sexp + " vs " + ct.sexp);
        return false;
    }
    return true;
}

inline Certificate make_hop_certificate(const std::string &subject, EntityId sh,
                                        EntityId th, Verdict v,
                                        const std::vector<std::string> &rules) {
    Certificate c;
    c.protocol = "dynamo.certificate/v1";
    c.version = kModelVersion;
    c.kind = kProgramCertKind;
    c.subject = subject;
    c.source_hash = sh;
    c.target_hash = th;
    c.verdict = v;
    c.solver = kProgramSolver;
    c.rules = rules;
    c.evidence = Certificate::compute_evidence(sh, th, v, subject, rules);
    return c;
}

// --------------------------------------------------------------------------
// 11. Hop A — graph/SSA -> linear three-address.
//
// Obligations: contract/IR binding, source validity (SSA, types, arity,
// effects), node budget, canonical effect-order-preserving schedule, per-op
// correspondence (a09 reflexivity), output validity against the target
// declaration, linearity of the output, and effect-set preservation.
// --------------------------------------------------------------------------
inline LinearHopOutcome lower_graph_to_linear(const Program &graph,
                                              const SemanticModel &src_ir,
                                              const SemanticModel &dst_ir,
                                              const ProgramLoweringContract &contract,
                                              const Budget &budget) {
    LinearHopOutcome out;
    auto reject = [&](const std::string &msg) {
        out.ok = false;
        out.verdict = Verdict::Unknown;
        out.checks.fail(msg);
        out.detail = "WHOLE-PROGRAM LOWERING (graph -> linear) REFUSED. " + msg +
                     "\nNo partial or approximate program is emitted.";
        return out;
    };

    if (contract.mapping.empty())
        return reject("unsupported: the lowering contract has no usable mapping "
                      "(empty, malformed or unknown protocol)");
    if (contract.source != src_ir.name() || contract.target != dst_ir.name())
        return reject("contract/IR mismatch: contract is '" + contract.source +
                      "' -> '" + contract.target + "' but the models are '" +
                      src_ir.name() + "' -> '" + dst_ir.name() + "'");
    if (graph.ir != src_ir.name())
        return reject("program/IR mismatch: the program declares IR '" + graph.ir +
                      "' but the source model is '" + src_ir.name() + "'");
    if (graph.representation != "graph")
        return reject("representation mismatch: hop A expects a 'graph' input, got '" +
                      graph.representation + "'");
    if (src_ir.canonical_hash() == dst_ir.canonical_hash())
        return reject("source and target declarations are identical; a cross-IR "
                      "lowering requires distinct IR profiles");

    Check v = validate_program(graph, src_ir);
    if (!v.ok) return reject("invalid source program: " + v.error_text());
    out.checks.notes.insert(out.checks.notes.end(), v.notes.begin(), v.notes.end());

    if (program_node_count(graph) > budget.max_nodes)
        return reject("budget exceeded: program has " +
                      std::to_string(program_node_count(graph)) +
                      " node(s), max_nodes=" + std::to_string(budget.max_nodes));

    OrderResult ord = canonical_order(graph, src_ir);
    if (!ord.ok) return reject("schedule refused: " + ord.error);
    out.schedule = ord.order;

    const std::set<Op> comm = a09::derive_commutative_ops(src_ir, dst_ir);

    Program linear;
    linear.ir = contract.target;
    linear.representation = "linear";
    linear.parameters = graph.parameters;
    linear.returns = graph.returns;

    for (std::size_t idx : ord.order) {
        const OpApplication &a = graph.instructions[idx];
        const OperationDecl *so = src_ir.find(a.op);
        const ProgramMapping *m = find_mapping(contract, a.op);
        if (!m)
            return reject("unsupported: no lowering mapping for operation '" + a.op +
                          "' (refusing to approximate it)");
        const OperationDecl *to = dst_ir.find(m->target);
        if (!to)
            return reject("unsupported: target IR '" + dst_ir.name() +
                          "' does not declare operation '" + m->target +
                          "' (refusing to approximate it)");
        std::string why;
        if (!operation_obligation(*so, *to, m->correspondence, comm, &why))
            return reject("operation correspondence '" + a.op + "' -> '" + m->target +
                          "' failed: " + why);
        out.mapping_used.push_back(*m);

        OpApplication renamed = a;
        renamed.op = m->target;
        linear.instructions.push_back(std::move(renamed));
    }

    Check lv = validate_linear(linear, dst_ir);
    if (!lv.ok)
        return reject("lowered program is not valid in the target IR: " +
                      lv.error_text());
    out.checks.notes.insert(out.checks.notes.end(), lv.notes.begin(), lv.notes.end());

    const EffectSet es = effect_union(graph, src_ir);
    const EffectSet et = effect_union(linear, dst_ir);
    if (es.bits != et.bits)
        return reject("effect preservation failed: source effect set {" +
                      effect_csv(es) + "} != lowered effect set {" + effect_csv(et) +
                      "}");

    std::string seq;
    for (std::size_t i = 0; i < ord.order.size(); ++i)
        seq += (i ? "," : "") + std::to_string(ord.order[i]);

    std::vector<std::string> rules;
    rules.push_back(kStructurePrinciple);
    rules.push_back("TopologicalLinearization");
    rules.push_back("EffectOrderPreserved");
    rules.push_back("SsaDataFlowCorrespondence");
    rules.push_back("SignatureTypeEffectPreserved");
    rules.push_back(kCompositionPrinciple);
    rules.push_back("w.hop=linear");
    rules.push_back("w.contract=" + contract.source + ">" + contract.target);
    rules.push_back("w.mapping=" + mapping_form(out.mapping_used));
    rules.push_back("w.srcprog=" + program_form(graph));
    rules.push_back("w.dstprog=" + program_form(linear));
    rules.push_back("w.order=" + seq);
    rules.push_back("w.effects=" + effect_csv(es));
    rules.push_back("w.budget=" + budget_form(budget));

    out.program = std::move(linear);
    out.ok = true;
    out.verdict = Verdict::Certified;
    out.certificate = make_hop_certificate("program:" + contract.source + "->" +
                                               contract.target,
                                           program_hash(graph),
                                           program_hash(out.program), out.verdict,
                                           rules);
    out.detail =
        "WHOLE-PROGRAM LOWERING (graph/SSA -> linear three-address) CERTIFIED.\n"
        "Program: " + contract.source + " -> " + contract.target +
        ", " + std::to_string(graph.instructions.size()) + " application(s), " +
        std::to_string(graph.parameters.size()) + " parameter(s), " +
        std::to_string(graph.returns.size()) + " returned value(s).\n"
        "Schedule (effect-order-preserving topological order): [" + seq + "]\n"
        "Operand rewriting: the target representation is an ordered sequence; each "
        "application is renamed to its contract target operation and keeps its "
        "operand values unchanged (value names are representation-independent in "
        "this program model, so the data-flow edges are preserved 1:1).\n"
        "Obligations discharged: source SSA/data-flow validity; declared operand/"
        "result types and arity; canonical effect-order-preserving linearisation; "
        "per-operation correspondence via a09 sound canonical-form reflexivity "
        "(" + std::to_string(out.mapping_used.size()) + " pair(s)); output validity "
        "and linearity in '" + dst_ir.name() + "'; effect-set preservation {" +
        effect_csv(es) + "}.\n"
        "Proof principle: " + kCompositionPrinciple +
        " — every lowered instruction is the corresponding source operation "
        "applied to the same operand values, executed in an order that preserves "
        "the relative order of every effectful instruction, so a straight-line run "
        "computes the same values, performs the same effects in the same order and "
        "traps identically.\n"
        "Concrete execution is NOT used here; see the evidence record for bounded "
        "differential samples (evidence only, never a universal-equivalence proof).\n"
        "Operation correspondence (a09) and this whole-program lowering are "
        "DIFFERENT obligations: a09 proves single operations; this hop additionally "
        "proves ordering, data flow, representation and effect preservation.";
    return out;
}

// --------------------------------------------------------------------------
// 12. Hop B — linear three-address -> slot stack machine.
//
// Operand rewriting: each source value gets one permanent slot; each Apply
// pops its stacked operands in declared order (or binds a declared immediate);
// each single-result Apply stores into the result's slot. Obligations: input
// linearity, per-op correspondence (a09 reflexivity, reused), declared types
// and effects, slot def-use correspondence, stack discipline (independently
// re-verified by verify_stack_program), and effect-set preservation.
// --------------------------------------------------------------------------
inline StackHopOutcome lower_linear_to_stack(const Program &linear,
                                             const SemanticModel &src_ir,
                                             const SemanticModel &dst_ir,
                                             const ProgramLoweringContract &contract,
                                             const Budget &budget) {
    StackHopOutcome out;
    auto reject = [&](const std::string &msg) {
        out.ok = false;
        out.verdict = Verdict::Unknown;
        out.checks.fail(msg);
        out.detail = "WHOLE-PROGRAM LOWERING (linear -> stack) REFUSED. " + msg +
                     "\nNo partial or approximate program is emitted.";
        return out;
    };

    if (contract.mapping.empty())
        return reject("unsupported: the lowering contract has no usable mapping "
                      "(empty, malformed or unknown protocol)");
    if (contract.source != src_ir.name() || contract.target != dst_ir.name())
        return reject("contract/IR mismatch: contract is '" + contract.source +
                      "' -> '" + contract.target + "' but the models are '" +
                      src_ir.name() + "' -> '" + dst_ir.name() + "'");
    if (linear.ir != src_ir.name())
        return reject("program/IR mismatch: the program declares IR '" + linear.ir +
                      "' but the source model is '" + src_ir.name() + "'");
    if (linear.representation != "linear")
        return reject("representation mismatch: hop B expects a 'linear' input, got '" +
                      linear.representation + "'");
    if (src_ir.canonical_hash() == dst_ir.canonical_hash())
        return reject("source and target declarations are identical; a cross-IR "
                      "lowering requires distinct IR profiles");

    Check v = validate_linear(linear, src_ir);
    if (!v.ok) return reject("invalid linear input: " + v.error_text());
    out.checks.notes.insert(out.checks.notes.end(), v.notes.begin(), v.notes.end());

    if (program_node_count(linear) > budget.max_nodes)
        return reject("budget exceeded: program has " +
                      std::to_string(program_node_count(linear)) +
                      " node(s), max_nodes=" + std::to_string(budget.max_nodes));

    const std::set<Op> comm = a09::derive_commutative_ops(src_ir, dst_ir);

    StackProgram sp;
    sp.ir = dst_ir.name();
    sp.source_ir = src_ir.name();

    std::map<std::string, std::size_t> slot_of;
    std::map<std::string, Type> type_of;
    std::size_t next_slot = 0;
    for (const auto &pa : linear.parameters) {
        slot_of[pa.name] = next_slot;
        type_of[pa.name] = pa.type;
        sp.parameters.push_back(SlotBinding{pa.name, next_slot, pa.type});
        ++next_slot;
    }

    for (const auto &a : linear.instructions) {
        const OperationDecl *so = src_ir.find(a.op);
        const ProgramMapping *m = find_mapping(contract, a.op);
        if (!m)
            return reject("unsupported: no lowering mapping for operation '" + a.op +
                          "' (refusing to approximate it)");
        const OperationDecl *to = dst_ir.find(m->target);
        if (!to)
            return reject("unsupported: target IR '" + dst_ir.name() +
                          "' does not declare operation '" + m->target +
                          "' (refusing to approximate it)");
        std::string why;
        if (!operation_obligation(*so, *to, m->correspondence, comm, &why))
            return reject("operation correspondence '" + a.op + "' -> '" + m->target +
                          "' failed: " + why);
        out.mapping_used.push_back(*m);

        StackInstr apply;
        apply.kind = StackInstrKind::Apply;
        apply.op = m->target;
        apply.args.resize(a.operands.size());
        for (std::size_t j = 0; j < a.operands.size(); ++j) {
            const Operand &o = a.operands[j];
            if (o.kind == OperandKind::Immediate) {
                apply.args[j].from_stack = false;
                apply.args[j].bits = o.bits & mask_of(o.type.width);
                apply.args[j].type = o.type;
            } else {
                auto it = slot_of.find(o.value);
                if (it == slot_of.end())
                    return reject("data-flow violation: operand value '" + o.value +
                                  "' has no slot binding");
                StackInstr rd;
                rd.kind = StackInstrKind::PushSlot;
                rd.slot = it->second;
                sp.instructions.push_back(rd);
                apply.args[j].from_stack = true;
            }
        }
        sp.instructions.push_back(apply);
        if (to->results.size() == 1) {
            const std::size_t slot = next_slot++;
            slot_of[a.result] = slot;
            type_of[a.result] = to->results[0].type;
            out.bindings.push_back(SlotBinding{a.result, slot, to->results[0].type});
            StackInstr st;
            st.kind = StackInstrKind::StoreSlot;
            st.slot = slot;
            st.type = to->results[0].type;
            sp.instructions.push_back(st);
        }
    }

    for (const auto &r : linear.returns) {
        auto it = slot_of.find(r);
        if (it == slot_of.end())
            return reject("data-flow violation: returned value '" + r +
                          "' has no slot binding");
        sp.returns.push_back(SlotBinding{r, it->second, type_of.at(r)});
    }
    sp.slot_count = next_slot;

    StackCheck sc = verify_stack_program(sp, dst_ir);
    out.checks.ok = sc.ok;
    out.checks.errors = sc.errors;
    out.checks.notes.insert(out.checks.notes.end(), sc.notes.begin(), sc.notes.end());
    out.checks.height_after = sc.height_after;
    out.checks.max_height = sc.max_height;
    out.checks.slot_types = sc.slot_types;
    if (!sc.ok)
        return reject("emitted stack program failed independent verification: " +
                      sc.error_text());

    const EffectSet es = effect_union(linear, src_ir);
    EffectSet et;
    for (const auto &i : sp.instructions)
        if (i.kind == StackInstrKind::Apply) {
            const OperationDecl *d = dst_ir.find(i.op);
            if (d) et.bits |= d->effects.bits;
        }
    if (es.bits != et.bits)
        return reject("effect preservation failed: source effect set {" +
                      effect_csv(es) + "} != stack effect set {" + effect_csv(et) +
                      "}");

    std::string slots_csv;
    for (const auto &kv : slot_of) {
        if (!slots_csv.empty()) slots_csv += ",";
        slots_csv += kv.first + ":" + std::to_string(kv.second);
    }
    std::string heights;
    for (std::size_t i = 0; i < sc.height_after.size(); ++i)
        heights += (i ? "," : "") + std::to_string(sc.height_after[i]);

    std::vector<std::string> rules;
    rules.push_back(kStructurePrinciple);
    rules.push_back("StackDiscipline");
    rules.push_back("SlotDefUseCorrespondence");
    rules.push_back("SignatureTypeEffectPreserved");
    rules.push_back(kCompositionPrinciple);
    rules.push_back("w.hop=stack");
    rules.push_back("w.contract=" + contract.source + ">" + contract.target);
    rules.push_back("w.mapping=" + mapping_form(out.mapping_used));
    rules.push_back("w.srcprog=" + program_form(linear));
    rules.push_back("w.stackprog=" + stack_form(sp));
    rules.push_back("w.slots=" + slots_csv);
    rules.push_back("w.heights=" + heights);
    rules.push_back("w.effects=" + effect_csv(es));
    rules.push_back("w.budget=" + budget_form(budget));

    out.program = std::move(sp);
    out.ok = true;
    out.verdict = Verdict::Certified;
    out.certificate = make_hop_certificate("program:" + contract.source + "->" +
                                               contract.target,
                                           program_hash(linear),
                                           stack_hash(out.program), out.verdict,
                                           rules);
    out.detail =
        "WHOLE-PROGRAM LOWERING (linear three-address -> slot stack machine) "
        "CERTIFIED.\n"
        "Program: " + contract.source + " -> " + contract.target + ", " +
        std::to_string(linear.instructions.size()) + " source application(s), " +
        std::to_string(out.program.instructions.size()) + " stack instruction(s), " +
        std::to_string(out.program.slot_count) + " slot(s), max operand height " +
        std::to_string(sc.max_height) + ".\n"
        "Operand rewriting: every source value is bound to exactly one slot (" +
        std::to_string(out.bindings.size()) + " result slot(s)); an operation "
        "application pops its declared operands in declaration order or binds a "
        "declared immediate, and stores its single result into the result slot. "
        "PushSlot/StoreSlot are pure value transport emitted by this lowering and "
        "are NOT target-model operations; every Apply is a declared '" +
        dst_ir.name() + "' operation evaluated by dynamo::sem::eval.\n"
        "Obligations discharged: input linearity; per-operation correspondence via "
        "a09 sound canonical-form reflexivity (" +
        std::to_string(out.mapping_used.size()) + " pair(s)); declared operand/"
        "result types; declared effects; slot def-use correspondence (no read "
        "before write, no double write, parameter slots read-only); stack "
        "discipline (independently re-verified: no underflow, empty stack at end, "
        "return slots defined); effect-set preservation {" + effect_csv(es) + "}.\n"
        "Proof principle: " + kCompositionPrinciple +
        " — instruction k of the stack program applies the same operation to the "
        "same operand values as instruction k of the linear program, stores the "
        "result in the same value's slot, and effects occur in the same order.\n"
        "Concrete execution is NOT used here; bounded differential samples are "
        "evidence only, never a universal-equivalence proof.";
    return out;
}

// --------------------------------------------------------------------------
// 13. Independent re-derivation of a whole-program hop certificate.
//     Reconstructs the contract and budget from the embedded witness, re-parses
//     both programs, RE-RUNS the hop and requires the re-derived program and
//     verdict to match. Nothing produced by the caller is trusted.
// --------------------------------------------------------------------------
inline bool witness_value(const std::vector<std::string> &rules, std::string_view tag,
                          std::string &out) {
    for (const auto &r : rules) {
        if (r.size() >= tag.size() && r.compare(0, tag.size(), tag) == 0) {
            out = r.substr(tag.size());
            return true;
        }
    }
    return false;
}

inline bool recheck_program_certificate(const Certificate &c,
                                        const SemanticModel &src_ir,
                                        const SemanticModel &dst_ir) {
    if (!c.independently_checkable()) return false;
    if (c.kind != kProgramCertKind) return false;
    if (c.protocol != "dynamo.certificate/v1") return false;
    if (c.solver != kProgramSolver) return false;

    std::string hop, contract, mapping, srcprog, dstprog, stackprog, budg;
    if (!witness_value(c.rules, "w.hop=", hop)) return false;
    if (!witness_value(c.rules, "w.contract=", contract)) return false;
    if (!witness_value(c.rules, "w.mapping=", mapping)) return false;
    if (!witness_value(c.rules, "w.srcprog=", srcprog)) return false;
    if (!witness_value(c.rules, "w.budget=", budg)) return false;

    ProgramLoweringContract pc;
    Budget budget;
    Program src;
    try {
        const std::size_t gt = contract.find('>');
        if (gt == std::string::npos) return false;
        pc.source = contract.substr(0, gt);
        pc.target = contract.substr(gt + 1);
        pc.mapping = mapping_from_form(mapping);
        budget = budget_from_form(budg);
        src = program_from_form(srcprog);
    } catch (...) {
        return false;
    }
    if (pc.source != src_ir.name() || pc.target != dst_ir.name()) return false;
    if (program_hash(src) != c.source_hash) return false;

    if (hop == "linear") {
        if (!witness_value(c.rules, "w.dstprog=", dstprog)) return false;
        Program dst;
        try {
            dst = program_from_form(dstprog);
        } catch (...) {
            return false;
        }
        if (program_hash(dst) != c.target_hash) return false;
        LinearHopOutcome re = lower_graph_to_linear(src, src_ir, dst_ir, pc, budget);
        if (!re.ok) return false;
        if (program_form(re.program) != dstprog) return false;
        if (program_hash(re.program) != c.target_hash) return false;
        if (is_proof_grade(c.verdict) != is_proof_grade(re.verdict)) return false;
        return true;
    }
    if (hop == "stack") {
        if (!witness_value(c.rules, "w.stackprog=", stackprog)) return false;
        StackProgram sp;
        try {
            sp = stack_from_form(stackprog);
        } catch (...) {
            return false;
        }
        if (stack_hash(sp) != c.target_hash) return false;
        StackHopOutcome re = lower_linear_to_stack(src, src_ir, dst_ir, pc, budget);
        if (!re.ok) return false;
        if (stack_form(re.program) != stackprog) return false;
        if (stack_hash(re.program) != c.target_hash) return false;
        if (is_proof_grade(c.verdict) != is_proof_grade(re.verdict)) return false;
        return true;
    }
    return false;
}

// --------------------------------------------------------------------------
// 14. Whole pipeline: Forge(graph) -> Mirth(linear) -> StackVM(stack).
//
// `ok` means BOTH hops certified AND (when evidence inputs are supplied) every
// sampled concrete run agreed. Concrete evidence can REFUTE a correspondence;
// it can never establish universal equivalence.
// --------------------------------------------------------------------------
struct WholeProgramOutcome {
    bool ok = false;
    Verdict verdict = Verdict::Unknown;
    LinearHopOutcome graph_hop;
    StackHopOutcome stack_hop;
    CorrespondenceEvidence graph_evidence;
    CorrespondenceEvidence stack_evidence;
    std::vector<Certificate> certificates;
    std::string detail;
};

inline WholeProgramOutcome lower_whole_program(
    const Program &graph, const SemanticModel &graph_ir,
    const SemanticModel &linear_ir, const SemanticModel &stack_ir,
    const ProgramLoweringContract &graph_contract,
    const ProgramLoweringContract &linear_contract, const Budget &budget,
    const std::vector<ProgramInputs> &evidence_inputs = {}) {
    WholeProgramOutcome out;
    out.graph_hop = lower_graph_to_linear(graph, graph_ir, linear_ir, graph_contract,
                                          budget);
    if (!out.graph_hop.ok) {
        out.detail = "WHOLE-PROGRAM LOWERING FAILED at hop A (graph -> linear).\n" +
                     out.graph_hop.detail;
        return out;
    }
    out.stack_hop =
        lower_linear_to_stack(out.graph_hop.program, linear_ir, stack_ir,
                              linear_contract, budget);
    if (!out.stack_hop.ok) {
        out.detail = "WHOLE-PROGRAM LOWERING FAILED at hop B (linear -> stack).\n" +
                     out.stack_hop.detail;
        return out;
    }

    out.certificates.push_back(out.graph_hop.certificate);
    out.certificates.push_back(out.stack_hop.certificate);

    if (!evidence_inputs.empty()) {
        out.graph_evidence = correspondence_programs(graph, graph_ir,
                                                     out.graph_hop.program,
                                                     linear_ir, evidence_inputs,
                                                     budget);
        out.stack_evidence = correspondence_stack(graph, graph_ir,
                                                  out.stack_hop.program, stack_ir,
                                                  evidence_inputs, budget);
    }

    const bool evidence_ok =
        (evidence_inputs.empty() ||
         (out.graph_evidence.all_equivalent() && out.stack_evidence.all_equivalent()));

    out.ok = out.graph_hop.ok && out.stack_hop.ok && evidence_ok;
    out.verdict = out.ok ? Verdict::Certified : Verdict::Unknown;

    out.detail =
        "WHOLE-PROGRAM LOWERING " +
        std::string(out.ok ? "CERTIFIED" : "REFUTED BY EVIDENCE") + ": " +
        graph_ir.name() + "(" + graph.representation + ") -> " + linear_ir.name() +
        "(" + out.graph_hop.program.representation + ") -> " + stack_ir.name() +
        "(stack).\n"
        "Hop A (graph -> linear): " + std::string(to_string(out.graph_hop.verdict)) +
        ", " + std::to_string(out.graph_hop.program.instructions.size()) +
        " instruction(s), schedule size " +
        std::to_string(out.graph_hop.schedule.size()) + ".\n"
        "Hop B (linear -> stack): " + std::string(to_string(out.stack_hop.verdict)) +
        ", " + std::to_string(out.stack_hop.program.instructions.size()) +
        " stack instruction(s), " +
        std::to_string(out.stack_hop.program.slot_count) + " slot(s).\n"
        "Both hop certificates are kind='" + std::string(kProgramCertKind) +
        "', solver='" + std::string(kProgramSolver) +
        "' and independently re-derivable via recheck_program_certificate().\n" +
        (evidence_inputs.empty()
             ? std::string("No concrete evidence inputs were supplied; equivalence "
                           "of runs is asserted by the structural + per-operation "
                           "composition argument only.\n")
             : ("Concrete correspondence evidence: hop A " +
                out.graph_evidence.summary() + ", hop B " +
                out.stack_evidence.summary() + ".\n" +
                out.stack_evidence.statement + "\n")) +
        "Scope: this is a PROGRAM-level transformation, not operation-level "
        "correspondence (a09). No native/binary decoding is performed or claimed; "
        "no loops, calls or whole-program lifting are provided.";
    if (!evidence_ok)
        out.detail += "\nEVIDENCE DISAGREED with the certified correspondence for at "
                      "least one sampled input; the result is deliberately marked "
                      "Unknown (bounded execution may refute, never prove).";
    return out;
}

// --------------------------------------------------------------------------
// 15. Capability statement (printed by the test; mirrors docs/16's honesty).
// --------------------------------------------------------------------------
inline std::string scope_statement() {
    return
        "program_lowering (W10) capability statement\n"
        "  Level 1 (a09::verify_lowering / a09::lift): operation correspondence "
        "only.\n"
        "  Level 2 (this header): whole-program lowering with executable "
        "programs.\n"
        "  Supported: straight-line, acyclic, call-free programs; 0/1-result "
        "operations; declared integer/bool/float/vector/bits types up to 64 bits; "
        "graph -> linear (effect-order-preserving topological schedule) and linear "
        "-> slot stack machine (operand-to-slot rewriting).\n"
        "  Refused explicitly: missing target operation, missing contract mapping, "
        "arity/type/effect mismatch, multi-result operations, cyclic dependence, "
        "effect-order conflicts, non-linear 'linear' input, stack underflow, "
        "immediate operands of non-integer type.\n"
        "  Not provided: native/binary decoding, whole-program lifting, loops, "
        "calls, recursion, exceptions beyond the model's Trap/undefined, universal "
        "equivalence from testing.";
}

} // namespace proglower
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_PROGRAM_LOWERING_HPP
