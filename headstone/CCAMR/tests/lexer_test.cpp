// Standalone lexer and source-model tests for headstone/CCAMR.
// Build: g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror
//            tests/lexer_test.cpp -o /tmp/lexer_test && /tmp/lexer_test
#include <ccamr/lexer.hpp>
#include <ccamr/source.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace ccamr;

static int failures = 0;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

#define CHECK_EQ(a, b)                                                                   \
    do {                                                                                 \
        const auto va = (a);                                                             \
        const auto vb = (b);                                                             \
        if (!(va == vb)) {                                                               \
            std::fprintf(stderr, "CHECK_EQ failed %s:%d: %s != %s\n", __FILE__, __LINE__, \
                         #a, #b);                                                        \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

static std::vector<Token> lex_ok(std::string_view source, Limits limits = {}) {
    try {
        return lex(source, limits);
    } catch (const Error& error) {
        std::fprintf(stderr, "unexpected Error at %zu:%zu: %s\n", error.where().begin.line,
                     error.where().begin.column, error.what());
        ++failures;
        return std::vector<Token>{Token{TokenKind::end, std::string(), Span{}}};
    }
}

static void expect_error(std::string_view source, ErrorCategory category, std::size_t line,
                         std::size_t column, Limits limits = {}) {
    try {
        (void)lex(source, limits);
        std::fprintf(stderr, "expected Error for %.*s but lexing succeeded\n",
                     static_cast<int>(source.size()), source.data());
        ++failures;
    } catch (const Error& error) {
        if (error.category() != category) {
            std::fprintf(stderr, "wrong category for %.*s: got %s\n",
                         static_cast<int>(source.size()), source.data(), to_string(error.category()));
            ++failures;
        }
        if (error.where().begin.line != line || error.where().begin.column != column) {
            std::fprintf(stderr, "wrong span for %.*s: got %zu:%zu want %zu:%zu\n",
                         static_cast<int>(source.size()), source.data(), error.where().begin.line,
                         error.where().begin.column, line, column);
            ++failures;
        }
    }
}

static std::vector<TokenKind> kinds(std::string_view source) {
    std::vector<TokenKind> out;
    for (const Token& token : lex_ok(source)) out.push_back(token.kind);
    return out;
}

static std::string string_value(std::string_view source) {
    const std::vector<Token> tokens = lex_ok(source);
    if (tokens.size() != 2 || tokens[0].kind != TokenKind::string) {
        std::fprintf(stderr, "expected exactly one string token for %.*s\n",
                     static_cast<int>(source.size()), source.data());
        ++failures;
        return std::string();
    }
    return tokens[0].text;
}

static void test_operators() {
    struct Case { const char* source; TokenKind kind; };
    static const Case cases[] = {
        {"+", TokenKind::plus},       {"-", TokenKind::minus},    {"*", TokenKind::star},
        {"/", TokenKind::slash},      {"//", TokenKind::dslash},  {"%", TokenKind::percent},
        {"^", TokenKind::caret},      {"#", TokenKind::hash},     {"&", TokenKind::amp},
        {"~", TokenKind::tilde},      {"|", TokenKind::pipe},     {"<<", TokenKind::shl},
        {">>", TokenKind::shr},       {"==", TokenKind::eq},      {"~=", TokenKind::ne},
        {"<=", TokenKind::le},        {">=", TokenKind::ge},      {"<", TokenKind::lt},
        {">", TokenKind::gt},         {"=", TokenKind::assign},   {"(", TokenKind::lparen},
        {")", TokenKind::rparen},     {"{", TokenKind::lbrace},   {"}", TokenKind::rbrace},
        {"[", TokenKind::lbracket},   {"]", TokenKind::rbracket}, {";", TokenKind::semicolon},
        {":", TokenKind::colon},      {"::", TokenKind::dcolon},  {",", TokenKind::comma},
        {".", TokenKind::dot},        {"..", TokenKind::concat},  {"...", TokenKind::ellipsis},
    };
    for (const Case& c : cases) {
        const std::vector<Token> tokens = lex_ok(c.source);
        CHECK_EQ(tokens.size(), std::size_t(2));
        if (tokens.size() != 2) continue;
        CHECK_EQ(tokens[0].kind, c.kind);
        CHECK_EQ(tokens[0].text, std::string(c.source));
        CHECK_EQ(tokens[0].span.begin.offset, std::size_t(0));
        CHECK_EQ(tokens[0].span.end.offset, std::strlen(c.source));
        CHECK_EQ(tokens[0].span.begin.line, std::size_t(1));
        CHECK_EQ(tokens[0].span.begin.column, std::size_t(1));
        CHECK_EQ(tokens[1].kind, TokenKind::end);
        CHECK_EQ(tokens[1].span.begin.offset, std::strlen(c.source));
    }
    // Longest match: '..' then '.' and '...' then '..'.
    const std::vector<Token> greedy = lex_ok("....");
    CHECK_EQ(greedy.size(), std::size_t(3));
    if (greedy.size() == 3) {
        CHECK_EQ(greedy[0].kind, TokenKind::ellipsis);
        CHECK_EQ(greedy[1].kind, TokenKind::dot);
    }
    // A lone '[' followed by '=' is not a long bracket.
    const std::vector<TokenKind> bracket = kinds("[=x");
    CHECK_EQ(bracket.size(), std::size_t(4));
    if (bracket.size() == 4) {
        CHECK_EQ(bracket[0], TokenKind::lbracket);
        CHECK_EQ(bracket[1], TokenKind::assign);
        CHECK_EQ(bracket[2], TokenKind::name);
        CHECK_EQ(bracket[3], TokenKind::end);
    }
    // Every operator kind has a printable name.
    CHECK_EQ(std::string(to_string(TokenKind::ellipsis)), std::string("..."));
    CHECK_EQ(std::string(to_string(TokenKind::dslash)), std::string("//"));
    CHECK_EQ(std::string(to_string(TokenKind::dcolon)), std::string("::"));
    CHECK_EQ(std::string(to_string(TokenKind::ne)), std::string("~="));
    // A bare ';' is a symbol, not a separator in the token stream.
    CHECK_EQ(kinds("a;b").size(), std::size_t(4));
}

static void test_keywords_and_names() {
    struct Case { const char* source; TokenKind kind; };
    static const Case cases[] = {
        {"and", TokenKind::kw_and},           {"break", TokenKind::kw_break},
        {"do", TokenKind::kw_do},             {"else", TokenKind::kw_else},
        {"elseif", TokenKind::kw_elseif},     {"end", TokenKind::kw_end},
        {"false", TokenKind::kw_false},       {"for", TokenKind::kw_for},
        {"function", TokenKind::kw_function}, {"goto", TokenKind::kw_goto},
        {"if", TokenKind::kw_if},             {"in", TokenKind::kw_in},
        {"local", TokenKind::kw_local},       {"nil", TokenKind::kw_nil},
        {"not", TokenKind::kw_not},           {"or", TokenKind::kw_or},
        {"repeat", TokenKind::kw_repeat},     {"return", TokenKind::kw_return},
        {"then", TokenKind::kw_then},         {"true", TokenKind::kw_true},
        {"until", TokenKind::kw_until},       {"while", TokenKind::kw_while},
    };
    for (const Case& c : cases) {
        const std::vector<Token> tokens = lex_ok(c.source);
        CHECK_EQ(tokens.size(), std::size_t(2));
        if (tokens.size() != 2) continue;
        CHECK_EQ(tokens[0].kind, c.kind);
        CHECK_EQ(tokens[0].text, std::string(c.source));
        CHECK_EQ(std::string(to_string(c.kind)), std::string(c.source));
    }
    // Non-keywords stay names, including prefixes and suffixes of keywords.
    for (const char* name : {"loc", "localx", "_local", "Local", "and_", "_", "a1_b2", "x9"}) {
        const std::vector<Token> tokens = lex_ok(name);
        CHECK_EQ(tokens.size(), std::size_t(2));
        if (tokens.size() != 2) continue;
        CHECK_EQ(tokens[0].kind, TokenKind::name);
        CHECK_EQ(tokens[0].text, std::string(name));
    }
    // A non-ASCII identifier byte is an explicit error, not a skipped byte.
    expect_error("\xc3\xa9", ErrorCategory::lexical, 1, 1);
}

static void test_numerals() {
    // Raw spelling is preserved; integer versus float classification follows
    // Lua 5.4 (hexadecimal integers wrap, overflowing decimals become floats).
    struct Case { const char* source; bool integer; std::int64_t value; };
    static const Case cases[] = {
        {"0", true, 0},
        {"5", true, 5},
        {"42", true, 42},
        {"0x10", true, 16},
        {"0XfF", true, 255},
        {"9223372036854775807", true, 9223372036854775807ll},
        {"0xFFFFFFFFFFFFFFFF", true, -1},
        {"0x8000000000000000", true, (-9223372036854775807ll - 1)},
        {"9223372036854775808", false, 0},
        {"18446744073709551616", false, 0},
        {"1.0", false, 0},
        {"1.", false, 0},
        {"0x1p4", false, 0},
        {"0x.8p1", false, 0},
        {"1e10", false, 0},
        {"1E+1", false, 0},
        {"0x1.8", false, 0},
    };
    for (const Case& c : cases) {
        const std::vector<Token> tokens = lex_ok(c.source);
        CHECK_EQ(tokens.size(), std::size_t(2));
        if (tokens.size() != 2) continue;
        CHECK_EQ(tokens[0].kind, TokenKind::number);
        CHECK_EQ(tokens[0].text, std::string(c.source));
        CHECK_EQ(lex_numeral_is_integer(c.source), c.integer);
        if (c.integer) CHECK_EQ(lex_numeral_integer(c.source), c.value);
        // The token must cover exactly the numeral bytes.
        CHECK_EQ(tokens[0].span.end.offset, std::strlen(c.source));
    }
    // Float values: standard strtod handles both decimal and hex float syntax.
    CHECK_EQ(lex_numeral_integer("0x8000000000000000"), (-9223372036854775807ll - 1));
    CHECK(std::strtod("1e400", nullptr) == std::strtod("inf", nullptr));
    CHECK(std::strtod("0x.8p1", nullptr) == 1.0);
    // '.5' is dot followed by a numeral in Lua, never a float numeral.
    const std::vector<TokenKind> dotted = kinds(".5");
    CHECK_EQ(dotted.size(), std::size_t(3));
    if (dotted.size() == 3) {
        CHECK_EQ(dotted[0], TokenKind::dot);
        CHECK_EQ(dotted[1], TokenKind::number);
    }
    // Malformed numerals, with the span of the whole offending spelling.
    expect_error("1..2", ErrorCategory::lexical, 1, 1);
    expect_error("1.2.3", ErrorCategory::lexical, 1, 1);
    expect_error("0x", ErrorCategory::lexical, 1, 1);
    expect_error("0x.p1", ErrorCategory::lexical, 1, 1);
    expect_error("1e", ErrorCategory::lexical, 1, 1);
    expect_error("1e+", ErrorCategory::lexical, 1, 1);
    expect_error("1e2e3", ErrorCategory::lexical, 1, 1);
    expect_error("123abc", ErrorCategory::lexical, 1, 1);
    expect_error("0x1g", ErrorCategory::lexical, 1, 1);
    // A numeral followed by '..' with a space is fine.
    const std::vector<TokenKind> concat_after = kinds("1 .. 2");
    CHECK_EQ(concat_after.size(), std::size_t(4));
    if (concat_after.size() == 4) CHECK_EQ(concat_after[1], TokenKind::concat);
}

static void test_strings_and_escapes() {
    // Every simple escape, in one literal.
    const std::string simple = string_value(R"lit("\a\b\f\n\r\t\v\\\"\'")lit");
    const std::string want_simple = std::string("\a\b\f\n\r\t\v") + "\\\"'";
    CHECK_EQ(simple, want_simple);
    CHECK_EQ(simple.size(), std::size_t(10));
    CHECK_EQ(string_value(R"('single \' quote')"), std::string("single ' quote"));
    CHECK_EQ(string_value(R"("he said \"hi\"")"), std::string("he said \"hi\""));
    CHECK_EQ(string_value("\"\""), std::string());
    CHECK_EQ(string_value("''"), std::string());
    CHECK_EQ(string_value(R"("keep spaces  inside")"), std::string("keep spaces  inside"));
    // Numeric escapes: decimal (up to three digits) and hexadecimal (two).
    CHECK_EQ(string_value(R"('\65\x41\066\x7a')"), std::string("AABz"));
    CHECK_EQ(string_value(R"("\xff\0")"), std::string("\xff\0", 2));
    // \z skips following whitespace, including line breaks.
    CHECK_EQ(string_value("\"\\z   \n\t  x\""), std::string("x"));
    // Escaped line breaks decode to a single '\n' (LF, CRLF and CR).
    CHECK_EQ(string_value("\"a\\\nb\""), std::string("a\nb"));
    CHECK_EQ(string_value("\"a\\\r\nb\""), std::string("a\nb"));
    CHECK_EQ(string_value("\"a\\\rb\""), std::string("a\nb"));
    // \u{XXXX}: standard UTF-8 and Lua's six-byte extended encoding.
    CHECK_EQ(string_value(R"("\u{48}\u{20AC}")"), std::string("H\xe2\x82\xac"));
    CHECK_EQ(string_value(R"("\u{7FFFFFFF}")"),
             std::string("\xfd\xbf\xbf\xbf\xbf\xbf", 6));
    CHECK_EQ(string_value(R"("\u{0}")"), std::string(1, '\0'));
    // Lua bounds the escaped value, not the digit count: leading zeros are fine.
    CHECK_EQ(string_value(R"("\u{0000000048}")"), std::string("H"));
    // Token spans include both quotes.
    const std::vector<Token> quoted = lex_ok("\"ab\"");
    CHECK_EQ(quoted.size(), std::size_t(2));
    if (quoted.size() == 2) {
        CHECK_EQ(quoted[0].span.begin.offset, std::size_t(0));
        CHECK_EQ(quoted[0].span.end.offset, std::size_t(4));
        CHECK_EQ(quoted[0].span.end.column, std::size_t(5));
    }
    // Malformed short strings, all lexical errors with exact spans.
    expect_error("\"abc", ErrorCategory::lexical, 1, 1);
    expect_error("'abc", ErrorCategory::lexical, 1, 1);
    expect_error("\"a\nb\"", ErrorCategory::lexical, 1, 1);
    expect_error("\"a\\", ErrorCategory::lexical, 1, 1);
    expect_error(R"("\q")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\x1")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\xg1")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\u")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\u{}")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\u{12")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\u{110000000}")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\u{123456789}")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\300")", ErrorCategory::lexical, 1, 2);
    expect_error(R"("\999")", ErrorCategory::lexical, 1, 2);
}

