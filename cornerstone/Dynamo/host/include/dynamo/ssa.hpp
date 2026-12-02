#ifndef DYNAMO_SSA_HPP
#define DYNAMO_SSA_HPP

#include <dynamo/ldynamo.hpp>

namespace dynamo {

// A value reference has a string payload and an empty type. An immediate
// carries its integer literal and explicit type. These are input records;
// neither construction nor parsing establishes that a program is valid.
struct SsaOperand {
    std::variant<std::string, std::int64_t> value;
    std::string type;
};

struct SsaIncoming {
    std::string block;
    SsaOperand value;
};

struct SsaInstruction {
    std::string op;
    std::optional<std::string> result;
    std::optional<std::string> type;
    std::vector<SsaOperand> args;
    std::vector<std::string> targets;
    std::vector<SsaIncoming> incoming;
};

struct SsaParameter {
    std::string id;
    std::string type;
};

struct SsaBlock {
    std::string id;
    std::vector<SsaInstruction> instructions;
};

struct SsaProgram {
    std::string ir;
    std::string entry;
    std::vector<SsaParameter> parameters;
    std::vector<SsaBlock> blocks;
};

struct SsaDiagnostic {
    std::string code;
    std::string message;
    std::optional<std::string> block;
    std::optional<std::size_t> instruction; // Zero-based within the input block.
};

// Rejects malformed dynamo.ssa-program.v1 JSON with std::invalid_argument.
SsaProgram parse_ssa_program(std::string_view json);

// Returns no diagnostics on success. Verifies the supported SSA subset, not
// the equivalence of programs or project-specific Lua callbacks.
std::vector<SsaDiagnostic> verify_ssa_program(const Model &model, const SsaProgram &program);

} // namespace dynamo

#endif
