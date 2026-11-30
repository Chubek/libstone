#pragma once
/// @file backends.hpp
/// @implstring Honest backend inventory. A backend is "available" only when a
/// tested artifact exists: real machine code for native, a reviewed generated
/// runtime for VMWeave, or the bounded reference interpreter. Enums and target
/// triples alone are never evidence. `backend_report()` is the machine-readable
/// truth table used by docs/backends.md and tests/backend_test.cpp.
#include "bytecode.hpp"
#include "native_amd64.hpp"
#include "vmweave_runtime.hpp"
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ccamr {

/// Execution strategies ordered by implementation maturity, not target count.
enum class Architecture { amd64, aarch64, riscv64 };
enum class Backend { reference_vm, vmweave, native };

enum class Readiness {
    unavailable,  // no executable artifact
    prototype,    // tested, deliberately bounded subset
    complete      // full documented feature set for the declared surface
};

inline const char* to_string(Backend backend) noexcept {
    switch (backend) {
    case Backend::reference_vm: return "reference_vm";
    case Backend::vmweave: return "vmweave";
    case Backend::native: return "native";
    }
    return "unknown";
}
inline const char* to_string(Architecture arch) noexcept {
    switch (arch) {
    case Architecture::amd64: return "amd64";
    case Architecture::aarch64: return "aarch64";
    case Architecture::riscv64: return "riscv64";
    }
    return "unknown";
}
inline const char* to_string(Readiness readiness) noexcept {
    switch (readiness) {
    case Readiness::unavailable: return "unavailable";
    case Readiness::prototype: return "prototype";
    case Readiness::complete: return "complete";
    }
    return "unavailable";
}

struct Target {
    Backend backend = Backend::reference_vm;
    Architecture architecture = Architecture::amd64;
    /// Empty means "host/default"; a non-empty triple is validated below.
    std::string triple;
};

struct BackendStatus {
    bool available = false;
    Readiness readiness = Readiness::unavailable;
    std::string detail;
    /// Specific blockers, empty when `available && readiness == complete`.
    std::vector<std::string> blockers;
};

struct BackendInfo {
    Backend backend = Backend::reference_vm;
    Readiness readiness = Readiness::unavailable;
    bool available = false;
    std::string detail;
    std::vector<std::string> blockers;
};

/// Parsed target triple: ABI and object/format facts are reported only for
/// triples this implementation actually recognizes. Recognition is inventory,
/// not support.
struct TargetValidation {
    bool recognized = false;
    std::string error;
    Architecture architecture = Architecture::amd64;
    std::string abi;
    std::string object_format;
    std::string relocation_model;
    std::vector<std::string> blockers;
};

inline bool parse_architecture(std::string_view name, Architecture& out) noexcept {
    if (name == "amd64" || name == "x86_64") { out = Architecture::amd64; return true; }
    if (name == "aarch64" || name == "arm64") { out = Architecture::aarch64; return true; }
    if (name == "riscv64") { out = Architecture::riscv64; return true; }
    return false;
}

/// Recognize the handful of triples whose ABI facts this tree records. This is
/// deliberately narrow: an unknown or malformed triple is rejected instead of
/// being mapped to a guessed ABI. Even a recognized triple has no native code
/// generator here, so `blockers` always explains that.
inline TargetValidation validate_target(std::string_view triple) {
    TargetValidation result;
    if (triple.empty()) {
        result.error = "empty target triple";
        return result;
    }
    const std::size_t first = triple.find('-');
    if (first == std::string_view::npos || first == 0) {
        result.error = "target triple lacks an architecture component";
        return result;
    }
    if (!parse_architecture(triple.substr(0, first), result.architecture)) {
        result.error = "unrecognized architecture in target triple";
        return result;
    }
    if (triple == "x86_64-unknown-linux-gnu" || triple == "x86_64-linux-gnu") {
        result.abi = "System V AMD64 psABI, LP64";
        result.object_format = "ELF64 little-endian";
        result.relocation_model = "PC-relative rel32 internal branches; in-process W^X image, no object/relocation writer";
        result.recognized = true;
    } else if (triple == "aarch64-unknown-linux-gnu" || triple == "aarch64-linux-gnu") {
        result.abi = "AAPCS64, LP64";
        result.object_format = "ELF64 little-endian";
        result.relocation_model = "AArch64 ELF relocations; no generator emitted";
        result.recognized = true;
    } else if (triple == "riscv64-unknown-linux-gnu" || triple == "riscv64-linux-gnu") {
        result.abi = "RISC-V LP64D psABI";
        result.object_format = "ELF64 little-endian";
        result.relocation_model = "RISC-V ELF relocations; no generator emitted";
        result.recognized = true;
    } else {
        result.error = "target triple not recognized by this tree";
        return result;
    }
    return result;
}

namespace backends_detail {

inline std::vector<std::string> amd64_blockers() {
    return {
        "native subset excludes strings/tables/userdata/functions with captured "
        "upvalues, varargs, metamethods, coroutines, tail calls and multi-result "
        "calls with an open argument list",
        "no Lua 5.4 conformance claim: the native oracle corpus is "
        "tests/native_test.cpp, not the upstream suite",
        "the relocatable object is evidence, not a link-ready artifact: its "
        "foreign helper symbol is left undefined and no linker/loader executes it",
        "not a sandbox: W^X code pages are emitted in this process",
    };
}

inline std::vector<std::string> native_blockers(Architecture arch) {
    std::vector<std::string> blockers;
    if (arch == Architecture::amd64) {
        blockers.push_back("native amd64 requires an explicit recognized "
                           "x86_64-*-linux-gnu target triple; the empty/default "
                           "target does not claim host JIT");
        blockers.push_back("emitter is enabled only on Linux x86-64");
        blockers.push_back("no Lua table/string/upvalue/coroutine/vararg lowering");
        blockers.push_back("no object/relocation writer and no Lua 5.4 parity corpus");
        return blockers;
    }
    blockers.push_back("no Lua IR -> MachineIR lowering for " + std::string(to_string(arch)));
    blockers.push_back("no instruction selection, register allocation, calling-convention mapping or stack maps");
    blockers.push_back("no object emission, relocation or linker path; no W^X lifecycle for " + std::string(to_string(arch)) + " code");
    blockers.push_back("no tested native Lua code generation or Lua 5.4 parity corpus");
    return blockers;
}

} // namespace backends_detail

/// Full inventory in a stable order: reference VM, VMWeave, native. The native
/// entry is never available as a whole because aarch64/riscv64 have no emitter;
/// per-target amd64 status (with relocatable-object evidence) comes from
/// `backend_status`. The legacy `native/amd64_emit.hpp` four-instruction proof
/// of concept is not part of this inventory.
inline std::vector<BackendInfo> backend_inventory() {
    std::vector<BackendInfo> out;
    out.push_back({Backend::reference_vm, Readiness::prototype, true,
                   "bounded reference interpreter over verified bytecode (vm.hpp): "
                   "frames, closures/upvalues, varargs, multiple results, tables, "
                   "metamethods, errors, limits and basic coroutines; not Lua 5.4 "
                   "conformance",
                   {"function-valued `table.sort` comparators and `string.gsub` "
                    "replacements remain explicit refusals (no closure-consuming "
                    "library seam yet)",
                    "object results from run()/VM::execute decay to nil; "
                    "run_retained() is the additive seam that keeps them alive",
                    "no full Lua 5.4 differential suite",
                    "not a sandbox or security boundary"}});
    out.push_back({Backend::vmweave, Readiness::prototype, true,
                   "vmweave/ccamr_bytecode.lua pins all "
                       + std::to_string(vmweave::kOpcodeCount) +
                       " opcode numbers and operand arities; VMWeave validates and "
                       "generates a structural tape validator. tape.hpp lowers "
                       "verified bytecode into tape cells (lower_to_tape) and rejects "
                       "unrepresentable instructions. vmweave_runtime.hpp executes a "
                       "validated tape with (a) a reviewed hand-written inline cell "
                       "interpreter for the side-effect-free value subset and (b) the "
                       "reference machine over the decoded, re-verified tape for "
                       "tables, calls/method/tail calls, closures/upvalues, varargs, "
                       "metamethods, multi-results, errors and coroutines. "
                       "tests/backend_test.cpp differential-tests both against run()",
                   {"JMP goto/live-local metadata is not in the tape ABI and is "
                    "rejected by lowering",
                    "managed constructs execute on the reference machine after "
                    "tape decode; there is no independent tape object/frame runtime",
                    "generated C is not packaged as a header (external, non-inline "
                    "symbols; not ODR-safe); the generated non-consumer artifact is "
                    "checked in under vmweave/generated/",
                    "no Lua 5.4 conformance claim for the tape path; differential "
                    "coverage is the tests/backend_test.cpp corpus"}});
    BackendInfo native;
    native.backend = Backend::native;
    native.readiness = Readiness::unavailable;  // backend-wide: aarch64/riscv64 absent
    native.available = false;  // per-target amd64 status is reported by backend_status
    native.detail = "in-process amd64 emitter plus a relocatable ELF64 "
                    "(ET_REL) object writer with sections, symbols and RELA "
                    "relocations over a documented verified-bytecode "
                    "subset (include/ccamr/native_amd64.hpp): integer/float "
                    "arithmetic and comparison, fixed scratch registers, calls "
                    "through the C ABI context function table, returns, step "
                    "limits and error exits. It is selected only for an explicit "
                    "recognized x86_64-*-linux-gnu target on a Linux x86-64 host; "
                    "this inventory row stays unavailable because aarch64 and "
                    "riscv64 have no emitter (see per-target backend_status)";
    native.blockers = backends_detail::amd64_blockers();
    native.blockers.push_back("aarch64 and riscv64 native emitters are absent");
    out.push_back(std::move(native));
    return out;
}

/// Truth table for one target. `reference_vm` ignores the architecture;
/// `vmweave` is architecture-neutral (tape ABI) and returns the same honest
/// prototype status; `native` is always unavailable with specific blockers.
inline BackendStatus backend_status(const Target& target) {
    BackendStatus status;
    if (target.backend == Backend::reference_vm) {
        status.available = true;
        status.readiness = Readiness::prototype;
        status.detail = "bounded reference interpreter over verified bytecode "
                        "(frames, closures/upvalues, varargs, multi-results, tables, "
                        "metamethods, errors, limits, coroutines, yieldable "
                        "pcall/xpcall); object results need run_retained()";
        return status;
    }
    if (target.backend == Backend::vmweave) {
        status.available = true;
        status.readiness = Readiness::prototype;
        status.detail = "VMWeave-validated tape ABI + lower_to_tape from verified "
                        "bytecode; a hand-written inline cell interpreter runs the "
                        "side-effect-free value subset (wrapping integers), while "
                        "tables, calls, closures/upvalues, varargs, metamethods, "
                        "multi-results, errors and coroutines are executed by the "
                        "reference machine over the decoded, re-verified tape; both "
                        "differential-tested against run()";
        status.blockers = {"managed constructs delegate to the reference machine "
                           "after tape decode; no independent tape object runtime",
                           "JMP goto/live-local metadata is rejected by lowering",
                           "generated C not ODR-safe as a header (non-consumer "
                           "artifact under vmweave/generated/)",
                           "no Lua 5.4 conformance claim for the tape path"};
        return status;
    }
    status.available = false;
    status.readiness = Readiness::unavailable;
    status.detail = std::string("native ") + to_string(target.architecture) +
                    " code generation is unavailable for this target";
    status.blockers = backends_detail::native_blockers(target.architecture);
    if (target.architecture == Architecture::amd64 && !target.triple.empty()) {
        const TargetValidation validation = validate_target(target.triple);
        if (!validation.recognized) {
            status.blockers.push_back("target triple: " + validation.error);
            return status;
        }
        if (validation.architecture != Architecture::amd64) {
            status.blockers.push_back("target triple architecture does not match requested amd64");
            return status;
        }
        if (!native_amd64::host_supports_jit()) {
            status.blockers.push_back("compiled host is not Linux x86-64; the "
                                      "amd64 emitter is disabled");
            return status;
        }
        status.available = true;
        status.readiness = Readiness::prototype;
        status.detail = "in-process amd64 emitter and a relocatable ELF64 "
                        "(ET_REL, EM_X86_64) object writer for a documented "
                        "verified-bytecode subset: nil/boolean/integer/float "
                        "slots, MOVE, "
                        "ADD/SUB/MUL/DIV/IDIV/MOD/POW/UNM and bitwise operations, "
                        "numeric comparisons, NOT/JMP/BRANCH, CLOSURE without "
                        "GETUPVAL/SETUPVAL, CALL through the NativeContext function "
                        "table, fixed/open RETURN, SAFEPOINT step limits and ERROR. "
                        "Strings, tables, varargs, metamethods, coroutines and "
                        "captured upvalues are refused at compile time. Not Lua 5.4 "
                        "conformance and not a sandbox";
        status.blockers = backends_detail::amd64_blockers();
        return status;
    }
    if (target.architecture == Architecture::amd64 && target.triple.empty()) {
        status.blockers.push_back("native amd64 requires an explicit recognized "
                                  "x86_64-*-linux-gnu target triple");
        return status;
    }
    if (!target.triple.empty()) {
        const TargetValidation validation = validate_target(target.triple);
        if (!validation.recognized) {
            status.blockers.push_back("target triple: " + validation.error);
        }
    }
    return status;
}

/// Deterministic textual report: one block per backend, then one line per
/// target/architecture. Tests parse the "available=" fields.
inline std::string backend_report() {
    std::string out;
    for (const BackendInfo& info : backend_inventory()) {
        out += "backend=";
        out += to_string(info.backend);
        out += " available=";
        out += info.available ? "true" : "false";
        out += " readiness=";
        out += to_string(info.readiness);
        out += "\n  detail: ";
        out += info.detail;
        out += "\n";
        for (const std::string& blocker : info.blockers) {
            out += "  blocker: ";
            out += blocker;
            out += "\n";
        }
    }
    constexpr std::array<Architecture, 3> arches = {
        Architecture::amd64, Architecture::aarch64, Architecture::riscv64};
    for (Architecture arch : arches) {
        Target target;
        target.backend = Backend::native;
        target.architecture = arch;
        const BackendStatus status = backend_status(target);
        out += "native ";
        out += to_string(arch);
        out += " available=";
        out += status.available ? "true" : "false";
        out += " readiness=";
        out += to_string(status.readiness);
        out += "\n";
    }
    for (const char* triple : {"x86_64-unknown-linux-gnu", "aarch64-unknown-linux-gnu",
                               "riscv64-unknown-linux-gnu"}) {
        Target target;
        target.backend = Backend::native;
        (void)parse_architecture(std::string_view(triple).substr(0, std::string_view(triple).find('-')), target.architecture);
        target.triple = triple;
        const BackendStatus status = backend_status(target);
        out += "native triple=";
        out += triple;
        out += " available=";
        out += status.available ? "true" : "false";
        out += " readiness=";
        out += to_string(status.readiness);
        out += "\n";
    }
    return out;
}

} // namespace ccamr
