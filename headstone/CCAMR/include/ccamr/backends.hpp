#pragma once
/// @file backends.hpp
/// @implstring Honest backend inventory. A backend is "available" only when a
/// tested artifact exists: real machine code for native, a reviewed generated
/// runtime for VMWeave, or the bounded reference interpreter. Enums and target
/// triples alone are never evidence. `backend_report()` is the machine-readable
/// truth table used by docs/backends.md and tests/backend_test.cpp.
#include "bytecode.hpp"
#include "native_amd64.hpp"
#include "native_risc.hpp"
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
/// being mapped to a guessed ABI.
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
        result.relocation_model = "PC-relative rel32 internal branches; ELF64 R_X86_64_PC32 and R_X86_64_PLT32 evidence object";
        result.recognized = true;
    } else if (triple == "aarch64-unknown-linux-gnu" || triple == "aarch64-linux-gnu" ||
               triple == "aarch64-unknown-linux-musl" || triple == "aarch64-linux-musl") {
        result.abi = "AAPCS64, LP64";
        result.object_format = "ELF64 little-endian";
        result.relocation_model = "in-process B imm26 fixups; context-indirect calls, no ELF relocations";
        result.recognized = true;
    } else if (triple == "riscv64-unknown-linux-gnu" || triple == "riscv64-linux-gnu" ||
               triple == "riscv64-unknown-linux-musl" || triple == "riscv64-linux-musl") {
        result.abi = "RISC-V LP64D psABI";
        result.object_format = "ELF64 little-endian";
        result.relocation_model = "in-process AUIPC/JALR fixups; context-indirect calls, no ELF relocations";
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

inline std::vector<std::string> risc_blockers() {
    return {
        "excludes managed objects, strings, captured upvalues, variadic closures, "
        "vararg access, metamethods, tail calls and open call arguments",
        "open result lists and call frames are bounded by native frame capacity",
        "ELF objects require a caller-supplied context and prototype function table",
        "scalar subset only; no Lua 5.4 conformance claim or sandbox",
    };
}

} // namespace backends_detail

/// Full inventory in a stable order: reference VM, VMWeave, native. Use
/// `backend_status` to check in-process execution on a particular target.
inline std::vector<BackendInfo> backend_inventory() {
    std::vector<BackendInfo> out;
    out.push_back({Backend::reference_vm, Readiness::prototype, true,
                   "bounded reference interpreter over verified bytecode (vm.hpp): "
                   "frames, closures/upvalues, varargs, multiple results, tables, "
                   "metamethods, errors, limits and basic coroutines; not Lua 5.4 "
                   "conformance",
                    {"object results from run()/VM::execute decay to nil; "
                    "run_retained() is the additive seam that keeps them alive",
                    "no full Lua 5.4 differential suite",
                    "not a sandbox or security boundary"}});
    out.push_back({Backend::vmweave, Readiness::prototype, true,
                    "vmweave/ccamr_bytecode.lua pins all "
                        + std::to_string(vmweave::kOpcodeCount) +
                        " opcode numbers and operand arities. lower_to_tape lowers "
                        "verified bytecode into tape cells. Header-only generated dispatch "
                        "fetches those cells directly and uses shared frame, value and GC "
                        "semantics for tables, calls, closures/upvalues, varargs, "
                        "metamethods, multi-results, errors and coroutines. "
                        "tests/backend_test.cpp differential-tests it against run()",
                    {"JMP goto/live-local metadata is not in the tape ABI and is "
                     "rejected by lowering",
                     "opcode and object semantics share CCAMR's execution core; "
                     "separately loaded bytecode uses reference dispatch",
                     "no Lua 5.4 conformance claim for the tape path; differential "
                     "coverage is the tests/backend_test.cpp corpus"}});
    BackendInfo native;
    native.backend = Backend::native;
    native.readiness = Readiness::prototype;
    native.available = true;
    native.detail = "scalar native machine-code and ELF64 emission for Linux "
                    "AMD64, AArch64 AAPCS64 and RV64 LP64D; W^X execution "
                    "requires an explicit matching target (see backend_status). "
                    "AArch64 and RV64 also support cross-host object emission.";
    native.blockers = backends_detail::risc_blockers();
    native.blockers.push_back("amd64 ELF64 is an evidence object with an undefined helper");
    out.push_back(std::move(native));
    return out;
}

/// Truth table for one target. `reference_vm` ignores the architecture;
/// `vmweave` is architecture-neutral (tape ABI) and returns the same honest
/// prototype status; `native` reports W^X execution on the requested target.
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
        status.detail = "lower_to_tape from verified bytecode; header-only generated "
                        "dispatch runs verified tape cells with shared CCAMR value, "
                        "frame and GC semantics, differential-tested against run()";
        status.blockers = {"JMP goto/live-local metadata is rejected by lowering",
                           "separately loaded bytecode uses reference dispatch",
                           "no Lua 5.4 conformance claim for the tape path"};
        return status;
    }
    status.available = false;
    status.readiness = Readiness::unavailable;
    status.detail = std::string("native ") + to_string(target.architecture) +
                    " execution is unavailable for this target";
    if (target.triple.empty()) {
        status.blockers.push_back("native execution requires an explicit recognized Linux target triple");
        return status;
    }
    const TargetValidation validation = validate_target(target.triple);
    if (!validation.recognized) {
        status.blockers.push_back("target triple: " + validation.error);
        return status;
    }
    if (validation.architecture != target.architecture) {
        status.blockers.push_back("target triple architecture does not match requested architecture");
        return status;
    }
    if (target.architecture == Architecture::amd64) {
        if (!native_amd64::host_supports_jit()) {
            status.blockers.push_back("amd64 emitter requires a Linux x86-64 host");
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
    const auto isa = target.architecture == Architecture::aarch64
        ? native_risc::ISA::aarch64 : native_risc::ISA::riscv64;
    status.blockers = backends_detail::risc_blockers();
    if (!native_risc::host_supports_jit(isa)) {
        status.detail += "; cross emission of machine code and ELF64 ET_REL is available";
        status.blockers.push_back("JIT requires the matching little-endian Linux LP64 target "
                                  "(AAPCS64 or RV64 with M/F/D and LP64D)");
        return status;
    }
    status.available = true;
    status.readiness = Readiness::prototype;
    status.detail = validation.abi + " scalar JIT and ELF64 ET_REL emission: "
        "nil/boolean/integer/float values, native slot operations and control flow, "
        "integer/double arithmetic with shared helpers for mixed and edge cases, "
        "comparisons, capture-free calls, fixed/bounded-open returns, step limits and errors";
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
