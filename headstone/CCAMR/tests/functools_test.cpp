/// @file functools_test.cpp
/// @implstring Direct tests for the `functools` library against a bare `State`:
/// the object model is a real `GcHeap`, table storage is the documented
/// `__ccamr.table.*` seam, and the callback seam is a trivial
/// `__ccamr.native.call` that dispatches on `FunctionPrototype::registered_name`.
/// No VM, no `stdlib_csp.hpp`: the parallel variants are exercised through a
/// stub `__ccamr.csp.parallel_map` seam, and their sequential fallback is
/// checked when that seam is absent. Standalone; plain checks, no framework.
#include "ccamr/callframe.hpp"
#include "ccamr/gc.hpp"
#include "ccamr/object.hpp"
#include "ccamr/state.hpp"
#include "ccamr/stdlib_functools.hpp"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,         \
                         __LINE__, #condition);                                 \
            ++failures;                                                         \
        }                                                                       \
    } while (0)

using namespace ccamr;
using namespace ccamr::stdlib::functools;

std::int64_t as_int(const Value& value) {
    const std::int64_t* number = value.as_integer();
    return number == nullptr ? std::int64_t{-1} : *number;
}

/// Observation slot for the stub parallel seam (tests are single-threaded).
struct ParallelProbe {
    std::int64_t workers = -1;
    bool ordered = true;
    int calls = 0;
};
ParallelProbe* g_probe = nullptr;

/// A bare State with a real heap and the documented seams installed.
struct Fixture {
    GcHeap heap;
    State state;
    std::vector<std::shared_ptr<FunctionPrototype>> prototypes;
    std::vector<std::unique_ptr<GcRoot>> roots;
    std::unique_ptr<GcRoot> globals_root;

    Fixture(bool tables, bool call_seam, bool metatable, bool parallel) {
        GcLimits limits;
        limits.allocation_threshold = std::size_t{1} << 30;  // no automatic collection
        heap.set_limits(limits);
        state.attach_gc_heap(&heap);
        if (tables) install_table_seams();
        if (call_seam) install_call_seam();
        if (metatable) install_metatable_seam();
        if (parallel) install_parallel_seam();
    }

    void install_table_seams() {
        state.register_function("__ccamr.table.new",
                                [](State& st, std::span<const Value>, Span where) -> Value {
            GcHeap* heap = st.gc_heap();
            if (heap == nullptr) raise(ErrorKind::runtime, where, "table.new: no heap");
            return heap->make_table();
        });
        state.register_function("__ccamr.table.get",
                                [](State&, std::span<const Value> a, Span where) -> Value {
            Table* table = a.empty() ? nullptr : table_of(a[0]);
            if (table == nullptr) raise(ErrorKind::runtime, where, "table.get: not a table");
            return table->raw_get(a.size() > 1 ? a[1] : Value());
        });
        state.register_function("__ccamr.table.set",
                                [](State&, std::span<const Value> a, Span where) -> Value {
            Table* table = a.empty() ? nullptr : table_of(a[0]);
            if (table == nullptr) raise(ErrorKind::runtime, where, "table.set: not a table");
            table->raw_set(a.size() > 1 ? a[1] : Value(),
                           a.size() > 2 ? a[2] : Value(), where);
            return a.size() > 2 ? a[2] : Value();
        });
        state.register_function("__ccamr.table.len",
                                [](State&, std::span<const Value> a, Span where) -> Value {
            Table* table = a.empty() ? nullptr : table_of(a[0]);
            if (table == nullptr) raise(ErrorKind::runtime, where, "table.len: not a table");
            return Value(static_cast<std::int64_t>(table->raw_len(where)));
        });
        state.register_function("__ccamr.table.next",
                                [](State&, std::span<const Value> a, Span where) -> Value {
            Table* table = a.empty() ? nullptr : table_of(a[0]);
            if (table == nullptr) raise(ErrorKind::runtime, where, "table.next: not a table");
            Value key;
            Value value;
            if (!table->next(a.size() > 1 ? a[1] : Value(), key, value, where)) return Value();
            return key;
        });
    }

