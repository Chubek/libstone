#include <smtlib2/ast.hpp>
#include <smtlib2/session.hpp>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace smtlib2;
using T = TokenKind;
using K = CommandKind;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Action>
Span rejects(Action action, ErrorCategory category, std::string_view source) {
    try {
        action();
    } catch (const Error& error) {
        if (error.category() != category)
            throw std::runtime_error("wrong error category for: " + std::string(source));
        return error.span();
    }
    throw std::runtime_error("accepted invalid input: " + std::string(source));
}

void position(Position actual, std::size_t offset, std::size_t line, std::size_t column) {
    require(actual.offset == offset && actual.line == line && actual.column == column, "unexpected source position");
}

std::string_view slice(std::string_view source, Span span) {
    require(span.begin.offset <= span.end.offset && span.end.offset <= source.size(), "invalid byte range");
    return source.substr(span.begin.offset, span.end.offset - span.begin.offset);
}

// SMT-LIB 2.6, sections 3.1 and 3.2 (2024-09-20 revision).
void lexicon() {
    const struct { const char* text; T kind; } examples[] = {
        {"(", T::lparen}, {")", T::rparen}, {"0", T::numeral},
        {"987654321098765432109876543210987654321", T::numeral},
        {"0.0", T::decimal}, {"123.00042", T::decimal}, {"7.000", T::decimal},
        {"#b01", T::binary}, {"#x0aF", T::hexadecimal},
        {"~!@$%^&*_-+=<>.?/Az9", T::atom}, {"-32", T::atom}, {".8", T::atom},
        {"let1", T::atom}, {"ASSERT", T::atom},
        {":date", T::keyword}, {":my-attr2", T::keyword}, {"||", T::quoted_symbol},
        {"|assert|", T::quoted_symbol}, {"|x ; (\" )\r\n\t y|", T::quoted_symbol},
        {"|\xc3\xa9|", T::quoted_symbol}, {"|\xe9|", T::quoted_symbol},
        {"\"\"", T::string_literal}, {"\"\"\"\"", T::string_literal},
        {"\"\xc3\xa9\"", T::string_literal}, {"\"\xe9\"", T::string_literal},
        {R"("x""y\z")", T::string_literal},
        {"BINARY", T::reserved}, {"DECIMAL", T::reserved}, {"HEXADECIMAL", T::reserved},
        {"NUMERAL", T::reserved}, {"STRING", T::reserved}, {"_", T::reserved},
        {"!", T::reserved}, {"as", T::reserved}, {"let", T::reserved},
        {"exists", T::reserved}, {"forall", T::reserved}, {"match", T::reserved}, {"par", T::reserved}
    };
    for (const auto& example : examples) {
        const auto tokens = lex(example.text);
        require(tokens.size() == 1 && tokens[0].kind == example.kind && tokens[0].text == example.text,
                "unexpected token classification or spelling");
        position(tokens[0].span.begin, 0, 1, 1);
        require(slice(example.text, tokens[0].span) == example.text, "token did not cover its entire spelling");
    }

    for (const auto* text : {"00", "012.3", "1.", "1.2.3", "12x", "#b", "#x", "#b102", "#xABg", "#X1",
                             ":", ":1st", ":let", ":assert", "a:b", "foo\\bar",
                              "\"abc", "\"\"\"", "|abc", "|abc\\def|", "\v", "\"\x7f\"", "|\x7f|", "\xc3\xa9"}) {
        rejects([&] { lex(text); }, ErrorCategory::lexical, text);
    }
    const std::string nul{"\"x\0y\"", 5};
    auto bad = rejects([&] { lex(nul); }, ErrorCategory::lexical, nul);
    position(bad.begin, 2, 1, 3);
    position(bad.end, 3, 1, 4);
    require(lex(" \t;\")|comment without final newline").empty(), "comment leaked tokens");

    constexpr std::string_view adjacent = R"((meta"x"|not bare|tail))";
    const auto compact = lex(adjacent);
    require(compact.size() == 6 && compact[1].kind == T::atom
                && compact[2].kind == T::string_literal && compact[3].kind == T::quoted_symbol
                && compact[4].kind == T::atom, "delimiters did not terminate bare tokens");
    for (const auto& token : compact)
        require(slice(adjacent, token.span) == token.text, "wrong adjacent token span");
    require(print(parse(adjacent).front()) == R"((meta "x" |not bare| tail))",
            "adjacent tokens did not print with separating spaces");

    constexpr std::string_view international = ";\xe9\r\n(\"\xc3\xa9\" |\xe9|)";
    const auto tokens = lex(international);
    require(tokens.size() == 4, "unexpected token count for international text");
    position(tokens[1].span.begin, 5, 2, 2);
    position(tokens[1].span.end, 9, 2, 6);
    position(tokens[2].span.begin, 10, 2, 7);
    position(tokens[2].span.end, 13, 2, 10);
    require(print(parse(international).front()) == "(\"\xc3\xa9\" |\xe9|)",
            "international text was not preserved byte for byte");
}

