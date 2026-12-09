/* environ.cpp - standalone tests for scopes, bindings and frames.
 *
 * Link line (see CONTRACT.md):
 *   c++ -std=c++20 -I include -I src/sdk tests/sdk/environ.cpp \
 *       src/sdk/environ.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp \
 *       -o /tmp/environ_test && /tmp/environ_test
 */

#include "tilly/TillyCore.h"
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyEnviron.h"

#include <cassert>
#include <cstdio>
#include <cstring>

namespace {

tilly_value_t make_int(int64_t n) { return tilly_value_int(n); }

tilly_value_t make_string(const char *text) {
    tilly_status_t status = TILLY_OK;
    tilly_value_t value = tilly_value_string_cstr(text, &status);
    assert(status == TILLY_OK);
    return value;
}

int64_t as_int(const tilly_value_t &value) {
    int64_t out = 0;
    assert(tilly_value_as_int(&value, &out) == 1);
    return out;
}

bool string_equals(const tilly_value_t &value, const char *expected) {
    tilly_owned_string_t text{};
    if (!tilly_value_as_string(&value, &text))
        return false;
    bool same = text.size == std::strlen(expected) &&
                std::memcmp(text.data, expected, text.size) == 0;
    tilly_owned_string_destroy(&text);
    return same;
}

/* Last recorded ERROR/FATAL code, or "" when none exists. */
const char *last_code(tilly_diagnostics_t *diagnostics) {
    size_t count = tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_ERROR);
    if (count == 0)
        return "";
    const tilly_diagnostic_t *record =
        tilly_diagnostics_at(diagnostics, count - 1);
    return (record && record->code) ? record->code : "";
}

tilly_string_t S(const char *text) {
    return tilly_string_t{text, std::strlen(text)};
}

void test_define_lookup_duplicate(tilly_diagnostics_t *diag) {
    tilly_environ_t *globals = tilly_environ_create(diag);
    assert(globals != nullptr);
    assert(tilly_environ_parent(globals) == nullptr);
    assert(tilly_environ_depth(globals) == 1);
    assert(tilly_environ_size(globals) == 0);

    tilly_value_t ten = make_int(10);
    assert(tilly_environ_define(globals, S("x"), &ten, TILLY_BINDING_DEFAULT,
                                nullptr) == TILLY_OK);
    tilly_value_destroy(&ten);
    assert(tilly_environ_size(globals) == 1);
    assert(tilly_environ_contains(globals, S("x")) == 1);
    assert(tilly_environ_contains(globals, S("nope")) == 0);

    /* Duplicate in the same scope is rejected with a stable code. */
    tilly_value_t eleven = make_int(11);
    assert(tilly_environ_define(globals, S("x"), &eleven, 0, nullptr) ==
           TILLY_REJECT);
    assert(std::strcmp(last_code(diag), "tilly.environ.duplicate") == 0);
    assert(tilly_environ_size(globals) == 1);
    tilly_value_destroy(&eleven);

    tilly_value_t out{};
    assert(tilly_environ_lookup(globals, S("x"), &out) == TILLY_OK);
    assert(as_int(out) == 10);
    tilly_value_destroy(&out);

    /* A missing lookup reports the documented code. */
    tilly_diagnostics_clear(diag);
    tilly_value_t missing{};
    assert(tilly_environ_lookup(globals, S("nope"), &missing) ==
           TILLY_NOT_FOUND);
    assert(std::strcmp(last_code(diag), "tilly.environ.missing") == 0);
    assert(tilly_value_is_nil(&missing));

    /* Assign updates in place and is visible through lookup. */
    tilly_value_t twelve = make_int(12);
    assert(tilly_environ_assign(globals, S("x"), &twelve) == TILLY_OK);
    tilly_value_destroy(&twelve);
    assert(tilly_environ_lookup(globals, S("x"), &out) == TILLY_OK);
    assert(as_int(out) == 12);
    tilly_value_destroy(&out);

    /* Assigning an undefined name is a NOT_FOUND, not a define. */
    tilly_diagnostics_clear(diag);
    tilly_value_t one = make_int(1);
    assert(tilly_environ_assign(globals, S("y"), &one) == TILLY_NOT_FOUND);
    assert(std::strcmp(last_code(diag), "tilly.environ.missing") == 0);
    assert(tilly_environ_contains(globals, S("y")) == 0);
    tilly_value_destroy(&one);

    /* Invalid arguments never throw and never mutate. */
    assert(tilly_environ_define(nullptr, S("x"), &one, 0, nullptr) ==
           TILLY_INVALID_ARGUMENT);
    assert(tilly_environ_lookup(globals, S("x"), nullptr) ==
           TILLY_INVALID_ARGUMENT);
    assert(tilly_environ_peek(nullptr, S("x")) == nullptr);
    assert(tilly_environ_entry(globals, 99, nullptr, nullptr, nullptr) == 0);

    tilly_environ_destroy(globals);
}