    /// Trivial callable seam: the function value's registered name selects a
    /// fixed C behaviour. `spread`/`pair` prove multi-result forwarding.
    void install_call_seam() {
        state.register_multi_function("__ccamr.native.call",
                                      [](State& st, std::span<const Value> a,
                                         Span where) -> ValueList {
            if (a.empty()) raise(ErrorKind::invalid_argument, where, "call: function expected");
            FunctionObject* function = as_function_object(a[0]);
            if (function == nullptr || function->prototype == nullptr)
                raise(ErrorKind::runtime, where, "call: not a function value");
            const std::string& name = function->prototype->registered_name;
            const std::span<const Value> rest(a.data() + 1, a.size() - 1);
            const auto argument = [&](std::size_t i) {
                return i < rest.size() ? rest[i] : Value();
            };
            if (name == "add")
                return ValueList{Value(as_int(argument(0)) + as_int(argument(1)))};
            if (name == "sub")
                return ValueList{Value(as_int(argument(0)) - as_int(argument(1)))};
            if (name == "mul")
                return ValueList{Value(as_int(argument(0)) * as_int(argument(1)))};
            if (name == "inc") return ValueList{Value(as_int(argument(0)) + 1)};
            if (name == "dbl") return ValueList{Value(as_int(argument(0)) * 2)};
            if (name == "even") return ValueList{Value(as_int(argument(0)) % 2 == 0)};
            if (name == "spread") {
                ValueList out;
                for (const Value& value : rest) out.push_back(value);
                return out;
            }
            if (name == "pair") return ValueList{argument(0), argument(1)};
            if (name == "functools.call") {
                ResultList out;
                if (!dispatch("functools.call", st, rest, where, out))
                    raise(ErrorKind::runtime, where, "call: functools.call missing");
                return ValueList(std::move(out));
            }
            raise(ErrorKind::runtime, where, "call: unknown test function '" + name + "'");
        });
    }

    void install_metatable_seam() {
        state.register_function("__ccamr.metamethod.set",
                                [](State&, std::span<const Value> a, Span where) -> Value {
            Object* object = a.empty() ? nullptr : a[0].as_object();
            if (object == nullptr) raise(ErrorKind::runtime, where, "setmetatable: not an object");
            object->set_metatable(a.size() > 1 ? a[1] : Value());
            return Value(true);
        });
    }

    /// Stub of the csp contract: records the forwarded controls and returns a
    /// packed list of `value * 100`, proving the seam's result is used.
    void install_parallel_seam() {
        state.register_multi_function("__ccamr.csp.parallel_map",
                                      [](State& st, std::span<const Value> a,
                                         Span where) -> ValueList {
            if (a.size() < 4) raise(ErrorKind::invalid_argument, where, "parallel_map: arity");
            if (g_probe != nullptr) {
                g_probe->workers = as_int(a[2]);
                g_probe->ordered = a[3].truthy();
                ++g_probe->calls;
            }
            GcHeap* heap = st.gc_heap();
            if (heap == nullptr) raise(ErrorKind::runtime, where, "parallel_map: no heap");
            Value out = heap->make_table();
            Table* table = table_of(out);
            Table* items = table_of(a[1]);
            std::int64_t count = 0;
            if (items != nullptr) {
                for (std::int64_t index = 1;; ++index) {
                    const Value item = items->raw_get_int(index);
                    if (item.is_nil()) break;
                    table->raw_set_int(++count, Value(as_int(item) * 100));
                }
            }
            table->raw_set(Value("n"), Value(count));
            return ValueList{out};
        });
    }

    Value make_fn(const char* name) {
        Value value = heap.make_function();
        auto prototype = std::make_shared<FunctionPrototype>();
        prototype->registered_name = name;
        prototype->name = prototype->registered_name.c_str();
        FunctionObject* function = as_function_object(value);
        function->owned_prototype = prototype;
        function->prototype = prototype.get();
        prototypes.push_back(std::move(prototype));
        return value;
    }

    /// A rooted test function value; the root keeps it alive across the
    /// allocations the tests perform between calls.
    Value fn(const char* name) {
        Value value = make_fn(name);
        roots.push_back(std::make_unique<GcRoot>(heap, value));
        return value;
    }

    Value list(std::initializer_list<Value> values) {
        Value table_value = heap.make_table();
        Table* table = table_of(table_value);
        std::int64_t index = 1;
        for (const Value& value : values) table->raw_set_int(index++, value);
        table->raw_set(Value("n"), Value(index - 1));
        return table_value;
    }

    Value list_with_length(std::initializer_list<Value> values, std::int64_t length) {
        Value table_value = list(values);
        table_of(table_value)->raw_set(Value("n"), Value(length));
        return table_value;
    }

