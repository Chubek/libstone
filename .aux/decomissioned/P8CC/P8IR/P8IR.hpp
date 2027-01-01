#pragma once

#include <p8code/model.hpp>

#include <map>
#include <optional>
#include <tuple>
#include <utility>
#include <variant>

namespace p8ir {

struct SourceSpan {
    std::size_t begin, end; // Half-open byte offsets in the current source.
};

using InstructionLocations =
    std::map<std::tuple<p8code::Id, p8code::Id, p8code::Id>, SourceSpan>;

// Scalar operations are modeled independently of the object instruction
// encoding. Operations outside this profile are opaque sequencing barriers.
enum class ScalarOp { add, sub, mul, div, rem, neg, bit_and, bit_or, bit_xor };
enum class Overflow { checked, wrapping, saturating };
enum class Rewrite { none, scalar_constants };

struct Literal {
    p8code::Id type;
    std::int64_t immediate;
};

struct ConstantRef {
    p8code::Id type;
    p8code::Id index;
};

struct Scalar {
    ScalarOp operation;
    p8code::Id type;
    Overflow overflow;
};

struct Instruction {
    std::variant<Literal, ConstantRef, Scalar, p8code::Instruction> value;
    SourceSpan source;
};

using Block = std::vector<Instruction>;
using BlockId = std::pair<p8code::Id, p8code::Id>; // Function, block.

class Module {
public:
    // Original code for the frontend's verifier and diagnostic analyzers.
    p8code::Module preview(InstructionLocations& locations) const;

    // Analyze without modifying the IR. Calling emit with scalar rewriting
    // enabled reuses these findings, or analyzes on demand.
    void analyze();

    // Locations are rebuilt for the actual emitted instruction indices.
    p8code::Module emit(InstructionLocations& locations,
                        Rewrite rewrite = Rewrite::scalar_constants) &&;

private:
    struct Replacement {
        std::size_t first, last; // Inclusive operation indices in the original block.
        Literal literal;
    };

    friend class Builder;
    Module(p8code::Module descriptors, std::map<BlockId, Block> blocks);

    p8code::Module descriptors_;
    std::map<BlockId, Block> blocks_;
    std::optional<std::map<BlockId, std::vector<Replacement>>> rewrites_;
};

class Builder {
public:
    void append(p8code::Id function, p8code::Id block, p8code::Opcode opcode,
                std::vector<std::int64_t> operands, SourceSpan source);
    Module finish(p8code::Module descriptors) &&;

private:
    std::map<BlockId, Block> blocks_;
};

} // namespace p8ir
