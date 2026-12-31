#pragma once

#include "../../kernel.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace mlvm::dialect { class Registry; }
namespace mlvm::ir::scalar { class Block; }
namespace mlvm::syntax { struct Module; }

namespace mlvm::backend::mull {

enum class Stage { graph, mu3ac, assembly };

inline constexpr std::string_view assembly_target = "linux-amd64";

struct Options {
    std::string source_name = "<input>";
    bool optimize = true;
    // A replacement for Firestone's default bank. Rules are trusted and must
    // preserve MuLL semantics and graph shape.
    std::optional<std::string> rewrite_rules;

    // Assembly only: GNU assembler syntax for Linux ELF/System V AMD64.
    // The assembly requires Firestone's matching Mu3AC runtime when linked.
    std::string target{assembly_target};
    std::filesystem::path isa_directory;  // Empty uses Firestone's ISA lookup.
    std::filesystem::path selection_rules;  // Firestone's rwbank/mull-native.sexpr.
    bool print_result = false;
};

// Validate MuLL without running it, apply the graph rewrite bank unless
// disabled, and emit the selected artifact as text. Throws on failure.
std::string compile(std::string_view source, Stage stage, const Options& options = {});

// Lower a typed ILKERN module to MuLL source reusable with compile().
// Accepts one parameterless function with one block, explicit SSA results,
// and a ret terminator whose value names an SSA result. Supported operations:
// const (f64 or bool), fadd/fsub/fmul/fdiv (f64), eq/ne (f64 or bool operands
// of the same type), lt/le/gt/ge (f64 operands), and and/or/not (bool).
// Numeric operations use MuLL's finite binary64 semantics (including traps
// for division by zero and nonfinite results). Unsupported IR throws.
std::string lower_typed_scalar_to_mull(const mlvm_k_value* module);
std::string lower_typed_scalar_to_mull(const ir::scalar::Block& block);

// Register the flat scalar schemas in the arith and func namespaces.
// arith.constant() [literal] defines f64; arith.constant_bool() [literal]
// defines bool. arith.fadd/fsub/fmul/fdiv operate on f64, arith.eq/ne/
// lt/le/gt/ge compare f64, and arith.and/or/not operate on bool.
// The final operation must be func.return(%number) or func.return_bool(%flag).
// Neither namespace may already be registered.
void register_scalar_dialects(dialect::Registry& registry);

// Lower a flat module to reusable MuLL source. Constants must have exactly
// one matching literal, and no other operation can carry literals. Types and
// SSA definitions are checked even for modules constructed without the parser.
// Failures throw syntax::ParseError at the offending operation's byte offset.
std::string lower_typed_scalar_to_mull(const syntax::Module& module);

} // namespace mlvm::backend::mull
