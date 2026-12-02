// ccamr table and metamethod tests. Standalone, no framework: exits non-zero
// on the first failed expectation.
#include "ccamr/metamethod.hpp"
#include "ccamr/table.hpp"

#include <cassert>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ccamr {

// Test-only completion of the forward declaration from value.hpp. In the real
// library object.hpp owns this definition; the dispatch layer only ever sees
// `Object*` and asks MetamethodHost::as_table to interpret it.
struct Object {
    enum class Kind { table, function, userdata };
    Kind kind = Kind::table;
    Table table;
    std::string name;

    explicit Object(Kind k = Kind::table, TableLimits limits = {})
        : kind(k), table(limits) {}
};

}  // namespace ccamr

namespace {

using namespace ccamr;

struct StubHost : MetamethodHost {
    using Fn = std::function<Value(const std::vector<Value>&)>;
    struct FnEntry {
        Object* object;
        Fn fn;
    };

    std::vector<std::unique_ptr<Object>> owned;
    std::vector<FnEntry> functions;
    std::vector<std::string> log;

    std::string describe(const Value& v) const {
        if (Object* o = v.as_object())
            return o->name.empty() ? std::string("<object>") : o->name;
        if (const std::string* s = v.as_string()) return "\"" + *s + "\"";
        std::string text;
        if (value_tostring(v, text)) return text;
        return v.type();
    }

    std::string format_args(std::span<const Value> args) const {
        std::string out = "(";
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (i != 0) out += ", ";
            out += describe(args[i]);
        }
        out += ")";
        return out;
    }

    Value call(const Value& fn, std::span<const Value> args, Span) override {
        Object* object = fn.as_object();
        const std::string label = object != nullptr && !object->name.empty()
                                      ? object->name
                                      : std::string("<callable>");
        log.push_back(label + format_args(args));
        for (const FnEntry& entry : functions) {
            if (entry.object != object) continue;
            return entry.fn(std::vector<Value>(args.begin(), args.end()));
        }
        throw Error(Span{}, "attempt to call a non-function");
    }

    Table* as_table(const Value& v) override {
        Object* object = v.as_object();
        if (object == nullptr || object->kind != Object::Kind::table) return nullptr;
        return &object->table;
    }

    bool is_callable(const Value& v) const override {
        Object* object = v.as_object();
        return object != nullptr && object->kind == Object::Kind::function;
    }

    std::string object_identity(const Value& v) const override {
        Object* object = v.as_object();
        return object != nullptr && !object->name.empty() ? object->name
                                                          : std::string(v.type()) + ": ?";
    }

    Object* make_object(Object::Kind kind, const char* name, TableLimits limits = {}) {
        owned.push_back(std::unique_ptr<Object>(new Object(kind, limits)));
        Object* object = owned.back().get();
        object->name = name;
        return object;
    }

    Object* make_table(const char* name, TableLimits limits = {}) {
        return make_object(Object::Kind::table, name, limits);
    }

    Object* make_function(const char* name, Fn fn) {
        Object* object = make_object(Object::Kind::function, name);
        functions.push_back(FnEntry{object, std::move(fn)});
        return object;
    }
};

[[maybe_unused]] Object* obj_of(const Value& v) { return v.as_object(); }

Value table_value(Object* object) { return Value(object); }

[[maybe_unused]] void set_field(Table& table, const char* key, Object* fn) {
    table.raw_set(Value(key), Value(fn));
}

[[maybe_unused]] Table* table_ptr(StubHost& host, Object* object) {
    Table* table = host.as_table(table_value(object));
    assert(table != nullptr);
    return table;
}

std::vector<Value> keys_of(const Table& table) { return table.keys(); }

bool same(const Value& a, const Value& b) { return raw_equal(a, b); }