static void test_long_brackets_and_comments() {
    CHECK_EQ(string_value("[[abc]]"), std::string("abc"));
    CHECK_EQ(string_value("[[]]"), std::string());
    CHECK_EQ(string_value("[=[a]]b]=]"), std::string("a]]b"));
    CHECK_EQ(string_value("[==[x]==]"), std::string("x"));
    CHECK_EQ(string_value("[===[n]===]"), std::string("n"));
    CHECK_EQ(string_value("[=[ [[ ]] ]=]"), std::string(" [[ ]] "));
    // First-newline skip rule.
    CHECK_EQ(string_value("[[\nabc]]"), std::string("abc"));
    CHECK_EQ(string_value("[[\r\nabc]]"), std::string("abc"));
    CHECK_EQ(string_value("[[\rabc]]"), std::string("abc"));
    CHECK_EQ(string_value("[[\n\r\nabc]]"), std::string("\nabc"));
    CHECK_EQ(string_value("[[\r\n]]"), std::string());
    // Interior newlines are preserved verbatim (including a CRLF pair).
    CHECK_EQ(string_value("[[a\nb]]"), std::string("a\nb"));
    CHECK_EQ(string_value("[[a\r\nb]]"), std::string("a\nb"));  // normalised
    CHECK_EQ(string_value("[[a\rb]]"), std::string("a\nb"));
    CHECK_EQ(string_value("[=[\t x ]=]"), std::string("\t x "));
    // Short and long comments are dropped, but keep positions.
    const std::vector<TokenKind> short_comment = kinds("-- c\nreturn 1");
    CHECK_EQ(short_comment.size(), std::size_t(3));
    if (short_comment.size() == 3) {
        CHECK_EQ(short_comment[0], TokenKind::kw_return);
        CHECK_EQ(short_comment[1], TokenKind::number);
    }
    CHECK_EQ(kinds("--[[ long\ncomment ]] return 1").size(), std::size_t(3));
    CHECK_EQ(kinds("--[==[ x ]==] 5").size(), std::size_t(2));
    CHECK_EQ(kinds("--[x\n5").size(), std::size_t(2));  // not a long bracket
    CHECK_EQ(kinds("--[=x 5").size(), std::size_t(1));
    CHECK_EQ(kinds("--").size(), std::size_t(1));
    CHECK_EQ(kinds("--\n5").size(), std::size_t(2));
    CHECK_EQ(kinds("5 --").size(), std::size_t(2));
    // The acceptance snippet from the task.
    const std::vector<TokenKind> snippet = kinds("local x = 5; -- c\nreturn --[[ok]] 1");
    static const TokenKind want_snippet[] = {
        TokenKind::kw_local, TokenKind::name, TokenKind::assign, TokenKind::number,
        TokenKind::semicolon, TokenKind::kw_return, TokenKind::number, TokenKind::end};
    CHECK_EQ(snippet.size(), std::size_t(8));
    for (std::size_t i = 0; i < snippet.size() && i < 8; ++i) CHECK_EQ(snippet[i], want_snippet[i]);
    // Unterminated long strings and comments report the opening span.
    expect_error("[[abc", ErrorCategory::lexical, 1, 1);
    expect_error("--[[abc", ErrorCategory::lexical, 1, 1);
    expect_error("--[==[abc", ErrorCategory::lexical, 1, 1);
    expect_error("[=[abc]", ErrorCategory::lexical, 1, 1);
    // Long-bracket level limit (additive Limits field).
    Limits shallow;
    shallow.long_bracket_level = 1;
    CHECK_EQ(lex_ok("[=[x]=]", shallow).size(), std::size_t(2));
    expect_error("[==[x]==]", ErrorCategory::limit, 1, 1, shallow);
    expect_error("--[==[x]==]", ErrorCategory::limit, 1, 1, shallow);
}

