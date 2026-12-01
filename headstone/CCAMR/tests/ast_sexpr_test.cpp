// Serializer / reader / symbol-table contract for `ccamr::sexpr`
// (`ast_sexpr.hpp`). This test deliberately exercises only the C++ API, so it
// stays independent of the Lua-facing `meta` library.
#include "ccamr/ast_sexpr.hpp"

#include <cstdio>
#include <string>
#include <string_view>

using namespace ccamr;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (ok) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

static bool contains(std::string_view haystack, std::string_view needle) {
    return haystack.find(needle) != std::string_view::npos;
}

int main() {
    // Canonical S-expression for a trivial chunk matches the PPX vocabulary.
    CHECK(sexpr::serialize("return 1") == "(chunk (directives) (block (return (integer 1))))");

    // Legacy binder shapes remain byte-for-byte unchanged.
    {
        const std::string source =
            "local x\nlocal function f(p, ...) end\n"
            "for i = 1, 2 do end\nfor k in iter do end\n"
            "function t:m(a) end";
        const std::string document =
            "(chunk (directives) (block (local (names (decl x none)) (values)) "
            "(local-function f (function (params p ...) (block))) "
            "(for-num i (integer 1) (integer 2) (block)) "
            "(for-in (names (decl k none)) (values (name iter)) (block)) "
            "(function-decl (path t) (method m) (function (params (self) a) (block)))))";
        CHECK(sexpr::serialize(source) == document);
        const auto emitted = sexpr::emit_source(document);
        CHECK(emitted.ok);
        if (emitted.ok) CHECK(sexpr::serialize(emitted.source) == document);
    }

    // Format names round-trip through the lookup.
    for (const char* name : {"sexpr", "json", "yaml", "bson"}) {
        sexpr::Format format{};
        CHECK(sexpr::format_from_name(name, format));
        CHECK(std::string(sexpr::format_name(format)) == name);
    }
    {
        sexpr::Format ignored{};
        CHECK(!sexpr::format_from_name("xml", ignored));
    }

    // Every format parses back to equivalent source.
    const std::string source =
        "local x = 1\n{!Macro#foo:(a, b)}\nreturn x + 2\n";
    const Chunk chunk = parse(source);
    for (sexpr::Format format :
         {sexpr::Format::sexpr, sexpr::Format::json, sexpr::Format::yaml, sexpr::Format::bson}) {
        sexpr::Options options;
        options.format = format;
        options.semantic = true;
        options.spans = true;
        const std::string document = sexpr::serialize(chunk, options);
        const sexpr::EmitResult emitted = sexpr::emit_source(document, format);
        CHECK(emitted.ok);
        CHECK(contains(emitted.source, "local x = 1"));
        CHECK(contains(emitted.source, "return x + 2"));
        // The directive survives the round trip as a CCAMR directive line.
        CHECK(contains(emitted.source, "{!Macro#foo:(a, b)}"));
        // The re-emitted source parses.
        const Chunk reparsed = parse(emitted.source);
        CHECK(reparsed.directives.size() == 1);
        CHECK(reparsed.directives[0].name == "Macro");
        CHECK(reparsed.directives[0].target == "foo");
        CHECK(reparsed.directives[0].params.size() == 2);
    }

    // Typed binder nodes are syntax, independent of spans or semantic mode.
    {
        const auto typed = parse(
            "local x <const>: Int64, y: (A -> B) -> C | (D | E) = 1, f\n"
            "local function f(a: A & (B & C), b, ...): R -> S -> T return a end\n"
            "function t:m(x: Custom): String return self.prefix end\n"
            "local g = function(x: A): B return x end -> f or g -> h\n"
            "for i: Int64 = 1, 2 do end\n"
            "for j: Int64 = 1, 4, 2 do end\n"
            "for k: String, v: Nil | Any in pairs(t) do end");
        const std::string canonical = sexpr::serialize(typed);
        CHECK(contains(canonical, "(decl x const (type-hint (type-name Int64)))"));
        CHECK(contains(canonical, "(type-arrow (type-arrow (type-name A) (type-name B))"));
        CHECK(contains(canonical, "(params (param a (type-hint (type-intersection"));
        CHECK(contains(canonical, "(params (self) (param x (type-hint (type-name Custom))))"));
        CHECK(contains(canonical, "(return-type-hint (type-arrow (type-name R) (type-arrow"));
        CHECK(contains(canonical, "(binop -> (function"));
        CHECK(contains(canonical, "(for-num i (integer 1) (integer 2) (block) (type-hint"));
        CHECK(contains(canonical, "(decl k none (type-hint (type-name String)))"));
        CHECK(contains(sexpr::serialize(typed, sexpr::Format::sexpr, false, true),
                       "(type-name Int64 (@span"));
        for (auto format : {sexpr::Format::sexpr, sexpr::Format::json,
                            sexpr::Format::yaml, sexpr::Format::bson}) {
            for (bool semantic : {false, true}) {
                for (bool spans : {false, true}) {
                    const std::string document = sexpr::serialize(typed, format, semantic, spans);
                    const auto emitted = sexpr::emit_source(document, format);
                    CHECK(emitted.ok);
                    if (emitted.ok) CHECK(sexpr::serialize(emitted.source) == canonical);

                    // Meta's non-S-expression path converts first, then validates and emits.
                    const std::string converted = sexpr::convert(document, format, sexpr::Format::sexpr);
                    const auto converted_source = sexpr::emit_source(converted);
                    CHECK(converted_source.ok);
                    CHECK(converted_source.source == emitted.source);
                }
            }
        }
    }

    // Do not accept malformed hint trees as arbitrary source text or drop them.
    {
        for (std::string_view document : {
                 "(block (local (names (decl a none (type-hint))) (values)))",
                 "(block (local (names (decl a none (type-hint (type-name \"A | B\")))) (values)))",
                 "(block (local (names (decl a none (type-hint (type-name end)))) (values)))",
                 "(block (local (names (decl a none (type-hint (type-name (A))))) (values)))",
                 "(block (local-function f (function (params (param a)) (block))))",
                 "(block (local-function f (function (params (self (type-hint (type-name A)))) (block))))",
                 "(block (local-function f (function (params) (block) (return-type-hint (type-name A B)))))",
                 "(block (local-function f (function (params) (block) (type-hint (type-name A)))))",
                 "(block (for-num i (integer 1) (integer 2) (block) (type-hint (type-arrow (type-name A)))))",
                 "(block (for-in (names (decl i none (type-hint (invalid)))) (values (name f)) (block)))"}) {
            for (auto format : {sexpr::Format::sexpr, sexpr::Format::json,
                                sexpr::Format::yaml, sexpr::Format::bson}) {
                const auto emitted = sexpr::emit_source(sexpr::convert(document, format), format);
                CHECK(!emitted.ok);
                CHECK(!emitted.error.empty());
            }
        }
    }

    // Directives carry name/target/params in every format and mode; spans are
    // opt-in and `has_statement` is always recorded.
    {
        const Chunk annotated = parse("{!Macro#foo:(a, b)}\nreturn 1\n");
        CHECK(annotated.directives.size() == 1);
        for (sexpr::Format format :
             {sexpr::Format::sexpr, sexpr::Format::json, sexpr::Format::yaml,
              sexpr::Format::bson}) {
            for (bool spans : {false, true}) {
                sexpr::Options options;
                options.format = format;
                options.spans = spans;
                const std::string document = sexpr::serialize(annotated, options);
                CHECK(contains(document, "Macro"));
                CHECK(contains(document, "foo"));
                CHECK(contains(document, "has_statement"));
                CHECK(contains(document, "a"));
                CHECK(contains(document, "b"));
                // The document re-encodes to the same Lua directive line.
                const sexpr::EmitResult emitted = sexpr::emit_source(document, format);
                CHECK(emitted.ok);
                CHECK(contains(emitted.source, "{!Macro#foo:(a, b)}"));
            }
        }
    }

    // Semantic mode annotates names; non-semantic mode does not.
    {
        sexpr::Options plain;
        const std::string without = sexpr::serialize("local x = 1\nreturn x", plain);
        CHECK(!contains(without, "@sem"));
        sexpr::Options semantic;
        semantic.semantic = true;
        const std::string with = sexpr::serialize("local x = 1\nreturn x", semantic);
        CHECK(contains(with, "@sem"));
        CHECK(contains(with, "ref local"));
    }

    // Spans appear only when requested.
    {
        sexpr::Options plain;
        CHECK(!contains(sexpr::serialize("return 1", plain), "@span"));
        sexpr::Options spans;
        spans.spans = true;
        CHECK(contains(sexpr::serialize("return 1", spans), "@span"));
    }

    // A malformed document is rejected with a diagnostic, not a crash.
    {
        const sexpr::EmitResult bad = sexpr::emit_source("(chunk (block");
        CHECK(!bad.ok);
        CHECK(!bad.error.empty());
        const sexpr::EmitResult wrong_root = sexpr::emit_source("(integer 1)");
        CHECK(!wrong_root.ok);
        const sexpr::EmitResult empty = sexpr::emit_source("");
        CHECK(!empty.ok);
    }

    // The symbol table is deterministic and lists locals/globals/labels.
    {
        const Chunk symbols_chunk = parse(
            "local a = 1\n"
            "local function f(b) return b + a + g end\n"
            "::top::\n"
            "goto top\n"
            "return f(a)\n");
        const std::string table = sexpr::serialize_symbols(symbols_chunk);
        CHECK(contains(table, "(symtab"));
        CHECK(contains(table, "a"));
        CHECK(contains(table, "f"));
        CHECK(contains(table, "g"));  // global
        CHECK(contains(table, "top"));  // label/goto
        // Stable across calls.
        CHECK(table == sexpr::serialize_symbols(symbols_chunk));
    }

    // Sinks: file and memory-mapped output contain the in-memory bytes.
    {
        const std::string expected = sexpr::serialize(chunk);
        const std::string path = "/mnt/warble/tempdir/opencode/ast_sexpr_test.out";
        {
            sexpr::FileSink sink(path);
            sexpr::serialize_to(sink, chunk);
            sink.finish();
        }
        std::FILE* file = std::fopen(path.c_str(), "rb");
        CHECK(file != nullptr);
        if (file != nullptr) {
            std::string read;
            char buffer[4096];
            std::size_t count = 0;
            while ((count = std::fread(buffer, 1, sizeof buffer, file)) != 0)
                read.append(buffer, count);
            std::fclose(file);
            CHECK(read == expected);
        }
        {
            sexpr::MmapSink sink(path, expected.size());
            sink.write(expected);
            sink.finish();
        }
        file = std::fopen(path.c_str(), "rb");
        CHECK(file != nullptr);
        if (file != nullptr) {
            std::string read;
            char buffer[4096];
            std::size_t count = 0;
            while ((count = std::fread(buffer, 1, sizeof buffer, file)) != 0)
                read.append(buffer, count);
            std::fclose(file);
            CHECK(read == expected);
        }
        std::remove(path.c_str());
    }

    // A block/statement/expression fragment serializes with its own root tag.
    {
        const Chunk fragment = parse("return 1");
        CHECK(sexpr::serialize(fragment.body).find("(block") == 0);
        CHECK(sexpr::serialize(*fragment.body.statements.front()).find("(return") == 0);
    }

    if (failures == 0) std::printf("ast_sexpr tests passed\n");
    return failures == 0 ? 0 : 1;
}
