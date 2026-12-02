#pragma once

#include <ccamr/ast.hpp>
#include <ccamr/source.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {

enum class CcamrKind { nil, boolean, integer, floating, string, term, function, table, opaque };

struct CcamrField;

struct CcamrValue {
    CcamrKind kind = CcamrKind::nil;
    ccamr::Span span{};
    std::string_view text; // String bytes or a term's semantic name.
    bool boolean = false;
    std::int64_t integer = 0;
    double floating = 0;
    std::vector<CcamrField> fields;
    const ccamr::Expr* expression = nullptr;
};

struct CcamrField {
    ccamr::TableFieldKind kind;
    std::string name; // Named field or literal string key; inspect key for other keyed fields.
    ccamr::Span span;
    CcamrValue value;
    const ccamr::Expr* key;
};

struct CcamrTerm {
    std::string local_name;
    std::string name;
    ccamr::Span span;
    const ccamr::Expr* validator;
};

struct ParsedCcamr {
    ccamr::SourceFile source;
    ccamr::Chunk ast;
    std::string serialized_ast; // CCAMR's canonical S-expression with spans.
    CcamrValue profile;
    std::vector<CcamrTerm> terms;
    // Expression pointers and string views in profile/terms borrow from ast.
};

// Recover one returned table and local typing.NewTerm descriptors. Executable
// expressions in a table are preserved as syntax, without evaluating them.
// Throws std::runtime_error with source coordinates on parse/recovery errors.
ParsedCcamr ingest_ccamr(std::string_view source, std::string_view source_name);

} // namespace dynamo