void test_insertion_order_and_entry(tilly_diagnostics_t *diag) {
    tilly_environ_t *globals = tilly_environ_create(diag);
    assert(globals != nullptr);

    const char *names[] = {"alpha", "beta", "gamma"};
    for (int i = 0; i < 3; ++i) {
        tilly_value_t value = make_int(i + 1);
        assert(tilly_environ_define(globals, S(names[i]), &value,
                                    TILLY_BINDING_CELL, nullptr) == TILLY_OK);
        tilly_value_destroy(&value);
    }
    assert(tilly_environ_size(globals) == 3);

    /* Snapshot iteration is insertion ordered. */
    for (size_t i = 0; i < 3; ++i) {
        tilly_string_t name{};
        const tilly_value_t *value = nullptr;
        uint32_t flags = 0xffffffffu;
        assert(tilly_environ_entry(globals, i, &name, &value, &flags) == 1);
        assert(name.size == std::strlen(names[i]));
        assert(std::memcmp(name.data, names[i], name.size) == 0);
        assert(value != nullptr);
        assert(as_int(*value) == static_cast<int64_t>(i + 1));
        /* Non-behavioural flags are reported verbatim. */
        assert(flags == TILLY_BINDING_CELL);
    }

    /* Removing a middle binding keeps the remaining order stable. */
    assert(tilly_environ_remove(globals, S("beta")) == TILLY_OK);
    assert(tilly_environ_size(globals) == 2);
    assert(tilly_environ_contains(globals, S("beta")) == 0);

    tilly_string_t name{};
    const tilly_value_t *value = nullptr;
    assert(tilly_environ_entry(globals, 0, &name, &value, nullptr) == 1);
    assert(name.size == 5 && std::memcmp(name.data, "alpha", 5) == 0);
    assert(tilly_environ_entry(globals, 1, &name, &value, nullptr) == 1);
    assert(name.size == 5 && std::memcmp(name.data, "gamma", 5) == 0);
    assert(tilly_environ_entry(globals, 2, &name, &value, nullptr) == 0);

    tilly_environ_destroy(globals);
}