void test_growth_and_transitions() {
    Table t;
    assert(t.raw_len() == 0 && t.size() == 0 && t.array_size() == 0);
    t.raw_set_int(1, Value(10));
    t.raw_set_int(2, Value(20));
    t.raw_set_int(3, Value(30));
    assert(t.array_size() == 3 && t.hash_size() == 0 && t.raw_len() == 3);
    assert(t.size() == 3 && same(t.raw_get_int(2), Value(20)));

    // Deleting leaves a hole in the array part; # may return any border.
    t.raw_set_int(2, Value());
    assert(t.size() == 2 && t.array_size() == 3 && t.raw_len() == 3);
    assert(t.raw_get_int(2).is_nil());

    // A non-contiguous integer key starts in the hash part.
    t.raw_set_int(5, Value(50));
    assert(t.array_size() == 3 && t.hash_size() == 1);
    // Filling the next slot extends the array; the outer key stays hashed.
    t.raw_set_int(4, Value(40));
    assert(t.array_size() == 4 && t.hash_size() == 1 && t.raw_len() == 5);
    // Growing over the hashed key migrates it and count stays exact.
    t.raw_set_int(5, Value(55));
    assert(t.array_size() == 5 && t.hash_size() == 0);
    assert(t.size() == 4);
    assert(same(t.raw_get_int(5), Value(55)));
    assert(t.memory_bytes() > 0);

    t.clear();
    assert(t.size() == 0 && t.raw_len() == 0 && t.array_size() == 0);
}

void test_key_equality() {
    Table t;
    t.raw_set(Value("x"), Value(1));
    t.raw_set(Value(true), Value(2));
    t.raw_set_int(10, Value(3));
    assert(t.array_size() == 0 && t.hash_size() == 3);
    assert(same(t.raw_get(Value("x")), Value(1)));
    assert(same(t.raw_get(Value(true)), Value(2)));
    assert(same(t.raw_get_int(10), Value(3)));

    // Integer/float unification, including -0.0 and values sent as float.
    Table u;
    u.raw_set_int(1, Value("one"));
    assert(same(u.raw_get(Value(1.0)), Value("one")));
    u.raw_set(Value(2.0), Value("two"));
    assert(same(u.raw_get_int(2), Value("two")) && u.array_size() == 2);
    u.raw_set(Value(-0.0), Value("zero"));
    assert(same(u.raw_get_int(0), Value("zero")));

    // A huge sparse float key is a hash key and still findable.
    const Value big(1e300);
    u.raw_set(big, Value("big"));
    assert(same(u.raw_get(big), Value("big")));
    assert(u.raw_get(Value(0.5)).is_nil());

    // NaN and nil are never valid keys for writes; reads are nil.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    assert(u.raw_get(Value(nan)).is_nil());
    assert(u.raw_get(Value()).is_nil());
    bool threw = false;
    try { u.raw_set(Value(nan), Value(1)); } catch (const Error&) { threw = true; }
    assert(threw);
    threw = false;
    try { u.raw_set(Value(), Value(1)); } catch (const Error&) { threw = true; }
    assert(threw);

    // Object keys compare by identity.
    Table o;
    int a = 0, b = 0;
    Object* oa = reinterpret_cast<Object*>(&a);
    Object* ob = reinterpret_cast<Object*>(&b);
    o.raw_set(Value(oa), Value("a"));
    assert(same(o.raw_get(Value(oa)), Value("a")));
    assert(o.raw_get(Value(ob)).is_nil());
}

void test_length_borders() {
    Table t;
    t.raw_set_int(1000, Value(1));
    assert(t.raw_len() == 0);  // sparse high key is not a border from 0

    t.raw_set_int(1, Value(1));
    t.raw_set_int(3, Value(3));
    assert(t.raw_len() == 1);  // t[1] ~= nil, t[2] == nil
    t.raw_set_int(2, Value(2));  // extends array and migrates t[3]
    // t[2] extended only to 2; t[3] is still hashed, which is a valid border.
    assert(t.array_size() == 2 && t.hash_size() == 2);  // 1000 and 3 stay hashed
    assert(t.raw_len() == 3);

    for (int i = 1; i <= 6; ++i) t.raw_set_int(i, Value(i));
    assert(t.raw_len() == 6);
    t.raw_set_int(6, Value());
    assert(t.raw_len() == 5);

    // A hole below a full tail still yields a valid border (the tail).
    Table holes;
    for (int i = 1; i <= 4; ++i) holes.raw_set_int(i, Value(i));
    holes.raw_set_int(3, Value());
    assert(holes.raw_len() == 4);
    assert(holes.raw_get_int(3).is_nil());
}