void encoding_and_boundaries() {
    Limits strict;
    strict.text_encoding = TextEncoding::utf8;
    const std::string valid = ";\xc2\x80\xe0\xa0\x80\xf4\x8f\xbf\xbf\r\n"
                              "(\"\xed\x9f\xbf\xf0\x90\x80\x80\" |\xc3\xa9|)";
    const auto tokens = lex(valid, strict);
    require(tokens.size() == 4 && print(parse(valid, strict).front()) ==
            "(\"\xed\x9f\xbf\xf0\x90\x80\x80\" |\xc3\xa9|)", "valid UTF-8 changed");
    require(tokens[1].span.end.column - tokens[1].span.begin.column == 9,
            "UTF-8 columns must count bytes");
    const std::string invalid[] = {
        "\x80", "\xc0\x80", "\xc1\xbf", "\xc2", "\xe0\x9f\xbf", "\xed\xa0\x80",
        "\xf0\x8f\xbf\xbf", "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xe2\x28\xa1",
        "\xf0\x90\x80", "\xff"
    };
    for (const auto& bytes : invalid) {
        for (const auto& delimiters : {std::pair<std::string, std::string>{"\"", "\""},
                                       {"|", "|"}, {";", "\n"}}) {
            const auto source = delimiters.first + bytes + delimiters.second;
            const auto span = rejects([&] { lex(source, strict); }, ErrorCategory::lexical, source);
            position(span.begin, 1, 1, 2);
            position(span.end, 2, 1, 3);
            require(!lex(source).empty() || delimiters.first == ";", "default must preserve bytes");
        }
    }
    const std::string long_numeral(4096, '9');
    require(lex(long_numeral, {4096, 1, 0, TextEncoding::utf8})[0].kind == T::numeral,
            "long numeral should not be converted to host integer");
    rejects([&] { lex(long_numeral, {4095, 1, 0, TextEncoding::utf8}); },
            ErrorCategory::resource_limit, long_numeral);
    require(lex(";\xc3\xa9", {3, 0, 0, TextEncoding::utf8}).empty(), "comments consume no tokens");
    rejects([&] { lex("\"\xc3\xa9\"", {3, 1, 0, TextEncoding::utf8}); },
            ErrorCategory::resource_limit, "UTF-8 byte budget");
    for (const auto category : {ErrorCategory::semantic, ErrorCategory::unsupported}) {
        const Error error({}, "phase error", category);
        require(error.category() == category, "diagnostic category lost");
    }
}

