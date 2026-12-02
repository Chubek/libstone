#include "ccamr_ingest.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace {

using dynamo::CcamrKind;
using dynamo::CcamrValue;

void check(bool condition, const char* message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

const CcamrValue& field(const CcamrValue& table, std::string_view name)
{
    const auto entry = std::find_if(table.fields.begin(), table.fields.end(),
                                    [name](const auto& member) { return member.name == name; });
    if (entry == table.fields.end()) {
        throw std::runtime_error("missing field: " + std::string(name));
    }
    return entry->value;
}

dynamo::ParsedCcamr corpus(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    check(input.is_open(), "could not open example");
    const std::string text((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    auto parsed = dynamo::ingest_ccamr(text, path.string());
    check(parsed.source.bytes() == text, "source bytes changed");
    check(parsed.source.name() == path.string(), "source name changed");
    return parsed;
}

void expect_error(std::string_view text, std::string_view diagnostic)
{
    try {
        dynamo::ingest_ccamr(text, "invalid.lua");
    } catch (const std::runtime_error& error) {
        check(std::string_view(error.what()).find(diagnostic) != std::string_view::npos,
              error.what());
        return;
    }
    throw std::runtime_error("expected an ingestion error: " + std::string(diagnostic));
}

void test_corpus(const std::filesystem::path& facets)
{
    auto parsed = corpus(facets / "ir.threeaddr.lua");
    const auto control = std::move(parsed); // AST views must survive a move.
    check(field(control.profile, "name").text == "threeaddr", "wrong IR name");
    check(control.terms.size() == 2, "wrong number of term declarations");
    check(control.terms[0].local_name == "Value" && control.terms[0].name == "ThreeAddr.Value",
          "wrong semantic term");
    check(control.terms[0].validator && control.terms[0].validator->get<ccamr::FunctionExpr>(),
          "missing term validator syntax");
    const auto& operations = field(control.profile, "operations").fields;
    check(operations.size() == 4, "wrong operation count");
    const auto& result = field(operations[0].value, "result");
    check(result.kind == CcamrKind::term && result.text == "ThreeAddr.Value",
          "term reference was not recovered");
    check(field(operations[3].value, "result").kind == CcamrKind::nil, "explicit nil was lost");
    check(control.ast.directives.empty(), "comment was interpreted as a CCAMR directive");
    check(control.source.text().find("-- {!dynamo.serialise") != std::string_view::npos,
          "illustrative directive comments were lost from source");
    check(control.serialized_ast.find("ThreeAddr.Value") != std::string::npos,
          "lost term name in serialization");
    check(control.serialized_ast == corpus(facets / "ir.threeaddr.lua").serialized_ast,
          "unstable AST serialization");

    const auto analysis = corpus(facets / "analysis.threeaddr.lua");
    const auto& transfer = field(analysis.profile, "transfer");
    check(transfer.kind == CcamrKind::function && transfer.expression->get<ccamr::FunctionExpr>(),
          "lost analysis callback");
    check(analysis.source.text().substr(transfer.span.begin.offset, 8) == "function",
          "callback source span does not point to source bytes");

    const auto rewrite = corpus(facets / "rewrite.threeaddr.lua");
    const auto& rules = field(rewrite.profile, "rules").fields;
    check(rules.size() == 2 && field(rules[1].value, "name").text == "drop-dead",
          "lost ordered rewrite rules");
    check(field(rules[1].value, "replace").kind == CcamrKind::nil, "lost nil replacement");
}

void test_static_subset()
{
    const auto parsed = dynamo::ingest_ccamr(R"(
local typing = require("typing")
local Type = typing.NewTerm("Original", function() error("validator was invoked") end)
local profile = {
    ["label"] = "str\000ing",
    [compute_key()] = compute_value(),
    label = false,
    -9, -1.5, Type,
}
local Type = typing.NewTerm("Shadow")
return (profile)
)", "static.lua");

    const auto& entries = parsed.profile.fields;
    check(entries.size() == 6, "table field order or duplicate keys were lost");
    check(entries[0].key && entries[0].name == "label"
              && entries[0].value.text == std::string_view("str\0ing", 7),
          "literal string key or bytes were lost");
    check(entries[1].key && entries[1].key->get<ccamr::CallExpr>()
              && entries[1].value.kind == CcamrKind::opaque,
          "computed field did not stay as syntax");
    check(entries[2].name == "label" && entries[2].value.kind == CcamrKind::boolean
              && !entries[2].value.boolean,
          "duplicate named field or boolean was collapsed");
    check(entries[3].value.kind == CcamrKind::integer && entries[3].value.integer == -9,
          "negated integer literal was lost");
    check(entries[4].value.kind == CcamrKind::floating && entries[4].value.floating == -1.5,
          "negated floating literal was lost");
    check(entries[5].value.kind == CcamrKind::term && entries[5].value.text == "Original",
          "term reference was resolved after its lexical scope");

    const auto direct = dynamo::ingest_ccamr("{!DynamoMetadata}\n"
                                            "{!DynamoFacet#analysis:(threeaddr)}\n"
                                            "return { x = 'y' }",
                                            "direct.lua");
    check(field(direct.profile, "x").text == "y", "direct return table was not supported");
    check(direct.ast.directives.size() == 2, "native CCAMR directives were lost");
    check(direct.ast.directives[1].target == "analysis", "the directive target was lost");
    check(direct.serialized_ast.find("DynamoMetadata") != std::string::npos
              && direct.serialized_ast.find("DynamoFacet") != std::string::npos,
          "native CCAMR directives were lost from serialization");

    expect_error("return {\n  x = ,\n}", "invalid.lua:2:7: syntax:");
    expect_error("return { x = '", "invalid.lua:1:14: lexical:");
    expect_error("local p = {}\nerror('not a profile declaration')\nreturn p",
                 "invalid.lua:2:1: expected a local declaration");
    expect_error("return load_profile()", "invalid.lua:1:8: expected a table literal");
    expect_error("local typing = require('typing')\nlocal t = typing.NewTerm(f())\nreturn {}",
                 "expected a nonempty string literal for the term name");
    expect_error("local typing = {}\nlocal t = typing.NewTerm('T')\nreturn {}",
                 "unsupported local initializer");
}

} // namespace

int main(int argc, char** argv)
{
    try {
        check(argc == 2, "usage: ccamr_ingest_test PATH_TO_01_LINEAR_3AC_FACETS");
        test_corpus(argv[1]);
        test_static_subset();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