void test_iteration() {
    Table t;
    t.raw_set(Value("x"), Value(1));
    t.raw_set(Value(true), Value(2));
    t.raw_set_int(10, Value(3));
    t.raw_set(Value("x"), Value(4));  // update preserves order
    const std::vector<Value> k = keys_of(t);
    assert(k.size() == 3);
    assert(same(k[0], Value("x")) && same(k[1], Value(true)) && same(k[2], Value(10)));

    Value key, value;
    bool more = t.next(Value(), key, value);
    assert(more && same(key, Value("x")) && same(value, Value(4)));
    more = t.next(key, key, value);
    assert(more && same(key, Value(true)));
    more = t.next(key, key, value);
    assert(more && same(key, Value(10)));
    more = t.next(key, key, value);
    assert(!more);

    bool threw = false;
    try { t.next(Value("missing"), key, value); } catch (const Error&) { threw = true; }
    assert(threw);

    // Array slots come first, then hash insertion order.
    Table order;
    order.raw_set(Value("a"), Value(1));
    order.raw_set_int(1, Value(1));
    order.raw_set_int(2, Value(2));
    order.raw_set(Value("b"), Value(2));
    const std::vector<Value> k2 = keys_of(order);
    assert(k2.size() == 4);
    assert(same(k2[0], Value(1)) && same(k2[1], Value(2)));
    assert(same(k2[2], Value("a")) && same(k2[3], Value("b")));
}

void test_limits() {
    TableLimits limits;
    limits.max_entries = 4;
    limits.max_bytes = 1u << 20;
    Table t(limits);
    t.raw_set(Value("a"), Value(1));
    t.raw_set(Value("b"), Value(2));
    t.raw_set(Value("c"), Value(3));
    t.raw_set(Value("d"), Value(4));
    bool threw = false;
    try { t.raw_set(Value("e"), Value(5)); } catch (const Error& e) {
        threw = e.category() == ErrorCategory::limit;
    }
    assert(threw);

    TableLimits tiny;
    tiny.max_entries = 100;
    tiny.max_bytes = 1;
    Table m(tiny);
    threw = false;
    try { m.raw_set(Value("key"), Value("value")); } catch (const Error&) { threw = true; }
    assert(threw);
}

void test_primitives() {
    Table t;
    t.raw_set_int(1, Value("a"));
    t.raw_set_int(2, Value(2));
    t.raw_set_int(3, Value(3.5));
    assert(table_concat(t, ",") == "a,2,3.5");
    assert(table_concat(t, "-", 2, 3) == "2-3.5");

    Table ins;
    table_insert(ins, Value("b"));
    table_insert(ins, 1, Value("a"));
    table_insert(ins, 3, Value("c"));
    assert(table_concat(ins, ",") == "a,b,c");
    bool threw = false;
    try { table_insert(ins, 5, Value("x")); } catch (const Error&) { threw = true; }
    assert(threw);
    assert(same(table_remove(ins, 2), Value("b")));
    assert(table_concat(ins, ",") == "a,c");
    threw = false;
    try { table_remove(ins, 9); } catch (const Error&) { threw = true; }
    assert(threw);

    Table move;
    for (int i = 1; i <= 4; ++i) move.raw_set_int(i, Value(i));
    table_move(move, 1, 3, 2);  // overlapping forward move
    assert(table_concat(move, ",") == "1,1,2,3");
    table_move(move, 2, 4, 1);  // overlapping backward move
    assert(table_concat(move, ",") == "1,2,3,3");

    Table sort;
    sort.raw_set_int(1, Value(3));
    sort.raw_set_int(2, Value(1));
    sort.raw_set_int(3, Value(2));
    table_sort(sort);
    assert(table_concat(sort, ",") == "1,2,3");
    table_sort(sort, [](const Value& a, const Value& b, void*) {
        return value_less(b, a);
    });
    assert(table_concat(sort, ",") == "3,2,1");
    threw = false;
    try {
        table_sort(sort, [](const Value&, const Value&, void*) { return true; });
    } catch (const Error&) { threw = true; }
    assert(threw);

    Table packed = table_pack({Value(10), Value(20), Value(30)});
    assert(same(packed.raw_get(Value("n")), Value(3)));
    assert(same(packed.raw_get_int(2), Value(20)));
    const std::vector<Value> out = table_unpack(packed);
    assert(out.size() == 3 && same(out[0], Value(10)) && same(out[2], Value(30)));
}

const std::string& last_log(const StubHost& host) {
    assert(!host.log.empty());
    return host.log.back();
}