void concrete_spans_and_limits() {
    constexpr std::string_view source = ";head\r\n (x\r(y)\n \"a\r\nb\") ;end";
    const auto tokens = lex(source);
    require(tokens.size() == 7, "unexpected token count");
    for (const auto& token : tokens)
        require(slice(source, token.span) == token.text, "token range did not match spelling");
    position(tokens.front().span.begin, 8, 2, 2);
    position(tokens[2].span.begin, 11, 3, 1);
    position(tokens[5].span.begin, 16, 4, 2);
    position(tokens[5].span.end, 22, 5, 3);

    const auto roots = parse(source);
    require(roots.size() == 1 && roots[0].children.size() == 3, "wrong S-expression shape");
    require(slice(source, roots[0].span) == "(x\r(y)\n \"a\r\nb\")", "list range did not include both parentheses");
    require(slice(source, roots[0].children[1].span) == "(y)", "wrong nested list range");
    require(print(roots[0]) == "(x (y) \"a\r\nb\")", "concrete printer altered a token");
    position(roots[0].span.end, 23, 5, 4);

    require(parse("(())", {4, 4, 2}).size() == 1, "exact resource limits should pass");
    require(parse("x", {1, 1, 0}).size() == 1, "depth must count lists, not atoms");
    require(parse("", {0, 0, 0}).empty(), "zero budget should accept empty input");
    rejects([] { parse("(())", {3, 4, 2}); }, ErrorCategory::resource_limit, "(())");
    auto bad = rejects([] { parse("(())", {4, 3, 2}); }, ErrorCategory::resource_limit, "(())");
    position(bad.begin, 3, 1, 4);
    position(bad.end, 3, 1, 4);
    bad = rejects([] { parse("(())", {4, 4, 1}); }, ErrorCategory::resource_limit, "(())");
    position(bad.begin, 1, 1, 2);
    position(bad.end, 2, 1, 3);
    bad = rejects([] { parse("\r\n())"); }, ErrorCategory::syntax, "\\r\\n())");
    position(bad.begin, 4, 2, 3);
    position(bad.end, 5, 2, 4);
    bad = rejects([] { parse("(\r\n (x"); }, ErrorCategory::syntax, "(\\r\\n (x");
    position(bad.begin, 4, 2, 2);
    position(bad.end, 5, 2, 3);

    const Limits defaults;
    const auto opening = std::string(defaults.max_depth, '(');
    const auto closing = std::string(defaults.max_depth, ')');
    const auto deep = opening + "x" + closing;
    require(print(parse(deep).front()) == deep, "round trip failed at maximum list depth");
    bad = rejects([&] { parse("(" + deep + ")"); }, ErrorCategory::resource_limit, "deep nesting");
    require(bad.begin.offset == defaults.max_depth, "depth failure at wrong opening parenthesis");

    std::string nested_term = "(assert ";
    for (std::size_t i = 1; i < defaults.max_depth; ++i) nested_term += "(f ";
    nested_term += 'x';
    nested_term += closing;
    auto script = parse_script(nested_term);
    require(script.commands.front().arena.terms.size() == defaults.max_depth && print(script) == nested_term,
            "typed arena did not round-trip a term at the default depth limit");
}