void test_shadowing_and_parent_chain(tilly_diagnostics_t *diag) {
    tilly_environ_t *globals = tilly_environ_create(diag);
    assert(globals != nullptr);

    tilly_value_t gx = make_int(100);
    assert(tilly_environ_define(globals, S("x"), &gx, 0, nullptr) == TILLY_OK);
    tilly_value_destroy(&gx);
    tilly_value_t g = make_int(7);
    assert(tilly_environ_define(globals, S("g"), &g, 0, nullptr) == TILLY_OK);
    tilly_value_destroy(&g);

    tilly_environ_t *child = tilly_environ_child(globals, diag);
    assert(child != nullptr);
    assert(tilly_environ_parent(child) == globals);
    assert(tilly_environ_depth(child) == 2);
    assert(tilly_environ_depth(nullptr) == 0);
    assert(tilly_environ_child(nullptr, diag) == nullptr);
    assert(tilly_environ_contains(child, S("x")) == 1);

    /* Same name in the child shadows the parent. */
    tilly_value_t cx = make_int(200);
    assert(tilly_environ_define(child, S("x"), &cx, 0, nullptr) == TILLY_OK);
    tilly_value_destroy(&cx);

    tilly_value_t out{};
    assert(tilly_environ_lookup(child, S("x"), &out) == TILLY_OK);
    assert(as_int(out) == 200);
    tilly_value_destroy(&out);
    assert(tilly_environ_lookup(globals, S("x"), &out) == TILLY_OK);
    assert(as_int(out) == 100);
    tilly_value_destroy(&out);

    /* Assign searches the chain: assigning `g` from the child updates the
     * parent binding, while `x` resolves to the child's shadow. */
    tilly_value_t new_g = make_int(8);
    assert(tilly_environ_assign(child, S("g"), &new_g) == TILLY_OK);
    tilly_value_destroy(&new_g);
    assert(tilly_environ_lookup(globals, S("g"), &out) == TILLY_OK);
    assert(as_int(out) == 8);
    tilly_value_destroy(&out);

    tilly_value_t new_x = make_int(201);
    assert(tilly_environ_assign(child, S("x"), &new_x) == TILLY_OK);
    tilly_value_destroy(&new_x);
    assert(tilly_environ_lookup(child, S("x"), &out) == TILLY_OK);
    assert(as_int(out) == 201);
    tilly_value_destroy(&out);
    assert(tilly_environ_lookup(globals, S("x"), &out) == TILLY_OK);
    assert(as_int(out) == 100);
    tilly_value_destroy(&out);

    tilly_environ_destroy(child);
    /* Removing from the child never touches the parent. */
    tilly_environ_t *second = tilly_environ_child(globals, diag);
    assert(second != nullptr);
    tilly_value_t sx = make_int(300);
    assert(tilly_environ_define(second, S("x"), &sx, 0, nullptr) == TILLY_OK);
    tilly_value_destroy(&sx);
    assert(tilly_environ_remove(second, S("x")) == TILLY_OK);
    assert(tilly_environ_contains(second, S("x")) == 1); /* still from globals */
    assert(tilly_environ_lookup(second, S("x"), &out) == TILLY_OK);
    assert(as_int(out) == 100);
    tilly_value_destroy(&out);
    tilly_environ_destroy(second);

    tilly_environ_destroy(globals);
}

void test_readonly_and_immutable(tilly_diagnostics_t *diag) {
    tilly_environ_t *globals = tilly_environ_create(diag);
    assert(globals != nullptr);

    tilly_value_t initial = make_int(5);
    assert(tilly_environ_define(globals, S("ro"), &initial,
                                TILLY_BINDING_READONLY, nullptr) == TILLY_OK);
    assert(tilly_environ_define(globals, S("imm"), &initial,
                                TILLY_BINDING_IMMUTABLE, nullptr) == TILLY_OK);
    assert(tilly_environ_define(globals, S("frozen"), &initial,
                                TILLY_BINDING_READONLY | TILLY_BINDING_IMMUTABLE,
                                nullptr) == TILLY_OK);
    tilly_value_destroy(&initial);

    /* READONLY rejects assignment. */
    tilly_diagnostics_clear(diag);
    tilly_value_t other = make_int(6);
    assert(tilly_environ_assign(globals, S("ro"), &other) == TILLY_REJECT);
    assert(std::strcmp(last_code(diag), "tilly.environ.readonly") == 0);

    /* IMMUTABLE rejects assignment with its own code. */
    tilly_diagnostics_clear(diag);
    assert(tilly_environ_assign(globals, S("imm"), &other) == TILLY_REJECT);
    assert(std::strcmp(last_code(diag), "tilly.environ.immutable") == 0);

    /* READONLY still allows explicit removal. */
    assert(tilly_environ_remove(globals, S("ro")) == TILLY_OK);
    assert(tilly_environ_contains(globals, S("ro")) == 0);

    /* IMMUTABLE rejects removal. */
    tilly_diagnostics_clear(diag);
    assert(tilly_environ_remove(globals, S("imm")) == TILLY_REJECT);
    assert(std::strcmp(last_code(diag), "tilly.environ.immutable") == 0);
    assert(tilly_environ_contains(globals, S("imm")) == 1);

    /* Both bits together behave as immutable. */
    tilly_diagnostics_clear(diag);
    assert(tilly_environ_assign(globals, S("frozen"), &other) == TILLY_REJECT);
    assert(std::strcmp(last_code(diag), "tilly.environ.immutable") == 0);

    /* The value never changed. */
    tilly_value_t out{};
    assert(tilly_environ_lookup(globals, S("imm"), &out) == TILLY_OK);
    assert(as_int(out) == 5);
    tilly_value_destroy(&out);
    assert(tilly_environ_remove(globals, S("imm")) == TILLY_REJECT);
    tilly_value_destroy(&other);

    tilly_environ_destroy(globals);
}