    /// Attach a globals table holding `functools.call`, so the callable-table
    /// factories can resolve their trampoline.
    void attach_functools_globals() {
        Value globals = heap.make_table();
        Value namespace_table = heap.make_table();
        table_of(globals)->raw_set(Value("functools"), namespace_table);
        table_of(namespace_table)->raw_set(Value("call"), make_fn("functools.call"));
        state.attach_globals(globals);
        globals_root = std::make_unique<GcRoot>(heap, globals);
    }

    ResultList call(const char* name, std::initializer_list<Value> arguments) {
        std::vector<Value> owned(arguments);
        ResultList out;
        if (!dispatch(name, state, std::span<const Value>(owned.data(), owned.size()), Span{},
                      out))
            throw Error(Span{}, std::string("unknown functools function: ") + name);
        return out;
    }
};

void check_list(const Value& value, std::initializer_list<std::int64_t> expected) {
    Table* table = table_of(value);
    CHECK(table != nullptr);
    if (table == nullptr) return;
    CHECK(as_int(table->raw_get(Value("n"))) == static_cast<std::int64_t>(expected.size()));
    std::int64_t index = 1;
    for (const std::int64_t want : expected) CHECK(as_int(table->raw_get_int(index++)) == want);
}

enum class Expect { any, unsupported, limit };

template <class Fn>
bool raises(Expect expected, Fn fn) {
    try {
        fn();
    } catch (const StateError& error) {
        if (expected == Expect::any) return true;
        if (expected == Expect::unsupported) return error.kind() == ErrorKind::unsupported;
        return error.kind() == ErrorKind::limit;
    } catch (const Error&) {
        return expected == Expect::any;
    } catch (...) {
        return false;
    }
    return false;
}

// --- sequential operations -------------------------------------------------

void test_registration() {
    Fixture fixture(true, true, true, false);
    const std::size_t added = register_library(fixture.state);
    CHECK(added == 17);
    CHECK(register_library(fixture.state) == 0);
    for (const char* name : {"functools.map", "functools.apply", "functools.lfold",
                             "functools.rfold", "functools.filter", "functools.reduce",
                             "functools.zip", "functools.compose", "functools.partial",
                             "functools.identity", "functools.const", "functools.curry",
                             "functools.each", "functools.foreach", "functools.call",
                             "functools.pmap", "functools.pmap_unordered"}) {
        CHECK(fixture.state.find_function(name) != nullptr);
        CHECK(fixture.state.find_multi_function(name) != nullptr);
    }
    ResultList out;
    CHECK(!dispatch("functools.nope", fixture.state, std::span<const Value>(), Span{}, out));
}

void test_map_filter() {
    Fixture fixture(true, true, true, false);
    register_library(fixture.state);
    const Value dbl = fixture.fn("dbl");
    const Value even = fixture.fn("even");
    check_list(fixture.call("functools.map", {dbl, fixture.list({1, 2, 3})})[0], {2, 4, 6});
    // An explicit `n` bounds the walk, as in table.pack.
    check_list(fixture.call("functools.map", {dbl, fixture.list_with_length({1, 2, 3}, 2)})[0],
               {2, 4});
    check_list(fixture.call("functools.map", {dbl, fixture.list({})})[0], {});
    check_list(fixture.call("functools.filter", {even, fixture.list({1, 2, 3, 4})})[0], {2, 4});
    // The predicate result is used for truthiness only; the element is kept.
    check_list(fixture.call("functools.filter", {fixture.fn("inc"),
                                                 fixture.list({0, 1, 2})})[0],
               {0, 1, 2});
}

void test_apply_and_identity() {
    Fixture fixture(true, true, true, false);
    register_library(fixture.state);
    ResultList applied = fixture.call("functools.apply", {fixture.fn("add"), fixture.list({4, 5})});
    CHECK(applied.size() == 1 && as_int(applied[0]) == 9);
    // apply forwards every result of the callback.
    ResultList spread =
        fixture.call("functools.apply", {fixture.fn("spread"), fixture.list({7, 8, 9})});
    CHECK(spread.size() == 3);
    CHECK(as_int(spread[0]) == 7 && as_int(spread[1]) == 8 && as_int(spread[2]) == 9);
    ResultList identity = fixture.call("functools.identity", {Value(1), Value("two"), Value()});
    CHECK(identity.size() == 3);
    CHECK(as_int(identity[0]) == 1);
    CHECK(identity[1].as_string() != nullptr && *identity[1].as_string() == "two");
    CHECK(identity[2].is_nil());
}