void recovery() {
    const std::string source = "ok\r\n) 00 (a #b2 b) ) tail (x (y";
    const auto parsed = parse_recover(source);
    require(parsed.diagnostics.size() == 6, "wrong recovery diagnostic count");
    const ErrorCategory categories[] = {ErrorCategory::syntax, ErrorCategory::lexical,
        ErrorCategory::lexical, ErrorCategory::syntax, ErrorCategory::syntax, ErrorCategory::syntax};
    const char* spans[] = {")", "00", "#b2", ")", "(", "("};
    for (std::size_t i = 0; i < parsed.diagnostics.size(); ++i) {
        require(parsed.diagnostics[i].category() == categories[i], "wrong recovery category");
        require(slice(source, parsed.diagnostics[i].span()) == spans[i], "wrong recovery byte span");
    }
    position(parsed.diagnostics[0].span().begin, 4, 2, 1);
    require(parsed.roots.size() == 7 && print(parsed.roots[0]) == "ok"
                && parsed.roots[1].failed && parsed.roots[2].failed
                && !parsed.roots[3].failed && parsed.roots[3].children[1].failed
                && parsed.roots[4].failed && print(parsed.roots[5]) == "tail"
                && parsed.roots[6].failed && parsed.roots[6].children[1].failed,
            "recovery lost prefix, suffix, or failed markers");
    // Fail-fast lexes the whole input before parsing, and must remain unchanged.
    const auto strict_error = rejects([&] { parse(source); }, ErrorCategory::lexical, source);
    require(slice(source, strict_error) == "00", "default fail-fast changed");

    const auto delimited = parse_recover("x |bad\\(ignore)| y \"bad\x7f(ignored)\" z");
    require(delimited.diagnostics.size() == 2 && delimited.roots.size() == 5
                && delimited.roots[1].failed && delimited.roots[3].failed
                && print(delimited.roots[4]) == "z", "delimited recovery lost framing");
    Limits utf8; utf8.text_encoding = TextEncoding::utf8;
    const auto comments = parse_recover(";\xff ignored ( )\r\nvalid", utf8);
    require(comments.diagnostics.size() == 1 && comments.roots.size() == 1
                && print(comments.roots[0]) == "valid", "comment recovery lost framing");
    position(comments.diagnostics[0].span().begin, 1, 1, 2);
    const auto unterminated = parse_recover("a (b \"unterminated");
    require(unterminated.diagnostics.size() == 2 && unterminated.roots.size() == 2
                && unterminated.roots[1].failed && unterminated.roots[1].children.back().failed,
            "unterminated token recovery failed");
    const auto right_after_bad_bare = parse_recover(R"smt(00"(a)" |b|)smt");
    require(right_after_bad_bare.diagnostics.size() == 1 && right_after_bad_bare.roots.size() == 3
                && right_after_bad_bare.roots[0].failed && print(right_after_bad_bare.roots[1]) == "\"(a)\""
                && print(right_after_bad_bare.roots[2]) == "|b|", "recovery swallowed adjacent delimiters");
    auto invalid_command = parse_recover("(check-sat").roots.front();
    rejects([&] { make_command(invalid_command); }, ErrorCategory::syntax, "incomplete command");
    rejects([&] { print(invalid_command); }, ErrorCategory::syntax, "incomplete command");
    auto invalid_attribute = parse_recover("(set-info :meta (00))").roots.front();
    const auto failed_span = rejects([&] { make_command(invalid_attribute); }, ErrorCategory::syntax, "failed attribute");
    require(slice("(set-info :meta (00))", failed_span) == "00", "typed parser missed the recovered token");
    rejects([&] { print(invalid_attribute); }, ErrorCategory::syntax, "failed descendant");
    const auto limited = parse_recover("a (b c)", {100, 3, 10});
    require(limited.diagnostics.size() == 1
                && limited.diagnostics[0].category() == ErrorCategory::resource_limit
                && limited.roots.size() == 2 && limited.roots[1].failed,
            "token limit recovery failed");
    const auto depth = parse_recover("a ((x)) 00", {100, 100, 1});
    require(depth.diagnostics.size() == 1 && depth.diagnostics[0].category() == ErrorCategory::resource_limit
                && depth.roots.size() == 2 && depth.roots[1].failed
                && depth.roots[1].children[0].failed, "depth limit recovery failed");
    const auto bytes = parse_recover("a", {0, 100, 100});
    require(bytes.roots.empty() && bytes.diagnostics.size() == 1
                && bytes.diagnostics[0].category() == ErrorCategory::resource_limit,
            "byte limit recovery failed");
    require(parse_recover("", {0, 0, 0}).diagnostics.empty(), "empty recovery exceeded limit");
}