void test_index_chain() {
    StubHost host;
    Object* base = host.make_table("base");
    table_ptr(host, base)->raw_set(Value("inherited"), Value(7));
    Object* child = host.make_table("child");
    Object* mt = host.make_table("mt");
    set_field(*table_ptr(host, mt), "__index", base);
    table_ptr(host, child)->set_metatable(Value(mt));

    assert(same(metamethod_get(host, table_value(child), Value("inherited")), Value(7)));
    assert(metamethod_get(host, table_value(child), Value("missing")).is_nil());
    assert(metamethod_get(host, table_value(child), Value("inherited")).is_integer());

    // A function __index is called as fn(object, key).
    Object* index_fn = host.make_function("index_fn", [](const std::vector<Value>& args) {
        return Value(std::string("got:") + *args[1].as_string());
    });
    table_ptr(host, mt)->raw_set(Value("__index"), Value(index_fn));
    assert(same(metamethod_get(host, table_value(child), Value("k")), Value("got:k")));
    assert(last_log(host) == "index_fn(child, \"k\")");

    // Table chain: child -> link -> base.
    Object* link = host.make_table("link");
    Object* link_mt = host.make_table("link_mt");
    set_field(*table_ptr(host, link_mt), "__index", base);
    table_ptr(host, link)->set_metatable(Value(link_mt));
    set_field(*table_ptr(host, mt), "__index", link);
    assert(same(metamethod_get(host, table_value(child), Value("inherited")), Value(7)));

    // A cycle is bounded, not infinite.
    Object* x = host.make_table("x");
    Object* y = host.make_table("y");
    Object* xmt = host.make_table("xmt");
    Object* ymt = host.make_table("ymt");
    set_field(*table_ptr(host, xmt), "__index", y);
    set_field(*table_ptr(host, ymt), "__index", x);
    table_ptr(host, x)->set_metatable(Value(xmt));
    table_ptr(host, y)->set_metatable(Value(ymt));
    bool threw = false;
    try {
        (void)metamethod_get(host, table_value(x), Value("k"), Span{}, 5);
    } catch (const Error& e) {
        threw = std::string(e.what()).find("chain too long") != std::string::npos;
    }
    assert(threw);

    // Indexing a non-table without __index raises.
    threw = false;
    try { (void)metamethod_get(host, Value(3), Value("k")); } catch (const Error&) { threw = true; }
    assert(threw);
}

void test_newindex() {
    StubHost host;
    Object* target = host.make_table("target");
    Object* mt = host.make_table("mt");
    Object* setter = host.make_function("setter", [](const std::vector<Value>&) { return Value(); });
    set_field(*table_ptr(host, mt), "__newindex", setter);
    table_ptr(host, target)->set_metatable(Value(mt));
    table_ptr(host, target)->raw_set(Value("existing"), Value(1));

    // Existing raw key: assigned directly, no metamethod.
    metamethod_set(host, table_value(target), Value("existing"), Value(2));
    assert(host.log.empty());
    assert(same(table_ptr(host, target)->raw_get(Value("existing")), Value(2)));

    // Missing key: function receives (table, key, value); raw stays absent.
    metamethod_set(host, table_value(target), Value("k"), Value(5));
    assert(last_log(host) == "setter(target, \"k\", 5)");
    assert(table_ptr(host, target)->raw_get(Value("k")).is_nil());

    // Table __newindex redirects to that table.
    Object* sink = host.make_table("sink");
    set_field(*table_ptr(host, mt), "__newindex", sink);
    metamethod_set(host, table_value(target), Value("q"), Value(9));
    assert(same(table_ptr(host, sink)->raw_get(Value("q")), Value(9)));

    bool threw = false;
    try { metamethod_set(host, Value(1), Value("k"), Value(1)); } catch (const Error&) { threw = true; }
    assert(threw);
}

void test_metatable_protection() {
    StubHost host;
    Object* object = host.make_table("object");
    Object* mt = host.make_table("mt");
    Object* replacement = host.make_table("replacement");
    assert(metamethod_set_metatable(host, table_value(object), Value(mt)));
    assert(same(metamethod_get_metatable(host, table_value(object)), Value(mt)));

    table_ptr(host, mt)->raw_set(Value("__metatable"), Value("locked"));
    assert(same(metamethod_get_metatable(host, table_value(object)), Value("locked")));
    assert(!metamethod_set_metatable(host, table_value(object), Value(replacement)));
    assert(same(table_ptr(host, object)->metatable(), Value(mt)));
}