void test_folds() {
    Fixture fixture(true, true, true, false);
    register_library(fixture.state);
    const Value sub = fixture.fn("sub");
    const Value list = fixture.list({1, 2, 3});
    CHECK(as_int(fixture.call("functools.lfold", {sub, list, Value(10)})[0]) == 4);
    // rfold calls fn(item, accumulator) from the right: 1-(2-(3-10)) == -8.
    CHECK(as_int(fixture.call("functools.rfold", {sub, list, Value(10)})[0]) == -8);
    CHECK(as_int(fixture.call("functools.reduce", {sub, list, Value(10)})[0]) == 4);
    // Unseeded reduce starts from the first element.
    CHECK(as_int(fixture.call("functools.reduce", {sub, list})[0]) == -4);
    // An explicit nil is a valid seed.
    ResultList seeded =
        fixture.call("functools.reduce", {fixture.fn("spread"), fixture.list({}), Value()});
    CHECK(seeded.size() == 1 && seeded[0].is_nil());
}

void test_zip_and_each() {
    Fixture fixture(true, true, true, false);
    register_library(fixture.state);
    ResultList zipped = fixture.call("functools.zip", {fixture.list({1, 2, 3}),
                                                       fixture.list({10, 20})});
    CHECK(zipped.size() == 1);
    Table* outer = table_of(zipped[0]);
    CHECK(outer != nullptr);
    if (outer != nullptr) {
        CHECK(as_int(outer->raw_get(Value("n"))) == 2);
        check_list(outer->raw_get_int(1), {1, 10});
        check_list(outer->raw_get_int(2), {2, 20});
    }
    // each/foreach return no results and visit (item, index).
    for (const char* name : {"functools.each", "functools.foreach"}) {
        CHECK(fixture.call(name, {fixture.fn("dbl"), fixture.list({1, 2, 3})}).empty());
    }
}

void test_argument_errors() {
    Fixture fixture(true, true, true, false);
    register_library(fixture.state);
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.map", {Value(42), fixture.list({1})});
    }));
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.map", {fixture.fn("dbl"), Value(42)});
    }));
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.lfold", {fixture.fn("add"), fixture.list({1})});
    }));
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.reduce", {fixture.fn("add"), fixture.list({})});
    }));
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.zip", {});
    }));
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.curry", {fixture.fn("add")});
    }));
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.curry", {fixture.fn("add"), Value(0)});
    }));
    // A negative `n` is a runtime error, not a silently empty list.
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.map", {fixture.fn("dbl"), fixture.list_with_length({1}, -1)});
    }));
    // A list longer than the instruction budget is refused up front.
    CHECK(raises(Expect::limit, [&] {
        fixture.call("functools.map", {fixture.fn("dbl"),
                                       fixture.list_with_length({1}, 200000)});
    }));
}

void test_missing_seams() {
    // No callback seam: the call is explicitly unsupported, never a silent nil.
    {
        Fixture fixture(true, false, true, false);
        register_library(fixture.state);
        CHECK(raises(Expect::unsupported, [&] {
            fixture.call("functools.map", {fixture.fn("dbl"), fixture.list({1})});
        }));
    }
    // No table storage: the list cannot even be read.
    {
        Fixture fixture(false, true, true, false);
        register_library(fixture.state);
        CHECK(raises(Expect::unsupported, [&] {
            fixture.call("functools.map", {fixture.fn("dbl"), fixture.list({1})});
        }));
    }
}

// --- callable tables -------------------------------------------------------