static void test_spans_and_newlines() {
    // Lua counts LF, CR, CRLF and LFCR each as one line break.
    const std::vector<Token> mixed = lex_ok("a\r\nb\rc\nd");
    CHECK_EQ(mixed.size(), std::size_t(5));
    if (mixed.size() == 5) {
        CHECK_EQ(mixed[0].span.begin.line, std::size_t(1));
        CHECK_EQ(mixed[1].span.begin.line, std::size_t(2));
        CHECK_EQ(mixed[1].span.begin.offset, std::size_t(3));
        CHECK_EQ(mixed[2].span.begin.line, std::size_t(3));
        CHECK_EQ(mixed[3].span.begin.line, std::size_t(4));
    }
    const std::vector<Token> lfcr = lex_ok("a\n\rb");
    CHECK_EQ(lfcr.size(), std::size_t(3));
    if (lfcr.size() == 3) {
        CHECK_EQ(lfcr[1].span.begin.line, std::size_t(2));
        CHECK_EQ(lfcr[1].span.begin.offset, std::size_t(3));
    }
    // Columns on one line, and exact token spans.
    const std::vector<Token> line = lex_ok("local x = 5");
    CHECK_EQ(line.size(), std::size_t(5));
    if (line.size() == 5) {
        CHECK_EQ(line[0].span.begin.column, std::size_t(1));
        CHECK_EQ(line[0].span.end.column, std::size_t(6));
        CHECK_EQ(line[1].span.begin.offset, std::size_t(6));
        CHECK_EQ(line[1].span.begin.column, std::size_t(7));
        CHECK_EQ(line[1].span.end.column, std::size_t(8));
        CHECK_EQ(line[3].span.begin.column, std::size_t(11));
        CHECK_EQ(line[3].span.end.column, std::size_t(12));
    }
    // A long string span crosses lines; the end is the byte after ']=]'.
    const std::vector<Token> multi = lex_ok("x = [=[a\nb]=]");
    CHECK_EQ(multi.size(), std::size_t(4));
    if (multi.size() == 4) {
        CHECK_EQ(multi[2].kind, TokenKind::string);
        CHECK_EQ(multi[2].span.begin.line, std::size_t(1));
        CHECK_EQ(multi[2].span.begin.column, std::size_t(5));
        CHECK_EQ(multi[2].span.end.line, std::size_t(2));
        CHECK_EQ(multi[2].span.end.column, std::size_t(5));
    }
    // Shebang first line is skipped, including its line break.
    const std::vector<Token> shebang = lex_ok("#!/usr/bin/env lua\nreturn 1");
    CHECK_EQ(shebang.size(), std::size_t(3));
    if (shebang.size() == 3) {
        CHECK_EQ(shebang[0].kind, TokenKind::kw_return);
        CHECK_EQ(shebang[0].span.begin.line, std::size_t(2));
        CHECK_EQ(shebang[0].span.begin.column, std::size_t(1));
    }
    CHECK_EQ(kinds("#!only a shebang").size(), std::size_t(1));
    // End token span is the empty span at end of input.
    const std::vector<Token> ending = lex_ok("a\n");
    CHECK_EQ(ending.size(), std::size_t(2));
    if (ending.size() == 2) {
        CHECK_EQ(ending[1].kind, TokenKind::end);
        CHECK_EQ(ending[1].span.begin.offset, std::size_t(2));
        CHECK_EQ(ending[1].span.begin.line, std::size_t(2));
        CHECK_EQ(ending[1].span.begin.column, std::size_t(1));
    }
    CHECK_EQ(lex_ok("").size(), std::size_t(1));
    // Unexpected symbols are explicit lexical errors.
    expect_error("$", ErrorCategory::lexical, 1, 1);
    expect_error("1 @ 2", ErrorCategory::lexical, 1, 3);
    expect_error("\x01", ErrorCategory::lexical, 1, 1);
}