void test_arithmetic_dispatch() {
    StubHost host;
    Object* a = host.make_table("A");
    Object* b = host.make_table("B");
    Object* add_a = host.make_function("addA", [](const std::vector<Value>&) { return Value(42); });
    Object* add_b = host.make_function("addB", [](const std::vector<Value>&) { return Value(99); });
    Object* unm_a = host.make_function("unmA", [](const std::vector<Value>&) { return Value(7); });
    Object* band_a = host.make_function("bandA", [](const std::vector<Value>&) { return Value(3); });
    Object* bnot_a = host.make_function("bnotA", [](const std::vector<Value>&) { return Value(4); });
    Object* mt_a = host.make_table("mtA");
    Object* mt_b = host.make_table("mtB");
    set_field(*table_ptr(host, mt_a), "__add", add_a);
    set_field(*table_ptr(host, mt_a), "__unm", unm_a);
    set_field(*table_ptr(host, mt_a), "__band", band_a);
    set_field(*table_ptr(host, mt_a), "__bnot", bnot_a);
    table_ptr(host, a)->set_metatable(Value(mt_a));

    assert(same(metamethod_arith(host, ArithOp::add, table_value(a), table_value(b)), Value(42)));
    assert(last_log(host) == "addA(A, B)");

    // Only the right operand has the metamethod: it still gets (a, b).
    set_field(*table_ptr(host, mt_b), "__add", add_b);
    table_ptr(host, b)->set_metatable(Value(mt_b));
    assert(same(metamethod_arith(host, ArithOp::add, table_value(a), table_value(b)), Value(42)));
    assert(last_log(host) == "addA(A, B)");
    // With only b's metamethod, b is called with left-to-right operand order.
    Object* c = host.make_table("C");
    Object* mt_c = host.make_table("mtC");
    set_field(*table_ptr(host, mt_c), "__add", add_b);
    table_ptr(host, c)->set_metatable(Value(mt_c));
    assert(same(metamethod_arith(host, ArithOp::add, table_value(c), table_value(b)), Value(99)));
    assert(last_log(host) == "addB(C, B)");

    // Unary metamethods receive the operand twice.
    assert(same(metamethod_arith(host, ArithOp::unm, table_value(a)), Value(7)));
    assert(last_log(host) == "unmA(A, A)");
    assert(same(metamethod_arith(host, ArithOp::bnot, table_value(a)), Value(4)));
    assert(last_log(host) == "bnotA(A, A)");

    // Raw numeric arithmetic never consults metamethods.
    assert(same(metamethod_arith(host, ArithOp::add, Value(1), Value(2)), Value(3)));
    assert(last_log(host) == "bnotA(A, A)");
    // Raw bitwise rejects non-integral floats even when a metamethod exists
    // only on an unrelated type.
    bool threw = false;
    try { (void)metamethod_arith(host, ArithOp::band, Value(3.5), Value(1)); }
    catch (const Error& e) { threw = std::string(e.what()).find("integer representation") != std::string::npos; }
    assert(threw);
}

void test_concat_and_len() {
    StubHost host;
    Object* a = host.make_table("A");
    Object* b = host.make_table("B");
    Object* concat_a = host.make_function("concatA", [](const std::vector<Value>&) {
        return Value("joined");
    });
    Object* mt_a = host.make_table("mtA");
    set_field(*table_ptr(host, mt_a), "__concat", concat_a);
    table_ptr(host, a)->set_metatable(Value(mt_a));
    assert(same(metamethod_concat(host, table_value(a), table_value(b)), Value("joined")));
    assert(last_log(host) == "concatA(A, B)");
    assert(same(metamethod_concat(host, Value("s"), table_value(a)), Value("joined")));

    // Raw string/number concatenation is used without metamethods.
    assert(same(metamethod_concat(host, Value("x"), Value(2)), Value("x2")));

    Object* len_a = host.make_function("lenA", [](const std::vector<Value>&) { return Value(77); });
    set_field(*table_ptr(host, mt_a), "__len", len_a);
    assert(same(metamethod_len(host, table_value(a)), Value(77)));
    assert(last_log(host) == "lenA(A, A)");
    assert(same(metamethod_len(host, Value("abc")), Value(3)));  // strings bypass __len
    Table plain;
    plain.raw_set_int(1, Value(1));
    plain.raw_set_int(2, Value(2));
    assert(same(metamethod_len(host, table_value(host.make_table("empty"))), Value(0)));
    Object* plain_obj = host.make_table("plain");
    *table_ptr(host, plain_obj) = plain;
    assert(same(metamethod_len(host, table_value(plain_obj)), Value(2)));
}