void test_callable_tables() {
    Fixture fixture(true, true, true, false);
    register_library(fixture.state);
    fixture.attach_functools_globals();

    const Value add = fixture.fn("add");
    const Value inc = fixture.fn("inc");
    const Value dbl = fixture.fn("dbl");
    const Value spread = fixture.fn("spread");
    const Value pair = fixture.fn("pair");

    // partial(add, 5)(7) == 12
    ResultList partial = fixture.call("functools.partial", {add, Value(5)});
    CHECK(partial.size() == 1);
    CHECK(std::string_view(partial[0].type()) == "table");
    Object* object = partial[0].as_object();
    CHECK(object != nullptr);
    if (object != nullptr) {
        Table* metatable = table_of(object->metatable());
        CHECK(metatable != nullptr);
        if (metatable != nullptr) {
            FunctionObject* handler = as_function_object(metatable->raw_get(Value("__call")));
            CHECK(handler != nullptr);
            if (handler != nullptr)
                CHECK(handler->prototype->registered_name == "functools.call");
        }
    }
    ResultList applied = fixture.call("functools.call", {partial[0], Value(7)});
    CHECK(applied.size() == 1 && as_int(applied[0]) == 12);

    // compose(inc, dbl)(3) == inc(dbl(3)) == 7, right to left.
    ResultList composed = fixture.call("functools.compose", {inc, dbl});
    CHECK(composed.size() == 1);
    CHECK(as_int(fixture.call("functools.call", {composed[0], Value(3)})[0]) == 7);
    // Multi-results flow through every stage.
    ResultList multi = fixture.call("functools.compose", {spread, pair});
    ResultList forwarded = fixture.call("functools.call", {multi[0], Value(1), Value(2)});
    CHECK(forwarded.size() == 2);
    CHECK(as_int(forwarded[0]) == 1 && as_int(forwarded[1]) == 2);

    // curry(add, 2)(3) is still a callable; (3)(4) == 7.
    ResultList curried = fixture.call("functools.curry", {add, Value(2)});
    CHECK(curried.size() == 1);
    ResultList step = fixture.call("functools.call", {curried[0], Value(3)});
    CHECK(step.size() == 1 && std::string_view(step[0].type()) == "table");
    CHECK(as_int(fixture.call("functools.call", {step[0], Value(4)})[0]) == 7);

    // const ignores its arguments.
    ResultList constant = fixture.call("functools.const", {Value("fixed")});
    ResultList constant_result = fixture.call("functools.call", {constant[0], Value(1), Value(2)});
    CHECK(constant_result.size() == 1);
    CHECK(constant_result[0].as_string() != nullptr &&
          *constant_result[0].as_string() == "fixed");

    // A table that is not a functools callable is an argument error.
    CHECK(raises(Expect::any, [&] {
        fixture.call("functools.call", {fixture.list({1}), Value(1)});
    }));

    // Without an attached globals table the factories are explicitly
    // unsupported: a pure library cannot fabricate a function value.
    Fixture bare(true, true, true, false);
    register_library(bare.state);
    CHECK(raises(Expect::unsupported, [&] {
        bare.call("functools.partial", {bare.fn("add"), Value(1)});
    }));
}

// --- parallel variants -----------------------------------------------------

void test_parallel_variants() {
    // With the csp seam the mapping is delegated and the controls forwarded.
    {
        Fixture fixture(true, true, true, true);
        register_library(fixture.state);
        ParallelProbe probe;
        g_probe = &probe;
        check_list(fixture.call("functools.pmap", {fixture.fn("dbl"), fixture.list({1, 2, 3}),
                                                   Value(4)})[0],
                   {100, 200, 300});
        CHECK(probe.calls == 1);
        CHECK(probe.workers == 4);
        CHECK(probe.ordered);
        check_list(fixture.call("functools.pmap_unordered",
                                {fixture.fn("dbl"), fixture.list({1, 2})})[0],
                   {100, 200});
        CHECK(probe.calls == 2);
        CHECK(probe.workers == 0);
        CHECK(!probe.ordered);
        g_probe = nullptr;
        CHECK(raises(Expect::any, [&] {
            fixture.call("functools.pmap", {fixture.fn("dbl"), fixture.list({1}), Value(-1)});
        }));
    }
    // Without the seam the variants are exactly `map` (documented fallback).
    {
        Fixture fixture(true, true, true, false);
        register_library(fixture.state);
        const Value dbl = fixture.fn("dbl");
        const Value list = fixture.list({1, 2, 3});
        check_list(fixture.call("functools.pmap", {dbl, list})[0], {2, 4, 6});
        check_list(fixture.call("functools.pmap_unordered", {dbl, list})[0], {2, 4, 6});
    }
    // The seam's contract is enforced: one packed list, not several results.
    {
        Fixture fixture(true, true, true, false);
        register_library(fixture.state);
        fixture.state.register_multi_function("__ccamr.csp.parallel_map",
                                              [](State&, std::span<const Value>,
                                                 Span) -> ValueList { return ValueList(); });
        CHECK(raises(Expect::any, [&] {
            fixture.call("functools.pmap", {fixture.fn("dbl"), fixture.list({1})});
        }));
    }
}

}  // namespace

int main() {
    test_registration();
    test_map_filter();
    test_apply_and_identity();
    test_folds();
    test_zip_and_each();
    test_argument_errors();
    test_missing_seams();
    test_callable_tables();
    test_parallel_variants();
    if (failures != 0) {
        std::fprintf(stderr, "%d functools check(s) failed\n", failures);
        return 1;
    }
    std::printf("functools tests passed\n");
    return 0;
}