static void test_limits() {
    Limits small_source;
    small_source.source_bytes = 3;
    expect_error("abcdef", ErrorCategory::limit, 1, 1, small_source);
    CHECK_EQ(lex_ok("abc", small_source).size(), std::size_t(2));

    Limits few_tokens;
    few_tokens.tokens = 2;
    CHECK_EQ(lex_ok("a b", few_tokens).size(), std::size_t(3));
    expect_error("a b c", ErrorCategory::limit, 1, 5, few_tokens);

    Limits short_string;
    short_string.string_bytes = 3;
    const std::vector<Token> exact = lex_ok("\"abc\"", short_string);
    CHECK_EQ(exact.size(), std::size_t(2));
    if (exact.size() == 2) CHECK_EQ(exact[0].text, std::string("abc"));
    expect_error("\"abcd\"", ErrorCategory::limit, 1, 1, short_string);
    expect_error("[[abcd]]", ErrorCategory::limit, 1, 1, short_string);
    short_string.string_bytes = 1;
    expect_error("\"\\x41\\x42\"", ErrorCategory::limit, 1, 1, short_string);

    Limits short_comment;
    short_comment.comment_bytes = 2;
    CHECK_EQ(kinds("--ab\n1").size(), std::size_t(2));
    expect_error("--abc", ErrorCategory::limit, 1, 1, short_comment);
    expect_error("--[[abcd]]", ErrorCategory::limit, 1, 1, short_comment);
}