void test_info_and_peek(tilly_diagnostics_t *diag) {
    tilly_environ_t *globals = tilly_environ_create(diag);
    assert(globals != nullptr);

    tilly_value_t typed = make_int(42);
    assert(tilly_environ_define(globals, S("typed"), &typed,
                                TILLY_BINDING_LAZY, "i64") == TILLY_OK);
    tilly_value_destroy(&typed);
    tilly_value_t untyped = make_int(1);
    assert(tilly_environ_define(globals, S("untyped"), &untyped, 0,
                                nullptr) == TILLY_OK);
    tilly_value_destroy(&untyped);

    tilly_binding_info_t info{};
    assert(tilly_environ_info(globals, S("typed"), &info) == TILLY_OK);
    assert(info.struct_size == sizeof(tilly_binding_info_t));
    assert(info.name.size == 5 &&
           std::memcmp(info.name.data, "typed", 5) == 0);
    assert(info.flags == TILLY_BINDING_LAZY);
    assert(info.type_name != nullptr &&
           std::strcmp(info.type_name, "i64") == 0);

    tilly_binding_info_t plain{};
    assert(tilly_environ_info(globals, S("untyped"), &plain) == TILLY_OK);
    assert(plain.type_name == nullptr);
    assert(plain.flags == 0);

    /* Info follows the parent chain and reports the nearest binding. */
    tilly_environ_t *child = tilly_environ_child(globals, diag);
    assert(child != nullptr);
    tilly_binding_info_t inherited{};
    assert(tilly_environ_info(child, S("typed"), &inherited) == TILLY_OK);
    assert(inherited.type_name != nullptr &&
           std::strcmp(inherited.type_name, "i64") == 0);
    tilly_environ_destroy(child);

    /* Missing info / peek are clean failures. */
    tilly_diagnostics_clear(diag);
    tilly_binding_info_t missing{};
    assert(tilly_environ_info(globals, S("ghost"), &missing) == TILLY_NOT_FOUND);
    assert(std::strcmp(last_code(diag), "tilly.environ.missing") == 0);
    assert(tilly_environ_peek(globals, S("ghost")) == nullptr);
    assert(tilly_environ_info(globals, S("typed"), nullptr) ==
           TILLY_INVALID_ARGUMENT);

    const tilly_value_t *peeked = tilly_environ_peek(globals, S("typed"));
    assert(peeked != nullptr);
    assert(as_int(*peeked) == 42);

    tilly_environ_destroy(globals);
}

