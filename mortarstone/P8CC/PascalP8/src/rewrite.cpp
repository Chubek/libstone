#include "rewrite.hpp"

#include <asdl/rewrite.hpp>

#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace pascalp8::detail {
namespace {

using asdl::rewrite::Term;

constexpr auto rules = R"(
    (rules
        (rule (group ?literal) ?literal)
        (rule (not true) false)
        (rule (not false) true)
        (rule (and true true) true)
        (rule (and true false) false)
        (rule (and false true) false)
        (rule (and false false) false)
        (rule (or true true) true)
        (rule (or true false) true)
        (rule (or false true) true)
        (rule (or false false) false)
        (rule (xor true true) false)
        (rule (xor true false) true)
        (rule (xor false true) true)
        (rule (xor false false) false)
        (rule (= true true) true)
        (rule (= true false) false)
        (rule (= false true) false)
        (rule (= false false) true)
        (rule (<> true true) false)
        (rule (<> true false) true)
        (rule (<> false true) true)
        (rule (<> false false) false))
)";

sh_node get(sh_context* ctx, sh_id id) {
    sh_node node{};
    if (!sh_get(ctx, SH_AST, id, &node))
        throw std::runtime_error("invalid Pascal-P8 AST node");
    return node;
}

std::optional<bool> literal(sh_context* ctx, sh_id id) {
    const auto node = get(ctx, id);
    if (std::string_view(node.kind) == "pascalp8.boolean")
        return std::string_view(node.text) == "true";
    return std::nullopt;
}

std::optional<bool> apply(std::string_view op, std::initializer_list<bool> operands) {
    // Each invocation has at most three atoms, even for long Pascal chains.
    constexpr asdl::rewrite::Limits limits{256, 8, 1024, 2};
    static const auto bank = asdl::rewrite::rules(rules, limits);
    Term input{"", {{std::string(op), {}, false}}, true};
    for (const auto value : operands)
        input.children.push_back({value ? "true" : "false", {}, false});
    const auto result = asdl::rewrite::pattern(input, bank, limits);
    if (result == input) return std::nullopt;
    if (!result.list && result.atom == "true") return true;
    if (!result.list && result.atom == "false") return false;
    throw std::runtime_error("invalid Pascal-P8 Boolean rewrite result");
}

std::optional<bool> fold(sh_context* ctx, const sh_node& node) {
    const std::string_view kind(node.kind);
    if (kind == "pascalp8.group" || (kind == "pascalp8.unary" && std::string_view(node.text) == "not")) {
        if (const auto operand = literal(ctx, node.children[0]))
            return apply(kind == "pascalp8.group" ? "group" : "not", {*operand});
    }
    if (kind != "pascalp8.binary") return std::nullopt;

    // The parser represents each precedence level as a left-associated chain.
    // Only fold if every operand is a Boolean literal and every operator has
    // a rule. In particular, eager operators must never erase a call or move.
    auto result = literal(ctx, node.children[0]);
    for (std::size_t i = 1; result && i < node.count; ++i) {
        const auto operation = get(ctx, node.children[i]);
        const auto operand = literal(ctx, operation.children[0]);
        if (!operand) return std::nullopt;
        result = apply(operation.text, {*result, *operand});
    }
    return result;
}

int rewrite(sh_context* ctx, void*) {
    try {
        // The native parser creates children before their parents. Replacing
        // in place keeps node IDs and the complete original byte span.
        const auto count = sh_count(ctx, SH_AST);
        for (sh_id id = 0; id < count; ++id) {
            const auto node = get(ctx, id);
            if (const auto value = fold(ctx, node)) {
                const sh_node replacement{"pascalp8.boolean", *value ? "true" : "false",
                                          node.begin, node.end, nullptr, 0};
                if (!sh_replace(ctx, id, &replacement)) return 0;
            }
        }
        return 1;
    } catch (const std::exception& error) {
        return sh_fail(ctx, error.what());
    } catch (...) {
        return sh_fail(ctx, "unknown Pascal-P8 rewrite failure");
    }
}

} // namespace

bool install_rewrites(sh_context* ctx) {
    const sh_pipeline_stage stage{"asdl-rewrite", SH_ARTIFACT_PARSED, rewrite, nullptr};
    return sh_pipeline_add_stage(ctx, &stage) && sh_pipeline_place(ctx, "parse", stage.name, 1);
}

} // namespace pascalp8::detail