static void test_source_file() {
    SourceFile file("chunk.lua", "local x = 5\r\nreturn x\n");
    CHECK_EQ(file.name(), std::string("chunk.lua"));
    CHECK_EQ(file.size(), std::size_t(22));
    CHECK_EQ(file.line_count(), std::size_t(3));
    CHECK_EQ(file.line(1), std::string_view("local x = 5"));
    CHECK_EQ(file.line(2), std::string_view("return x"));
    CHECK_EQ(file.line(3), std::string_view());
    CHECK_EQ(file.line(0), std::string_view("local x = 5"));
    CHECK_EQ(file.line(99), std::string_view());
    CHECK_EQ(file.position_at(13).line, std::size_t(2));
    CHECK_EQ(file.position_at(13).column, std::size_t(1));
    CHECK_EQ(file.position_at(21).line, std::size_t(2));
    CHECK_EQ(file.position_at(21).column, std::size_t(9));
    CHECK_EQ(file.position_at(22).line, std::size_t(3));
    CHECK_EQ(file.position_at(999).line, std::size_t(3));
    CHECK_EQ(file.line_of(14), std::string_view("return x"));
    const Span span = file.span(0, 5);
    CHECK_EQ(span.begin.line, std::size_t(1));
    CHECK_EQ(span.end.column, std::size_t(6));
    // Reversed spans are normalised.
    CHECK_EQ(file.span(5, 0).begin.offset, std::size_t(0));

    const std::string rendered = file.render(file.span(13, 14), "undefined name 'x'", "detail");
    CHECK_EQ(rendered, std::string("chunk.lua:2:1: undefined name 'x' [detail]\nreturn x\n^\n"));
    const std::string wide = file.render(file.span(13, 20), "bad");
    CHECK_EQ(wide, std::string("chunk.lua:2:1: bad\nreturn x\n^^^^^^^\n"));
    const std::string across = file.render(file.span(0, 14), "crosses lines");
    CHECK(across.find(" ... (to line 2:") != std::string::npos);
    CHECK_EQ(SourceFile().render(Span{Position{1, 1, 1}, Position{1, 1, 2}}, "m"),
             std::string("<source>:1:1: m\n\n^\n"));
    // Token spans and the SourceFile line index must agree on every newline
    // convention, otherwise diagnostics would point at the wrong column.
    SourceFile tricky("m.lua", "a\r\nb\rc\nd\n\re -- x\r\n[[t\nv]]");
    const std::vector<Token> tricky_tokens = lex(tricky);
    for (const Token& token : tricky_tokens) {
        CHECK_EQ(token.span.begin.line, tricky.position_at(token.span.begin.offset).line);
        CHECK_EQ(token.span.begin.column, tricky.position_at(token.span.begin.offset).column);
        CHECK_EQ(token.span.end.line, tricky.position_at(token.span.end.offset).line);
        CHECK_EQ(token.span.end.column, tricky.position_at(token.span.end.offset).column);
    }

    SourceFile empty = SourceFile::from_string("e", "");
    CHECK_EQ(empty.line_count(), std::size_t(1));
    CHECK_EQ(empty.line(1), std::string_view());
    // Lexing a named file keeps token spans identical and tags errors.
    const std::vector<Token> named = lex(file);
    CHECK_EQ(named.size(), std::size_t(7));
    SourceFile broken("bad.lua", "\"abc");
    try {
        (void)lex(broken);
        CHECK(false);
    } catch (const Error& error) {
        CHECK_EQ(error.source_name(), std::string("bad.lua"));
        CHECK_EQ(error.category(), ErrorCategory::lexical);
    }
}