void test_value_cloning(tilly_diagnostics_t *diag) {
    tilly_environ_t *globals = tilly_environ_create(diag);
    assert(globals != nullptr);

    /* String values own their bytes; the binding must survive the caller. */
    tilly_value_t source = make_string("hello world");
    assert(tilly_environ_define(globals, S("greeting"), &source, 0,
                                nullptr) == TILLY_OK);
    tilly_value_destroy(&source);

    tilly_value_t read{};
    assert(tilly_environ_lookup(globals, S("greeting"), &read) == TILLY_OK);
    assert(string_equals(read, "hello world"));
    tilly_value_destroy(&read);

    /* Overwriting frees the previous clone exactly once and keeps the new
     * value independent of the assigned temporary. */
    tilly_value_t next = make_string("goodbye");
    assert(tilly_environ_assign(globals, S("greeting"), &next) == TILLY_OK);
    tilly_value_destroy(&next);
    assert(tilly_environ_lookup(globals, S("greeting"), &read) == TILLY_OK);
    assert(string_equals(read, "goodbye"));
    tilly_value_destroy(&read);

    /* Lookup results are owned copies: destroying one leaves the binding
     * intact for a second read. */
    tilly_value_t first{};
    assert(tilly_environ_lookup(globals, S("greeting"), &first) == TILLY_OK);
    tilly_value_destroy(&first);
    assert(tilly_environ_lookup(globals, S("greeting"), &first) == TILLY_OK);
    assert(string_equals(first, "goodbye"));
    tilly_value_destroy(&first);

    /* Removing releases the owned clone; the scope is still usable. */
    assert(tilly_environ_remove(globals, S("greeting")) == TILLY_OK);
    assert(tilly_environ_size(globals) == 0);
    tilly_value_t fresh = make_int(3);
    assert(tilly_environ_define(globals, S("n"), &fresh, 0, nullptr) ==
           TILLY_OK);
    tilly_value_destroy(&fresh);
    assert(tilly_environ_lookup(globals, S("n"), &read) == TILLY_OK);
    assert(as_int(read) == 3);
    tilly_value_destroy(&read);

    tilly_environ_destroy(globals);
}

