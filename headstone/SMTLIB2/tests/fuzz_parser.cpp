#include <smtlib2/ast.hpp>
#include <smtlib2/session.hpp>
#include <cstdint>
#include <cstdlib>
#include <exception>

// Optional libFuzzer entry point; no fuzzing runtime is needed by the library
// or regular test suite.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace smtlib2;
    constexpr Limits limits{4096, 4096, 128};
    if (size > limits.max_input_bytes) return 0;
    const std::string_view input(reinterpret_cast<const char*>(data), size);

    // Deterministic regression corpus for the degenerate forms now admitted by
    // the typed grammar: zero-argument Core applications, an empty let, an
    // annotation with no attributes, and command-level optional/required
    // arguments. Run once per process; every member must round-trip.
    static bool corpus_checked = false;
    if (!corpus_checked) {
        corpus_checked = true;
        static const char* const corpus[] = {
            "(assert (and))", "(assert (or))", "(assert (xor))", "(assert (distinct))",
            "(assert (and p))", "(assert (distinct p))", "(assert (let () p))",
            "(assert (! true))", "(push)", "(pop)", "(push 0)", "(pop 0)",
            "(set-info :status sat)", "(set-option :print-success true)"};
        for (const auto* text : corpus) {
            try {
                const auto script = parse_script(text, limits);
                if (script.commands.size() != 1 || print(script) != text) std::abort();
                const auto again = parse_script(print(script), limits);
                if (print(again) != text || again.commands.size() != 1) std::abort();
            } catch (const Error&) {
                std::abort();
            }
        }
    }

    // Exercise recovery even when the ordinary lexer rejects the input.
    for (const auto encoding : {TextEncoding::preserve_bytes, TextEncoding::utf8}) {
        auto recovery_limits = limits;
        recovery_limits.text_encoding = encoding;
        const auto first = parse_recover(input, recovery_limits);
        const auto second = parse_recover(input, recovery_limits);
        if (first.diagnostics.size() != second.diagnostics.size()
            || first.roots.size() != second.roots.size()) std::abort();
        std::size_t previous = 0;
        for (std::size_t i = 0; i < first.diagnostics.size(); ++i) {
            const auto& a = first.diagnostics[i];
            const auto& b = second.diagnostics[i];
            if (a.category() != b.category() || std::string_view(a.what()) != b.what()
                || a.span().begin.offset != b.span().begin.offset || a.span().end.offset != b.span().end.offset
                || a.span().begin.offset < previous || a.span().begin.offset > a.span().end.offset
                || a.span().end.offset > size) std::abort();
            previous = a.span().begin.offset;
        }
        const auto rendered_root = [](const SExpr& node) {
            try {
                return std::pair{print(node), std::optional<Span>{}};
            } catch (const Error& error) {
                if (error.category() != ErrorCategory::syntax) std::abort();
                return std::pair{std::string{}, std::optional<Span>{error.span()}};
            }
        };
        for (std::size_t i = 0; i < first.roots.size(); ++i) {
            const auto [a, a_error] = rendered_root(first.roots[i]);
            const auto [b, b_error] = rendered_root(second.roots[i]);
            if (first.roots[i].failed != second.roots[i].failed
                || a != b || bool(a_error) != bool(b_error)
                || (a_error && (a_error->begin.offset != b_error->begin.offset
                                || a_error->end.offset != b_error->end.offset))) std::abort();
        }
    }

    std::vector<Token> tokens;
    try {
        tokens = lex(input, limits);
    } catch (const Error&) {
        return 0;
    }
    auto strict = limits;
    strict.text_encoding = TextEncoding::utf8;
    try {
        const auto validated = lex(input, strict);
        if (validated.size() != tokens.size()) std::abort();
        for (std::size_t i = 0; i < tokens.size(); ++i)
            if (validated[i].kind != tokens[i].kind || validated[i].text != tokens[i].text
                || validated[i].span.begin.offset != tokens[i].span.begin.offset
                || validated[i].span.end.offset != tokens[i].span.end.offset) std::abort();
    } catch (const Error& error) {
        if (error.category() != ErrorCategory::lexical) std::abort();
    }
    std::size_t previous_end = 0;
    for (const auto& token : tokens) {
        const auto begin = token.span.begin.offset, end = token.span.end.offset;
        if (begin < previous_end || end <= begin || end > size || input.substr(begin, end - begin) != token.text)
            std::abort();
        previous_end = end;
    }

    std::vector<SExpr> roots;
    try {
        roots = parse(input, limits);
    } catch (const Error&) {
        return 0;
    }
    std::string canonical;
    for (const auto& root : roots) {
        if (!canonical.empty()) canonical += ' ';
        canonical += print(root);
    }
    // Reformatting may add bytes to punctuation-adjacent inputs.
    const Limits canonical_limits{canonical.size(), limits.max_tokens, limits.max_depth};
    const auto again = lex(canonical, canonical_limits);
    if (again.size() != tokens.size()) std::abort();
    for (std::size_t i = 0; i < again.size(); ++i)
        if (again[i].kind != tokens[i].kind || again[i].text != tokens[i].text) std::abort();

    ScriptSyntax script;
    try {
        script = make_script(std::move(roots));
    } catch (const Error&) {
        return 0;
    }
    const auto rendered = print(script);
    const auto reparsed = parse_script(rendered, canonical_limits);
    if (print(reparsed) != rendered || reparsed.commands.size() != script.commands.size()) std::abort();
    for (std::size_t i = 0; i < reparsed.commands.size(); ++i)
        if (reparsed.commands[i].kind != script.commands[i].kind) std::abort();

    std::optional<ScriptSyntax> standard_script;
    try {
        standard_script = parse_script(input, limits, SyntaxMode::smtlib26);
    } catch (const Error& error) {
        if (error.category() != ErrorCategory::syntax) std::abort();
    }
    if (standard_script) {
        const auto standard_rendered = print(*standard_script);
        const auto standard_reparse = parse_script(standard_rendered, canonical_limits, SyntaxMode::smtlib26);
        if (standard_rendered != rendered || print(standard_reparse) != standard_rendered) std::abort();
    }

    // Execute the same input in a deliberately tiny session. The fuzzer is
    // looking for crashes, silent acceptance of unsupported input, unbounded
    // work, and replayed commands that disagree with their first execution.
    const SatLimits fuzz_sat{256, 4096, 20000, 32};
    std::vector<Response> first;
    try {
        Session session(8, fuzz_sat);
        first = session.execute(input, limits);
    } catch (const std::exception&) {
        return 0;
    }
    try {
        Session replay(8, fuzz_sat);
        const auto second = replay.execute(input, limits);
        if (second.size() != first.size()) std::abort();
        for (std::size_t i = 0; i < second.size(); ++i)
            if (second[i].text != first[i].text) std::abort();
    } catch (const std::exception&) {
        std::abort();
    }
    return 0;
}
