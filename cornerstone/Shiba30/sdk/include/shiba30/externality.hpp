#pragma once
#include <shiba30/sdk.hpp>

namespace shiba30 {

// An owned copy of one native pragma record. The ABI provides a logical line
// number but no filename or source offset for the occurrence.
struct pragma_record {
    string name, argument;
    size_t line = 0;
};

// Snapshot the current translation's recorded pragmas in native order. A
// completed parse or compilation without preprocessing has no pragma records,
// even if the original source contains pragmas. The returned copies survive
// replacement or clearing of the translation results.
inline std::vector<pragma_record> pragmas(const translation& t) {
    std::vector<pragma_record> result;
    auto* context = t.native();
    const auto count = sh_pragma_count(context);
    result.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        sh_pragma p{};
        if (!sh_pragma_at(context, i, &p)) throw error("invalid pragma index");
        result.push_back({p.name ? p.name : "", p.argument ? p.argument : "", p.line});
    }
    return result;
}

} // namespace shiba30