void test_frames(tilly_diagnostics_t *diag) {
    tilly_environ_t *globals = tilly_environ_create(diag);
    assert(globals != nullptr);
    tilly_value_t gv = make_int(9);
    assert(tilly_environ_define(globals, S("g"), &gv, 0, nullptr) == TILLY_OK);
    tilly_value_destroy(&gv);

    tilly_frame_t *frame = tilly_frame_create(globals, diag);
    assert(frame != nullptr);
    assert(tilly_frame_depth(frame) == 1);

    tilly_environ_t *locals = tilly_frame_locals(frame);
    assert(locals != nullptr);
    assert(tilly_environ_parent(locals) == globals);
    assert(tilly_environ_depth(locals) == 2);

    tilly_value_t lv = make_int(1);
    assert(tilly_environ_define(locals, S("l"), &lv, 0, nullptr) == TILLY_OK);
    tilly_value_destroy(&lv);
    assert(tilly_environ_contains(locals, S("g")) == 1);

    /* Push a nested scope whose parent is the previous top. */
    assert(tilly_frame_push(frame) == TILLY_OK);
    assert(tilly_frame_depth(frame) == 2);
    tilly_environ_t *inner = tilly_frame_locals(frame);
    assert(inner != nullptr);
    assert(inner != locals);
    assert(tilly_environ_parent(inner) == locals);
    assert(tilly_environ_depth(inner) == 3);
    assert(tilly_environ_contains(inner, S("l")) == 1);
    tilly_value_t shadow = make_int(2);
    assert(tilly_environ_define(inner, S("l"), &shadow, 0, nullptr) ==
           TILLY_OK);
    tilly_value_destroy(&shadow);

    tilly_value_t out{};
    assert(tilly_environ_lookup(inner, S("l"), &out) == TILLY_OK);
    assert(as_int(out) == 2);
    tilly_value_destroy(&out);

    /* Pop releases the nested scope and restores the previous top. */
    assert(tilly_frame_pop(frame) == TILLY_OK);
    assert(tilly_frame_depth(frame) == 1);
    assert(tilly_frame_locals(frame) != inner);
    assert(tilly_frame_locals(frame) == locals);
    assert(tilly_environ_lookup(locals, S("l"), &out) == TILLY_OK);
    assert(as_int(out) == 1);
    tilly_value_destroy(&out);

    /* The frame root can never be popped. */
    tilly_diagnostics_clear(diag);
    assert(tilly_frame_pop(frame) == TILLY_REJECT);
    assert(std::strcmp(last_code(diag), "tilly.environ.frame") == 0);
    assert(tilly_frame_depth(frame) == 1);
    assert(tilly_frame_locals(frame) == locals);

    /* Push/pop many times stays balanced. */
    for (int i = 0; i < 5; ++i)
        assert(tilly_frame_push(frame) == TILLY_OK);
    assert(tilly_frame_depth(frame) == 6);
    for (int i = 0; i < 5; ++i)
        assert(tilly_frame_pop(frame) == TILLY_OK);
    assert(tilly_frame_depth(frame) == 1);

    /* Invalid handles are tolerated. */
    assert(tilly_frame_locals(nullptr) == nullptr);
    assert(tilly_frame_push(nullptr) == TILLY_INVALID_ARGUMENT);
    assert(tilly_frame_pop(nullptr) == TILLY_INVALID_ARGUMENT);
    assert(tilly_frame_depth(nullptr) == 0);
    tilly_frame_destroy(nullptr);

    tilly_frame_destroy(frame);
    /* The borrowed globals scope outlives the frame and keeps its bindings. */
    assert(tilly_environ_lookup(globals, S("g"), &out) == TILLY_OK);
    assert(as_int(out) == 9);
    tilly_value_destroy(&out);

    /* Frames may also start without a parent scope. */
    tilly_frame_t *orphan = tilly_frame_create(nullptr, diag);
    assert(orphan != nullptr);
    assert(tilly_frame_depth(orphan) == 1);
    tilly_environ_t *orphan_locals = tilly_frame_locals(orphan);
    assert(orphan_locals != nullptr);
    assert(tilly_environ_parent(orphan_locals) == nullptr);
    assert(tilly_environ_depth(orphan_locals) == 1);
    tilly_frame_destroy(orphan);

    tilly_environ_destroy(globals);
}

void test_scope_destroy_is_local(tilly_diagnostics_t *diag) {
    tilly_environ_t *root = tilly_environ_create(diag);
    assert(root != nullptr);
    tilly_value_t value = make_string("root value");
    assert(tilly_environ_define(root, S("keep"), &value, 0, nullptr) ==
           TILLY_OK);
    tilly_value_destroy(&value);

    tilly_environ_t *child = tilly_environ_child(root, diag);
    assert(child != nullptr);
    tilly_value_t own = make_string("child value");
    assert(tilly_environ_define(child, S("own"), &own, 0, nullptr) == TILLY_OK);
    tilly_value_destroy(&own);
    tilly_environ_destroy(child);

    /* Destroying the child left the borrowed parent untouched. */
    tilly_value_t out{};
    assert(tilly_environ_lookup(root, S("keep"), &out) == TILLY_OK);
    assert(string_equals(out, "root value"));
    tilly_value_destroy(&out);
    tilly_environ_destroy(root);
    tilly_environ_destroy(nullptr);
}

} // namespace

int main() {
    tilly_diagnostics_t *diag = tilly_diagnostics_create();
    assert(diag != nullptr);

    test_define_lookup_duplicate(diag);
    test_insertion_order_and_entry(diag);
    test_shadowing_and_parent_chain(diag);
    test_readonly_and_immutable(diag);
    test_info_and_peek(diag);
    test_value_cloning(diag);
    test_frames(diag);
    test_scope_destroy_is_local(diag);

    tilly_diagnostics_destroy(diag);
    std::printf("environ tests passed\n");
    return 0;
}