void test_comparisons() {
    StubHost host;
    Object* a = host.make_table("A");
    Object* b = host.make_table("B");
    Object* mt_a = host.make_table("mtA");
    Object* mt_b = host.make_table("mtB");
    table_ptr(host, a)->set_metatable(Value(mt_a));
    table_ptr(host, b)->set_metatable(Value(mt_b));
    Object* eq_a = host.make_function("eqA", [](const std::vector<Value>&) { return Value(true); });
    Object* lt_a = host.make_function("ltA", [](const std::vector<Value>&) { return Value(true); });
    Object* le_b = host.make_function("leB", [](const std::vector<Value>&) { return Value(true); });
    set_field(*table_ptr(host, mt_a), "__eq", eq_a);
    set_field(*table_ptr(host, mt_a), "__lt", lt_a);
    set_field(*table_ptr(host, mt_b), "__le", le_b);

    // Raw equality first: the very same table is equal with no call.
    assert(metamethod_equal(host, table_value(a), table_value(a)));
    assert(host.log.empty());
    assert(metamethod_equal(host, table_value(a), table_value(b)));
    assert(last_log(host) == "eqA(A, B)");
    assert(!metamethod_equal(host, Value(1), table_value(a)));
    assert(metamethod_equal(host, Value(1), Value(1.0)));
    assert(!metamethod_equal(host, Value("x"), Value("y")));

    assert(metamethod_less(host, table_value(a), table_value(b)));
    assert(last_log(host) == "ltA(A, B)");
    // __le on b is the 5.4 fallback for __lt: it must be b's __le, i.e. no
    // fallback at all for __lt in 5.4 (a < b needs __lt). Our dispatch matches.
    Object* plain = host.make_table("plain");
    bool threw = false;
    try { (void)metamethod_less(host, table_value(b), table_value(plain)); }
    catch (const Error&) { threw = true; }
    assert(threw);

    // a <= b finds b's __le and calls it with (a, b), not swapped.
    assert(metamethod_less_equal(host, table_value(a), table_value(b)));
    assert(last_log(host) == "leB(A, B)");
    // With no __le anywhere, __lt is used swapped and negated: not (plain < a).
    assert(!metamethod_less_equal(host, table_value(a), table_value(plain)));
    assert(last_log(host) == "ltA(plain, A)");
    // b <= a uses b's __le directly with (b, a).
    assert(metamethod_less_equal(host, table_value(b), table_value(a)));
    assert(last_log(host) == "leB(B, A)");

    // Raw numeric and string comparisons bypass metamethods.
    assert(metamethod_less(host, Value(1), Value(2)));
    assert(metamethod_less_equal(host, Value("a"), Value("a")));
}

void test_call_tostring_name_pairs() {
    StubHost host;
    Object* fn = host.make_function("direct", [](const std::vector<Value>&) { return Value(5); });
    const Value none = metamethod_call(host, Value(fn), std::span<const Value>());
    assert(same(none, Value(5)) && last_log(host) == "direct()");

    Object* callable = host.make_table("callable");
    Object* call_fn = host.make_function("callIt", [](const std::vector<Value>& args) {
        return Value(static_cast<std::int64_t>(args.size()));
    });
    Object* mt_callable = host.make_table("mtCallable");
    set_field(*table_ptr(host, mt_callable), "__call", call_fn);
    table_ptr(host, callable)->set_metatable(Value(mt_callable));
    const Value arg(1);
    assert(same(metamethod_call(host, table_value(callable),
                                std::span<const Value>(&arg, 1)), Value(2)));
    assert(last_log(host) == "callIt(callable, 1)");

    Object* tostr = host.make_function("tostr", [](const std::vector<Value>&) {
        return Value("string form");
    });
    set_field(*table_ptr(host, mt_callable), "__tostring", tostr);
    assert(metamethod_tostring(host, table_value(callable)) == "string form");
    assert(metamethod_tostring(host, Value(12)) == "12");
    Object* bad = host.make_function("bad_tostr", [](const std::vector<Value>&) { return Value(1); });
    set_field(*table_ptr(host, mt_callable), "__tostring", bad);
    bool threw = false;
    try { (void)metamethod_tostring(host, table_value(callable)); } catch (const Error&) { threw = true; }
    assert(threw);

    Object* named = host.make_table("named");
    Object* named_mt = host.make_table("named_mt");
    table_ptr(host, named_mt)->raw_set(Value("__name"), Value("Widget"));
    table_ptr(host, named)->set_metatable(Value(named_mt));
    assert(metamethod_type_name(host, table_value(named)) == "Widget");
    threw = false;
    try { (void)metamethod_arith(host, ArithOp::add, table_value(named), Value(1)); }
    catch (const Error& e) {
        threw = std::string(e.what()).find("Widget") != std::string::npos;
    }
    assert(threw);

    Object* pairs_fn = host.make_function("pairs_fn", [](const std::vector<Value>&) { return Value(); });
    table_ptr(host, named_mt)->raw_set(Value("__pairs"), Value(pairs_fn));
    assert(same(metamethod_pairs(host, table_value(named)), Value(pairs_fn)));
    assert(metamethod_pairs(host, Value(1)).is_nil());
}