static void test_error_metadata() {
    const Span where{Position{4, 2, 3}, Position{7, 2, 6}};
    Error error(where, "boom", ErrorCategory::syntax, "unit.lua");
    CHECK_EQ(std::string(error.what()), std::string("boom"));
    CHECK_EQ(error.category(), ErrorCategory::syntax);
    CHECK_EQ(error.source_name(), std::string("unit.lua"));
    CHECK_EQ(error.trace().size(), std::size_t(0));
    error.add_trace("inner", where).add_trace("outer", where);
    CHECK_EQ(error.trace().size(), std::size_t(2));
    CHECK_EQ(error.trace()[0].label, std::string("inner"));
    CHECK_EQ(error.trace()[1].label, std::string("outer"));
    error.with_source_name("renamed.lua");
    CHECK_EQ(error.source_name(), std::string("renamed.lua"));
    // Legacy two-argument construction still works and keeps runtime category.
    const Error legacy(where, "old");
    CHECK_EQ(legacy.category(), ErrorCategory::runtime);
    CHECK_EQ(legacy.source_name(), std::string());
    CHECK_EQ(std::string(to_string(ErrorCategory::lexical)), std::string("lexical"));
    CHECK_EQ(std::string(to_string(ErrorCategory::syntax)), std::string("syntax"));
    CHECK_EQ(std::string(to_string(ErrorCategory::runtime)), std::string("runtime"));
    CHECK_EQ(std::string(to_string(ErrorCategory::limit)), std::string("limit"));
    CHECK_EQ(std::string(to_string(ErrorCategory::internal)), std::string("internal"));
}
int main() {
    test_operators();
    test_keywords_and_names();
    test_numerals();
    test_strings_and_escapes();
    test_long_brackets_and_comments();
    test_spans_and_newlines();
    test_limits();
    test_source_file();
    test_error_metadata();
    if (failures != 0) {
        std::fprintf(stderr, "lexer tests failed: %d check(s)\n", failures);
        return 1;
    }
    std::printf("lexer tests passed\n");
    return 0;
}