// Independent examples for all scripting commands, exercising typed syntax
// without assuming name resolution, supported theories, or execution order.
void scripts_and_typed_nodes() {
    const struct { const char* text; K kind; } examples[] = {
        {"(set-logic ALL)", K::set_logic},
        {"(set-info :smt-lib-version 2.6)", K::set_info},
        {R"((set-info :source (meta :tag () (_ f 2) (as f Int) (assert p) "a""b")))", K::set_info},
        {"(set-option :produce-models true)", K::set_option},
        {"(declare-sort S 1)", K::declare_sort},
        {"(define-sort A (U) (Array U (_ BitVec 16)))", K::define_sort},
        {"(declare-const |assert| (A Int))", K::declare_const},
        {"(declare-fun g (Int Int) Int)", K::declare_fun},
        {"(declare-datatype T ((nil) (box (contents Int))))", K::declare_datatype},
        {"(declare-datatypes ((L 1) (D 0)) ((par (X) ((empty) (cons (head X) (tail (L X))))) ((d))))", K::declare_datatypes},
        {"(define-fun f ((x Int)) Int x)", K::define_fun},
        {"(define-fun-rec r ((x Int)) Int (r x))", K::define_fun_rec},
        {"(define-funs-rec ((even ((x Int)) Bool) (odd ((x Int)) Bool)) ((odd x) (even x)))", K::define_funs_rec},
        {"(assert (! (let ((x 1) (y x)) (forall ((z Int)) (exists ((w Int)) (p x y z w)))) :flag :named p1))", K::assert_},
        {"(assert (match t ((nil 0) ((box x) x))))", K::assert_},
        {"(assert ((as (_ f 1 |i x|) (Array Int Int)) #b1 #xAf 1.01))", K::assert_},
        {"(check-sat)", K::check_sat},
        {"(check-sat-assuming (x (not |assert|)))", K::check_sat_assuming},
        {"(check-sat-assuming ())", K::check_sat_assuming},
        {R"((echo "one ""quote"""))", K::echo},
        {"(get-assertions)", K::get_assertions}, {"(get-assignment)", K::get_assignment},
        {"(get-info :name)", K::get_info}, {"(get-model)", K::get_model},
        {"(get-option :print-success)", K::get_option}, {"(get-proof)", K::get_proof},
        {"(get-unsat-assumptions)", K::get_unsat_assumptions}, {"(get-unsat-core)", K::get_unsat_core},
        {"(get-value (x (as nil (L Int))))", K::get_value},
        {"(push 2)", K::push}, {"(pop 2)", K::pop},
        {"(reset-assertions)", K::reset_assertions}, {"(reset)", K::reset}, {"(exit)", K::exit}
    };
    std::string source, expected;
    for (const auto& example : examples) {
        source += "\t; ignored comment\r\n  ";
        source += example.text;
        source += '\r';
        if (!expected.empty()) expected += '\n';
        expected += example.text;
    }
    const auto script = parse_script(source);
    const auto again = parse_script(print(script));
    const auto strict = parse_script(print(script), {}, SyntaxMode::smtlib26);
    require(script.commands.size() == sizeof(examples) / sizeof(*examples), "wrong command count");
    require(print(again) == expected && print(script) == expected && print(strict) == expected,
            "script did not round-trip");
    for (std::size_t i = 0; i < script.commands.size(); ++i) {
        const auto& command = script.commands[i];
        require(command.kind == examples[i].kind && again.commands[i].kind == command.kind, "wrong command variant");
        require(command.syntax.children[0].kind == T::reserved, "command token not reserved");
        require(slice(source, command.syntax.span) == examples[i].text, "wrong command span");
    }

    const auto& info = std::get<AttributeSyntax>(script.commands[2].value);
    require(info.value && info.value->children[1].kind == T::keyword
                && info.value->children[2].children.empty()
                && info.value->children[3].children[0].kind == T::reserved
                && info.value->children[5].children[0].kind == T::reserved,
            "nested attribute lost an empty list, keyword, or reserved word");
    require(slice(source, info.span) == R"(:source (meta :tag () (_ f 2) (as f Int) (assert p) "a""b"))",
            "wrong valued attribute span");

    const auto& command = script.commands[13];
    const auto& arena = command.arena;
    const auto& annotation = std::get<AnnotationSyntax>(arena[std::get<TermSyntaxId>(command.value)].value);
    require(annotation.attributes.size() == 2 && !annotation.attributes[0].value
                && slice(source, annotation.attributes[0].span) == ":flag"
                && slice(source, annotation.attributes[1].value->span) == "p1",
            "flag attribute swallowed the next attribute");
    const auto& let = std::get<LetSyntax>(arena[annotation.term].value);
    require(let.bindings.size() == 2 && slice(source, let.bindings[1].span) == "(y x)", "wrong let binding");
    const auto& forall = std::get<QuantifierSyntax>(arena[let.body].value);
    const auto& exists = std::get<QuantifierSyntax>(arena[forall.body].value);
    require(forall.kind == QuantifierSyntax::Kind::forall && exists.kind == QuantifierSyntax::Kind::exists
                && slice(source, arena[exists.variables[0].sort].span) == "Int",
            "wrong quantifier or sorted variable");

    const auto& match_command = script.commands[14];
    const auto& match = std::get<MatchSyntax>(match_command.arena[std::get<TermSyntaxId>(match_command.value)].value);
    require(match.cases.size() == 2 && match.cases[0].pattern.variables.empty()
                && match.cases[1].pattern.variables[0].name() == "x", "wrong match pattern");
    const auto& app_command = script.commands[15];
    const auto& app = std::get<ApplicationSyntax>(app_command.arena[std::get<TermSyntaxId>(app_command.value)].value);
    require(app.function.sort && app.arguments.size() == 3
                && std::get<NumeralSyntax>(app.function.identifier.indices[0]).spelling == "1"
                && std::get<SymbolSyntax>(app.function.identifier.indices[1]).name() == "i x"
                && std::get<ConstantSyntax>(app_command.arena[app.arguments[1]].value).kind == T::hexadecimal,
            "wrong indexed identifier, qualification, or constant");
    const auto& assumptions = std::get<std::vector<TermSyntaxId>>(script.commands[17].value);
    require(assumptions.size() == 2
                && std::get<QualifiedIdentifierSyntax>(script.commands[17].arena[assumptions[0]].value)
                       .identifier.symbol.name() == "x"
                && std::holds_alternative<ApplicationSyntax>(
                       script.commands[17].arena[assumptions[1]].value),
            "assumptions are not typed term nodes");
    // Arbitrary Boolean terms are valid assumptions, not only literals.
    const auto complex = parse_script("(check-sat-assuming ((or p q) (=> (not p) q) (ite p q p)))");
    require(std::get<std::vector<TermSyntaxId>>(complex.commands[0].value).size() == 3,
            "compound assumptions were rejected");

    auto sort = make_sort(parse("((_ F 3) (_ BitVec 8) |let|)").front());
    const auto sort_copy = sort;
    const auto& node = sort_copy.arena[sort_copy.root];
    require(print(sort_copy) == "((_ F 3) (_ BitVec 8) |let|)" && node.arguments.size() == 2
                && sort_copy.arena[node.arguments[1]].identifier.symbol.name() == "let",
            "standalone sort did not retain its child IDs after copy");
    const auto term = make_term(parse("(as x (_ BitVec 8))").front());
    const auto& qualified = std::get<QualifiedIdentifierSyntax>(term.arena[term.root].value);
    require(qualified.sort && print(term) == "(as x (_ BitVec 8))", "standalone qualified term did not round-trip");
}

void rejects_bad_grammar() {
    for (const auto* text : {
             "bare", "()", "(|assert| true)", "(unknown)", "(check-sat arg)", "(assert :key)",
             "(assert ())", "(assert (forall () true))", "(assert (let ((x)) x))",
             "(assert (! a named))", "(assert (! a :key let))", "(assert (_ f))",
             "(assert (_ f 1.5))", "(assert (match t ()))", "(assert (match t (((box) 0))))",
             "(declare-const 1 Int)", "(declare-const assert Bool)", "(declare-const x (Int))",
             "(declare-datatype T ())", "(declare-datatypes () ())", "(define-funs-rec () ())",
             "(declare-datatypes ((T 0) (U 0)) (((a))))", "(declare-datatypes ((T 0)) (((a)) ((b))))",
             "(define-funs-rec ((f () Bool) (g () Bool)) (true))", "(define-funs-rec ((f () Bool)) (true false))",
             "(get-value ())", "(echo x)", "(check-sat-assuming (()))",
             "(set-info :x :y)", "(set-info :x assert)", "(push x)", "(assert (as a))", "(assert reset)"}) {
        rejects([&] { parse_script(text); }, ErrorCategory::syntax, text);
    }
    constexpr std::string_view text = ";comment\r\n (assert (! x :tag forall))";
    auto bad = rejects([&] { parse_script(text); }, ErrorCategory::syntax, text);
    require(slice(text, bad) == "forall", "typed diagnostic did not point to the offending token");
    position(bad.begin, 29, 2, 20);
    position(bad.end, 35, 2, 26);

    constexpr std::string_view mismatch = "(define-funs-rec ((f () Bool)) (true false))";
    bad = rejects([&] { parse_script(mismatch); }, ErrorCategory::syntax, mismatch);
    require(slice(mismatch, bad) == "(true false)", "mismatched recursive group diagnostic missed the body list");
}

// The typed surface records zero-argument applications, an empty let binding
// list, zero-attribute annotations, and bare push/pop. These are deliberate
// extensions: SMT-LIB 2.6 requires one argument, one binding, one attribute and
// one numeral respectively. See CONFORMANCE.md.
void degenerate_core_and_command_forms() {
    const char* const accepted[] = {
        "(assert (and))", "(assert (or))", "(assert (xor))", "(assert (distinct))",
        "(assert (and p))", "(assert (or p))", "(assert (xor p))", "(assert (distinct p))",
        "(assert (let () true))", "(assert (! true))",
        "(push)", "(pop)", "(push 0)", "(pop 0)",
        "(set-info :status sat)", "(set-option :print-success true)",
        "(get-info :status)", "(get-option :print-success)"
    };
    for (const auto* text : accepted) {
        const auto script = parse_script(text);
        require(script.commands.size() == 1 && print(script) == text,
                "degenerate form did not round-trip");
        require(parse_script(print(script)).commands.size() == 1, "degenerate form did not reparse");
    }

    const auto nullary = parse_script("(assert (and))");
    const auto& nullary_node =
        nullary.commands[0].arena[std::get<TermSyntaxId>(nullary.commands[0].value)];
    const auto& application = std::get<ApplicationSyntax>(nullary_node.value);
    require(application.arguments.empty()
                && application.function.identifier.symbol.name() == "and",
            "nullary and is not a zero-argument application");
    const auto unary = parse_script("(assert (distinct p))");
    const auto& unary_node =
        unary.commands[0].arena[std::get<TermSyntaxId>(unary.commands[0].value)];
    require(std::get<ApplicationSyntax>(unary_node.value).arguments.size() == 1,
            "unary distinct lost its operand");

    const auto empty_let = parse_script("(assert (let () true))");
    const auto& let_node =
        empty_let.commands[0].arena[std::get<TermSyntaxId>(empty_let.commands[0].value)];
    const auto& let = std::get<LetSyntax>(let_node.value);
    require(let.bindings.empty()
                && std::get<QualifiedIdentifierSyntax>(empty_let.commands[0].arena[let.body].value)
                       .identifier.symbol.name() == "true",
            "empty let did not retain its body");

    const auto bare_annotation = parse_script("(assert (! true))");
    const auto& annotation_node =
        bare_annotation.commands[0].arena[std::get<TermSyntaxId>(bare_annotation.commands[0].value)];
    require(std::get<AnnotationSyntax>(annotation_node.value).attributes.empty(),
            "zero-attribute annotation was not recorded");

    // The synthesized numeral defaults to 1 and points at the whole command,
    // because Session reads std::get<NumeralSyntax> and uses its span.
    for (const auto* text : {"(push)", "(pop)"}) {
        const auto script = parse_script(text);
        const auto& numeral = std::get<NumeralSyntax>(script.commands[0].value);
        require(numeral.spelling == "1" && slice(text, numeral.span) == text,
                "omitted push/pop numeral was not synthesized with a command span");
    }
    require(std::get<NumeralSyntax>(parse_script("(push 0)").commands[0].value).spelling == "0"
                && std::get<NumeralSyntax>(parse_script("(pop 0)").commands[0].value).spelling == "0",
            "explicit zero must not be replaced by the default");

    for (const auto* text : {"(assert ())", "(assert (forall () true))",
                             "(push -1)", "(pop -1)", "(push x)", "(pop x)",
                             "(push 1 2)", "(pop 1 2)"}) {
        rejects([&] { parse_script(text); }, ErrorCategory::syntax, text);
    }

    // The default numeral reaches Session's scope stack.
    {
        Session session;
        session.execute("(set-logic QF_UF) (declare-const p Bool) (push) "
                        "(assert (not p)) (pop) (check-sat)");
    }
    {
        Session session;
        session.execute("(set-logic QF_UF) (push 1) (pop) (push 0) (pop 0)");
    }
    for (const auto* text : {"(push -1)", "(push x)", "(push 1 2)"}) {
        rejects([&] { Session session; session.execute(text); }, ErrorCategory::syntax, text);
    }
}

void standard_script_grammar() {
    constexpr auto strict = SyntaxMode::smtlib26;
    for (const auto* text : {"(set-info :source)", "(set-info :status)", "(set-option :custom)",
                             "(set-option :custom (foo :flag))", "(set-option :print-success false)",
                             "(set-option :random-seed 123456789012345678901234567890)",
                             "(set-option :regular-output-channel \"stdout\")",
                             "(check-sat-assuming (p |p q| (not |assert|)))", "(check-sat-assuming ())",
                             "(push 0)", "(pop 0)", "(assert (f x))", "(assert f)", "(assert (and p))",
                             "(assert (! x :flag))", "(assert (let ((x true)) x))"}) {
        const auto script = parse_script(text, {}, strict);
        require(script.commands.size() == 1 && print(script) == text, "standard form did not round-trip");
    }

    for (const auto* text : {"(set-info :source)", "(set-option :custom)"}) {
        const auto script = parse_script(text);
        const auto& attribute = std::get<AttributeSyntax>(script.commands.front().value);
        require(!attribute.value && slice(text, attribute.span) == attribute.keyword,
                "valueless attribute lost its shape or source span");
    }

    for (const auto* text : {"(assert (and))", "(assert ((as f S)))", "(assert (let () x))",
                             "(assert (! x))", "(push)", "(pop)",
                             "(check-sat-assuming ((or x y)))", "(check-sat-assuming ((not (not p))))",
                             "(check-sat-assuming ((not)))", "(check-sat-assuming ((not x y)))",
                             "(check-sat-assuming (123))", "(check-sat-assuming ((_ f 1)))",
                             "(set-option :print-success)", "(set-option :print-success 1)",
                             "(set-option :produce-proofs |true|)", "(set-option :global-declarations ())",
                             "(set-option :regular-output-channel stdout)",
                             "(set-option :diagnostic-output-channel)", "(set-option :random-seed -1)",
                             "(set-option :reproducible-resource-limit 0.1)", "(set-option :verbosity)",
                             "(set-option :custom :not-an-attribute-value)"}) {
        rejects([&] { parse_script(text, {}, strict); }, ErrorCategory::syntax, text);
    }
    constexpr std::string_view bad_assumption = "(check-sat-assuming ((not (p x))))";
    const auto span = rejects([&] { parse_script(bad_assumption, {}, strict); }, ErrorCategory::syntax, bad_assumption);
    require(slice(bad_assumption, span) == "(p x)", "assumption diagnostic missed the invalid operand");
    rejects([&] { make_term(parse("(f)").front(), strict); }, ErrorCategory::syntax, "standalone nullary application");
    require(print(make_term(parse("(f x)").front(), strict)) == "(f x)", "standalone strict term did not round-trip");
    require(print(parse_script(R"((echo"x")(declare-const|assert| Bool))", {}, strict)) ==
            "(echo \"x\")\n(declare-const |assert| Bool)", "canonical script spacing lost adjacent tokens");
}
}

int main() {
    try {
        lexicon();
        encoding_and_boundaries();
        concrete_spans_and_limits();
        recovery();
        scripts_and_typed_nodes();
        rejects_bad_grammar();
        degenerate_core_and_command_forms();
        standard_script_grammar();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