void test_gc_close_mode_hooks() {
    StubHost host;
    Object* object = host.make_table("object");
    Object* mt = host.make_table("mt");
    table_ptr(host, object)->set_metatable(Value(mt));
    table_ptr(host, mt)->raw_set(Value("__mode"), Value("kv"));
    const WeakMode mode = metamethod_weak_mode(host, table_value(object));
    assert(mode.keys && mode.values && mode.any());

    assert(!metamethod_gc(host, table_value(object)));
    Object* gc_fn = host.make_function("gc_fn", [](const std::vector<Value>&) { return Value(); });
    table_ptr(host, mt)->raw_set(Value("__gc"), Value(gc_fn));
    assert(metamethod_gc(host, table_value(object)));
    assert(last_log(host) == "gc_fn(object)");

    Object* close_fn = host.make_function("close_fn", [](const std::vector<Value>&) { return Value(); });
    table_ptr(host, mt)->raw_set(Value("__close"), Value(close_fn));
    assert(metamethod_close(host, table_value(object), Value("boom")));
    assert(last_log(host) == "close_fn(object, \"boom\")");
    assert(!metamethod_gc(host, Value(1)));
}


void test_all_arith_events() {
    StubHost host;
    const ArithOp binary[] = {ArithOp::sub,  ArithOp::mul,  ArithOp::div,
                              ArithOp::idiv, ArithOp::mod,  ArithOp::pow,
                              ArithOp::band, ArithOp::bor,  ArithOp::bxor,
                              ArithOp::shl,  ArithOp::shr};
    for (ArithOp op : binary) {
        Object* a = host.make_table("A");
        Object* b = host.make_table("B");
        Object* mt = host.make_table("mt");
        const char* name = metamethod_name(meta_event_for(op));
        Object* fn = host.make_function(name, [](const std::vector<Value>&) {
            return Value(1);
        });
        set_field(*table_ptr(host, mt), name, fn);
        table_ptr(host, a)->set_metatable(Value(mt));
        assert(same(metamethod_arith(host, op, table_value(a), table_value(b)), Value(1)));
        assert(last_log(host) == std::string(name) + "(A, B)");
    }
    const ArithOp unary[] = {ArithOp::unm, ArithOp::bnot};
    for (ArithOp op : unary) {
        Object* a = host.make_table("A");
        Object* mt = host.make_table("mt");
        const char* name = metamethod_name(meta_event_for(op));
        Object* fn = host.make_function(name, [](const std::vector<Value>&) {
            return Value(1);
        });
        set_field(*table_ptr(host, mt), name, fn);
        table_ptr(host, a)->set_metatable(Value(mt));
        assert(same(metamethod_arith(host, op, table_value(a)), Value(1)));
        assert(last_log(host) == std::string(name) + "(A, A)");
    }
}


}  // namespace

int main() {
    test_growth_and_transitions();
    test_key_equality();
    test_length_borders();
    test_iteration();
    test_limits();
    test_primitives();
    test_index_chain();
    test_newindex();
    test_metatable_protection();
    test_arithmetic_dispatch();
    test_all_arith_events();
    test_concat_and_len();
    test_comparisons();
    test_call_tostring_name_pairs();
    test_gc_close_mode_hooks();
    std::cout << "table tests passed" << std::endl;
    return 0;
}
