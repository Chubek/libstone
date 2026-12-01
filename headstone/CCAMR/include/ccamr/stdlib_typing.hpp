#pragma once
/// @file stdlib_typing.hpp
/// @implstring Lua-facing construction and strict subtyping of immutable type
/// term userdata. Each VM owns its interned names and callback references;
/// only an explicit call invokes a callback. Composite terms carry structural
/// type information, not callbacks.
#include "gc.hpp"
#include "object.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "type_check.hpp"
#include "type_term.hpp"

#include <algorithm>
#include <cstddef>
#include <new>
#include <string>
#include <string_view>
#include <utility>

namespace ccamr::stdlib::typing {

namespace detail {

namespace lua = ccamr::stdlib::detail;

inline constexpr char kRegistrySeam[] = "__ccamr.typing.registry";
inline constexpr char kTermTag[] = "ccamr.typing.term";
inline constexpr char kTerms[] = "terms";
inline constexpr char kMetatable[] = "metatable";

struct TermPayload {
    TypeTerm term;
    std::size_t nodes;
    std::size_t depth;
    std::size_t bytes;
    AllocationAccount& account;
};

inline GcHeap& heap(State& state, Span where) {
    if (GcHeap* attached = state.gc_heap()) return *attached;
    lua::unsupported(where, "typing", "this State has no attached VM heap");
}

inline Value registry(State& state, Span where) {
    if (const NativeMultiFn* get = state.find_multi_function(kRegistrySeam))
        return (*get)(state, {}, where).front();
    lua::unsupported(where, "typing", "this State has no attached VM typing registry");
}

inline const std::string& check_name(State& state, std::span<const Value> args,
                                     std::string_view fn, Span where) {
    const auto* name = lua::arg(args, 0).as_string();
    if (name == nullptr) lua::type_error(where, fn, 1, "string", lua::arg_type(args, 0));
    if (name->size() > state.limits().string_bytes)
        raise(ErrorKind::limit, where, "typing: type name exceeds the string limit");
    if (!is_type_name(*name)) lua::arg_error(where, fn, 1, "invalid type name");
    return *name;
}

inline const TermPayload& check_term(State& state, std::span<const Value> args, std::size_t i,
                                     std::string_view fn, Span where) {
    const auto* object = as_userdata_object(lua::arg(args, i));
    if (object == nullptr || object->userdata_kind != kTermTag ||
        object->heap() != state.gc_heap())
        lua::type_error(where, fn, i + 1, "type term", lua::arg_type(args, i));
    return *std::launder(object->as<TermPayload>());
}

inline Value make_term(State& state, const Value& registry_value, TypeTerm term,
                       std::size_t nodes, std::size_t depth, std::size_t bytes, Span where) {
    GcHeap& attached = heap(state, where);
    UserdataObject* object = attached.allocate_userdata(sizeof(TermPayload));
    AllocationAccount& account = state.account();
    account.charge(bytes, where);
    ::new (object->data()) TermPayload{std::move(term), nodes, depth, bytes, account};
    object->userdata_kind = kTermTag;
    object->cleanup = [](void* storage) {
        auto* payload = std::launder(reinterpret_cast<TermPayload*>(storage));
        payload->account.release(payload->bytes);
        payload->~TermPayload();
    };
    attached.account_allocation(bytes);
    object->set_metatable(table_of(registry_value)->raw_get(Value(kMetatable)));
    return Value(object);
}

inline Table& names(const Value& registry_value) {
    return *table_of(table_of(registry_value)->raw_get(Value(kTerms)));
}

inline Value intern(State& state, const Value& registry_value, const std::string& name,
                    const Value& callback, Span where) {
    if (state.limits().tokens == 0 || state.limits().nesting == 0)
        raise(ErrorKind::limit, where, "typing: type term exceeds the size or nesting limit");
    GcHeap& attached = heap(state, where);
    GcRoot callback_root(attached, callback);
    GcRoot term(attached, make_term(state, registry_value, {TypeTerm::Kind::name, name, {}, where},
                                    1, 1, name.size(), where));
    GcRoot record(attached, attached.make_table());
    Table& fields = *table_of(record.value());
    fields.raw_set_int(1, term.value(), where);
    fields.raw_set_int(2, callback_root.value(), where);
    names(registry_value).raw_set(Value(name), record.value(), where);
    return term.value();
}

inline bool is_builtin(std::string_view name) noexcept {
    constexpr std::string_view builtins[] = {"Any", "Never", "Unknown", "Nil", "Boolean",
        "Int64", "Float64", "Number", "String", "Table", "Function", "Callable", "Closure",
        "Thread", "Userdata"};
    for (const auto builtin : builtins)
        if (builtin == name) return true;
    return false;
}

template <TypeTerm::Kind Kind>
inline Value combine(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view fn = Kind == TypeTerm::Kind::union_ ? "typing.join"
        : Kind == TypeTerm::Kind::intersection ? "typing.meet" : "typing.arrow";
    const auto& lhs = check_term(state, args, 0, fn, where);
    const auto& rhs = check_term(state, args, 1, fn, where);
    const std::size_t depth = 1 + std::max(lhs.depth, rhs.depth);
    const std::size_t max_nodes = state.limits().tokens;
    // Keep host recursion bounded even if an embedder supplies a larger limit.
    if (lhs.nodes >= max_nodes || rhs.nodes >= max_nodes - lhs.nodes ||
        depth > std::min(state.limits().nesting, Limits{}.nesting))
        raise(ErrorKind::limit, where, "typing: type term exceeds the size or nesting limit");
    constexpr std::size_t child_bytes = 2 * sizeof(TypeTerm);
    const std::size_t budget = state.account().budget();
    if (child_bytes > budget || lhs.bytes > budget - child_bytes ||
        rhs.bytes > budget - child_bytes - lhs.bytes)
        raise(ErrorKind::out_of_memory, where, "typing: type term exceeds the allocation budget");
    const std::size_t bytes = child_bytes + lhs.bytes + rhs.bytes;
    if (!state.account().fits(bytes))
        raise(ErrorKind::out_of_memory, where, "typing: type term exceeds the remaining budget");
    TypeTerm term{Kind, {}, {}, where};
    term.children.reserve(2);
    term.children.push_back(lhs.term);
    term.children.push_back(rhs.term);
    return make_term(state, registry(state, where), std::move(term), 1 + lhs.nodes + rhs.nodes,
                     depth, bytes, where);
}

}  // namespace detail

inline Value new_term(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view fn = "typing.NewTerm";
    const std::string& name = detail::check_name(state, args, fn, where);
    const Value& callback = detail::lua::arg(args, 1);
    if (!callback.is_nil() && !is_function(callback))
        detail::lua::type_error(where, fn, 2, "function", detail::lua::arg_type(args, 1));
    const Value registry = detail::registry(state, where);
    if (const Table* existing = table_of(detail::names(registry).raw_get(Value(name)))) {
        if (!callback.is_nil())
            detail::lua::arg_error(where, fn, 1, "type name is already registered");
        return existing->raw_get_int(1);
    }
    if (!callback.is_nil() && detail::is_builtin(name))
        detail::lua::arg_error(where, fn, 1, "cannot attach a callback to a built-in type");
    return detail::intern(state, registry, name, callback, where);
}

inline Value lookup(State& state, std::span<const Value> args, Span where) {
    const std::string& name = detail::check_name(state, args, "typing.lookup", where);
    const Value registry = detail::registry(state, where);
    if (const Table* existing = table_of(detail::names(registry).raw_get(Value(name))))
        return existing->raw_get_int(1);
    if (!detail::is_builtin(name)) return {};
    return detail::intern(state, registry, name, {}, where);
}

inline Value is_subtype(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view fn = "typing.is_subtype";
    const TypeTerm& lhs = detail::check_term(state, args, 0, fn, where).term;
    const TypeTerm& rhs = detail::check_term(state, args, 1, fn, where).term;
    return Value(ccamr::typing::is_subtype(lhs, rhs));
}

inline ValueList call(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view fn = "typing.call";
    const TypeTerm& term = detail::check_term(state, args, 0, fn, where).term;
    const Value registry = detail::registry(state, where);
    const Table* record = term.kind == TypeTerm::Kind::name
        ? table_of(detail::names(registry).raw_get(Value(term.name))) : nullptr;
    const Value callback = record == nullptr ? Value() : record->raw_get_int(2);
    if (callback.is_nil()) detail::lua::arg_error(where, fn, 1, "type term has no callback");
    GcHeap& heap = detail::heap(state, where);
    GcRoot callback_root(heap, callback);
    GcRootScope args_roots(heap, args.data(), args.size());
    return native_seams::call_value(state, callback_root.value(),
                                    {args.data() + 1, args.size() - 1}, where);
}

inline std::size_t register_library(State& state) {
    static constexpr struct {
        const char* name;
        NativeFn fn;
    } entries[] = {
        {"typing.NewTerm", &new_term}, {"typing.lookup", &lookup},
        {"typing.join", &detail::combine<TypeTerm::Kind::union_>},
        {"typing.meet", &detail::combine<TypeTerm::Kind::intersection>},
        {"typing.arrow", &detail::combine<TypeTerm::Kind::arrow>},
        {"typing.is_subtype", &is_subtype},
        {"typing.call", [](State& s, std::span<const Value> args, Span where) {
            const ValueList results = call(s, args, where);
            return results.empty() ? Value() : results.front();
        }},
    };
    std::size_t added = 0;
    for (const auto& entry : entries)
        if (state.register_function(entry.name, entry.fn)) ++added;
    state.register_multi_function("typing.call", &call);
    return added;
}

}  // namespace ccamr::stdlib::typing
