#include "liblr_bridge.h"

#include <liblr/LexerGenerator.hpp>
#include <liblr/UTF8Automaton.hpp>
#include <iterator>
#include <limits>

namespace {
using namespace firestone::lr;

enum BraceToken { OpenBrace, CloseBrace, BraceText };

Lexer make_expr_lexer() {
    constexpr std::string_view operators[] = {
#define XTL_EXPR_OPERATOR(spelling, operation, precedence) spelling,
#include "../compiler/expr_operators.inc"
#undef XTL_EXPR_OPERATOR
    };
    LexerGenerator generator;
    for (std::size_t i = 0; i < std::size(operators); ++i)
        generator.add_rule(LexerRule::literal(operators[i], i));
    return generator.build();
}

bool regular_are(std::string_view pattern) {
    // Positive ASCII classes, literals, greedy quantifiers and alternation
    // share both syntax and leftmost-longest ordering with Tcl's AREs.
    static const Lexer lexer = make_lexer({
        {R"([A-Za-z0-9_ ,:!/=%&@#;\-]+)", 0},
        {R"(\[([A-Za-z0-9_](\-[A-Za-z0-9_])?)+\])", 0},
        {R"([\|\*\+\?])", 0},
    });
    std::size_t offset = 0;
    while (offset < pattern.size())
        if (lexer.next(pattern, offset).status != LexStatus::Token) return false;
    return true;
}
} // namespace

extern "C" int Xtl_LrVariableName(const char *text, size_t length, size_t *matched) {
    try {
        static const Lexer lexer = make_lexer({{R"(([A-Za-z0-9_]|:::*)+)", 0}});
        std::size_t offset = 0;
        const auto token = lexer.next({text, length}, offset);
        *matched = token.status == LexStatus::Token ? token.length : 0;
        return 0;
    } catch (const std::exception&) {
        return -1;
    }
}

extern "C" int Xtl_LrCloseBrace(const char *text, size_t length, size_t *offset) {
    try {
        static const Lexer lexer = make_lexer({
            LexerRule::literal("{", OpenBrace),
            LexerRule::literal("}", CloseBrace),
            {R"(\\.|[^{}\\]+|\\)", BraceText},
        });
        std::size_t depth = 1;
        std::size_t cursor = 0;
        while (cursor < length) {
            const auto token = lexer.next({text, length}, cursor);
            if (token.status != LexStatus::Token) continue;
            if (token.token == OpenBrace) ++depth;
            else if (token.token == CloseBrace && --depth == 0) {
                *offset = token.offset;
                return 1;
            }
        }
        return 0;
    } catch (const std::exception&) {
        return -1;
    }
}

extern "C" int Xtl_LrExprOperator(const char *text, size_t length, size_t *token, size_t *matched) {
    try {
        static const Lexer lexer = make_expr_lexer();
        std::size_t offset = 0;
        const auto next = lexer.next({text, length}, offset);
        if (next.status != LexStatus::Token) return 0;
        *token = next.token;
        *matched = next.length;
        return 1;
    } catch (const std::exception&) {
        return -1;
    }
}

struct Xtl_LrRegex {
    DFA dfa;
    std::size_t remainingSteps;
};

extern "C" Xtl_LrRegex *Xtl_LrRegexCompile(const char *pattern, size_t length,
                                          const char *subject, size_t subjectLength) {
    constexpr std::size_t maxPatternLength = 256;
    constexpr std::size_t maxStates = 128;
    constexpr std::size_t baseSteps = 4096;
    constexpr auto maxSubjectBudget = (std::numeric_limits<std::size_t>::max() - baseSteps) / 2;
    const std::string_view source(pattern, length);
    try {
        if (length > maxPatternLength || !regular_are(source)) return nullptr;
        auto dfa = determinize_bounded(compile_regex(source), maxStates);
        if (!validate_utf8({subject, subjectLength})) return nullptr;
        return new Xtl_LrRegex{std::move(dfa), std::min(subjectLength, maxSubjectBudget) * 2 + baseSteps};
    } catch (const std::exception&) {
        // Includes syntax rejected by Thompson construction and DFA budget
        // exhaustion. Let the general backend diagnose or match the pattern.
        return nullptr;
    }
}

extern "C" int Xtl_LrRegexFind(Xtl_LrRegex *regex, const char *subject, size_t length,
                              size_t start, size_t bounds[2]) {
    const auto& dfa = regex->dfa;
    const auto& states = dfa.states();
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject);
    for (std::size_t begin = start; begin <= length; ++begin) {
        if (begin < length && (bytes[begin] & 0xc0) == 0x80) continue;
        auto state = dfa.start();
        auto end = states[state].acceptance ? begin : std::string_view::npos;
        for (auto cursor = begin; cursor < length; ++cursor) {
            // Restarting at successive offsets can rescan a long rejected
            // prefix; cap that work across the entire regexp/regsub call.
            if (!regex->remainingSteps) return XTL_LR_REGEX_FALLBACK;
            --regex->remainingSteps;
            state = states[state].transitions[bytes[cursor]];
            if (state == no_state) break;
            if (states[state].acceptance) end = cursor + 1;
        }
        if (end != std::string_view::npos) {
            bounds[0] = begin;
            bounds[1] = end;
            return XTL_LR_REGEX_MATCH;
        }
    }
    return XTL_LR_REGEX_NOMATCH;
}

extern "C" void Xtl_LrRegexFree(Xtl_LrRegex *regex) {
    delete regex;
}
