#include "tria_ccamr.h"

#include "tria.h"

#include <ccamr/callframe.hpp>
#include <ccamr/gc.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace {

using namespace ccamr;

[[noreturn]] void reject(Span where, const char* part, const tr_error& error) {
    raise(ErrorKind::runtime, where,
          std::string("tria.parse: ") + part + " at " + std::to_string(error.line) +
              ":" + std::to_string(error.column) + " (byte " +
              std::to_string(error.offset) + "): " + error.message);
}

const std::string& checked_string(const Value& value, const char* part,
                                  const Limits& limits, Span where) {
    const auto* string = value.as_string();
    const std::string label = std::string("tria.parse: ") + part;
    if (string == nullptr)
        raise(ErrorKind::invalid_argument, where, label + " must be a string");
    if (string->size() > limits.source_bytes)
        raise(ErrorKind::limit, where, label + " exceeds the source byte limit");
    const auto nul = string->find('\0');
    if (nul != std::string::npos)
        raise(ErrorKind::invalid_argument, where, label + " contains NUL at byte " +
              std::to_string(nul));
    return *string;
}

struct CaptureTree {
    tr_tree tree{};
    ~CaptureTree() { tr_drop(&tree); }
};

Value parse_tria(State& state, std::span<const Value> args, Span where) {
    if (args.size() < 2 || args.size() > 3)
        raise(ErrorKind::invalid_argument, where,
              "tria.parse: expected grammar, input, and optional start rule");

    const Limits& limits = state.limits();
    const auto& source = checked_string(args[0], "grammar", limits, where);
    const auto& input = checked_string(args[1], "input", limits, where);
    const char* start = args.size() == 3 && !args[2].is_nil()
        ? checked_string(args[2], "start rule", limits, where).c_str() : nullptr;

    auto* heap = state.gc_heap();
    if (heap == nullptr)
        raise(ErrorKind::unsupported, where, "tria.parse: CCAMR VM heap required");

    tr_error error{};
    const std::unique_ptr<tr_grammar, decltype(&tr_free)> grammar(
        tr_compile(source.c_str(), &error), tr_free);
    if (!grammar) reject(where, "grammar", error);

    CaptureTree captures;
    if (!tr_parse(grammar.get(), start, input.c_str(), &captures.tree, &error))
        reject(where, "input", error);

    if (captures.tree.count > limits.tokens)
        raise(ErrorKind::limit, where, "tria.parse: capture count exceeds the token limit");

    GcRoot result(*heap, heap->make_table());
    Table& table = *table_of(result.value());
    for (std::size_t i = 0; i < captures.tree.count; ++i) {
        const tr_node& node = captures.tree.nodes[i];
        GcRoot row(*heap, heap->make_table());
        Table& fields = *table_of(row.value());
        fields.raw_set(Value("name"), Value(node.name), where);
        fields.raw_set(Value("begin"), Value(static_cast<std::int64_t>(node.begin)), where);
        fields.raw_set(Value("end"), Value(static_cast<std::int64_t>(node.end)), where);
        fields.raw_set(Value("next"), Value(static_cast<std::int64_t>(node.next + 1)), where);
        table.raw_set_int(static_cast<std::int64_t>(i + 1), row.value(), where);
    }
    return result.value();
}

} // namespace

extern "C" void ccamr_library_v1(ccamr::State* state, ccamr::Value* result) {
    using namespace ccamr;
    auto* heap = state->gc_heap();
    if (heap == nullptr)
        raise(ErrorKind::unsupported, {}, "tria: CCAMR VM heap required");

    static const FunctionPrototype parse_prototype{
        kNoParent, &parse_tria, nullptr, {}, "tria.parse"};
    GcRoot library(*heap, heap->make_table());
    GcRoot parse(*heap, heap->make_function());
    as_function_object(parse.value())->prototype = &parse_prototype;
    table_of(library.value())->raw_set(Value("parse"), parse.value(), {});
    *result = library.value();
}
