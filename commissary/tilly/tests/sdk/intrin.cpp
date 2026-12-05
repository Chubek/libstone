/* tests/sdk/intrin.cpp - standalone test for the intrinsic registry.
 *
 * Covers: registration order, duplicate rejection, exact lookup, arity
 * checking, successful invocation with value results, handler failure
 * propagation, unsupported handlers, unregistration, batch registration
 * with a partial failure, copied descriptor storage, and symbol binding
 * against the host C library when it is available.
 */
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "tilly/TillyCore.h"
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyFFI.h"
#include "tilly/TillyIntrin.h"

namespace {

tilly_string_t slice(const char *text) {
    return tilly_string_t{text, std::strlen(text)};
}

tilly_intrin_desc_t make_desc(const char *name, const char *signature,
                              size_t min_args, size_t max_args, uint32_t flags,
                              tilly_intrin_fn invoke, void *user) {
    tilly_intrin_desc_t descriptor{};
    descriptor.struct_size = sizeof(tilly_intrin_desc_t);
    descriptor.name = slice(name);
    descriptor.signature = slice(signature);
    descriptor.min_args = min_args;
    descriptor.max_args = max_args;
    descriptor.flags = flags;
    descriptor.invoke = invoke;
    descriptor.user = user;
    return descriptor;
}

int diagnostic_has_code(tilly_diagnostics_t *diagnostics, const char *code) {
    const size_t total = tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_NOTE);
    for (size_t index = 0; index < total; ++index) {
        const tilly_diagnostic_t *record = tilly_diagnostics_at(diagnostics, index);
        if (record && record->code && std::strcmp(record->code, code) == 0)
            return 1;
    }
    return 0;
}

const tilly_intrin_desc_t *find(const tilly_intrin_t *registry, const char *name) {
    return tilly_intrin_lookup(registry, slice(name));
}

int name_is(const tilly_intrin_desc_t *descriptor, const char *name) {
    return descriptor && descriptor->name.data &&
           descriptor->name.size == std::strlen(name) &&
           std::memcmp(descriptor->name.data, name, descriptor->name.size) == 0;
}

} // namespace

extern "C" {

static tilly_status_t test_sum(tilly_executor_t *, const tilly_value_t *args,
                               size_t argc, tilly_value_t *out, void *) {
    int64_t total = 0;
    for (size_t index = 0; index < argc; ++index) {
        int64_t value = 0;
        if (!tilly_value_as_int(&args[index], &value))
            return TILLY_REJECT;
        total += value;
    }
    *out = tilly_value_int(total);
    return TILLY_OK;
}

static tilly_status_t test_counter(tilly_executor_t *, const tilly_value_t *,
                                   size_t, tilly_value_t *out, void *user) {
    int *counter = static_cast<int *>(user);
    ++*counter;
    *out = tilly_value_int(*counter);
    return TILLY_OK;
}

static tilly_status_t test_greet(tilly_executor_t *, const tilly_value_t *,
                                 size_t, tilly_value_t *out, void *) {
    tilly_status_t status = TILLY_OK;
    *out = tilly_value_string_cstr("hello", &status);
    return status;
}

static tilly_status_t test_fail(tilly_executor_t *, const tilly_value_t *,
                                size_t, tilly_value_t *, void *) {
    return TILLY_REJECT;
}

} // extern "C"

int main() {
    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics != nullptr);

    /* Null handles are inert. */
    assert(tilly_intrin_count(nullptr) == 0);
    assert(tilly_intrin_lookup(nullptr, slice("x")) == nullptr);
    assert(tilly_intrin_at(nullptr, 0) == nullptr);

    tilly_intrin_t *registry = tilly_intrin_registry_create(diagnostics);
    assert(registry != nullptr);
    assert(tilly_intrin_count(registry) == 0);
    assert(tilly_intrin_at(registry, 0) == nullptr);

    int counter_user = 0;
    tilly_intrin_desc_t sum =
        make_desc("test.sum", "(int, int) -> int", 1, 2, TILLY_INTRIN_PURE,
                  test_sum, nullptr);
    tilly_intrin_desc_t counter =
        make_desc("test.counter", "() -> int", 0, 0, TILLY_INTRIN_DEFAULT,
                  test_counter, &counter_user);
    tilly_intrin_desc_t greet =
        make_desc("test.greet", "(...) -> string", 0, SIZE_MAX,
                  TILLY_INTRIN_HOST, test_greet, nullptr);
    tilly_intrin_desc_t failing =
        make_desc("test.fail", "() -> nil", 0, 0, TILLY_INTRIN_DEFAULT,
                  test_fail, nullptr);

    assert(tilly_intrin_register(registry, &sum) == TILLY_OK);
    assert(tilly_intrin_register(registry, &counter) == TILLY_OK);
    assert(tilly_intrin_register(registry, &greet) == TILLY_OK);
    assert(tilly_intrin_register(registry, &failing) == TILLY_OK);
    assert(tilly_intrin_count(registry) == 4);

    /* Insertion order is the observable order. */
    assert(name_is(tilly_intrin_at(registry, 0), "test.sum"));
    assert(name_is(tilly_intrin_at(registry, 1), "test.counter"));
    assert(name_is(tilly_intrin_at(registry, 2), "test.greet"));
    assert(name_is(tilly_intrin_at(registry, 3), "test.fail"));
    assert(tilly_intrin_at(registry, 4) == nullptr);

    const tilly_intrin_desc_t *sum_desc = find(registry, "test.sum");
    assert(sum_desc != nullptr);
    assert(name_is(sum_desc, "test.sum"));
    assert(sum_desc->name.size == std::strlen("test.sum"));
    assert(sum_desc->min_args == 1 && sum_desc->max_args == 2);
    assert(sum_desc->flags == TILLY_INTRIN_PURE);
    assert(sum_desc->invoke == test_sum);
    assert(find(registry, "test.absent") == nullptr);
    /* Exact match: prefixes and case variants do not resolve. */
    assert(find(registry, "test.su") == nullptr);
    assert(find(registry, "TEST.SUM") == nullptr);

    /* Duplicates are rejected and leave the original untouched. */
    tilly_diagnostics_clear(diagnostics);
    tilly_intrin_desc_t duplicate =
        make_desc("test.sum", "(int) -> int", 0, SIZE_MAX, TILLY_INTRIN_DEFAULT,
                  test_sum, nullptr);
    assert(tilly_intrin_register(registry, &duplicate) == TILLY_REJECT);
    assert(diagnostic_has_code(diagnostics, "tilly.intrin.duplicate"));
    assert(tilly_intrin_count(registry) == 4);
    assert(find(registry, "test.sum") == sum_desc);
    assert(sum_desc->min_args == 1);

    /* Malformed descriptors are invalid arguments. */
    assert(tilly_intrin_register(registry, nullptr) == TILLY_INVALID_ARGUMENT);
    tilly_intrin_desc_t unnamed =
        make_desc("", "", 0, 0, TILLY_INTRIN_DEFAULT, test_sum, nullptr);
    assert(tilly_intrin_register(registry, &unnamed) == TILLY_INVALID_ARGUMENT);
    tilly_intrin_desc_t reversed =
        make_desc("test.reversed", "", 3, 1, TILLY_INTRIN_DEFAULT, test_sum, nullptr);
    assert(tilly_intrin_register(registry, &reversed) == TILLY_INVALID_ARGUMENT);
    assert(tilly_intrin_register(nullptr, &sum) == TILLY_INVALID_ARGUMENT);
    assert(tilly_intrin_count(registry) == 4);

    /* Arity: too few and too many, with `out` untouched on rejection. */
    tilly_value_t args[4] = {tilly_value_int(20), tilly_value_int(22),
                             tilly_value_int(1), tilly_value_int(1)};
    tilly_value_t out = tilly_value_int(777);

    tilly_diagnostics_clear(diagnostics);
    assert(tilly_intrin_invoke(nullptr, registry, slice("test.sum"), args, 0, &out) ==
           TILLY_REJECT);
    assert(diagnostic_has_code(diagnostics, "tilly.intrin.arity"));
    assert(out.kind == TILLY_VALUE_INT && out.as.integer == 777);

    tilly_diagnostics_clear(diagnostics);
    assert(tilly_intrin_invoke(nullptr, registry, slice("test.sum"), args, 3, &out) ==
           TILLY_REJECT);
    assert(diagnostic_has_code(diagnostics, "tilly.intrin.arity"));
    assert(out.kind == TILLY_VALUE_INT && out.as.integer == 777);

    /* Successful invocation of a registered handler. */
    assert(tilly_intrin_invoke(nullptr, registry, slice("test.sum"), args, 2, &out) ==
           TILLY_OK);
    assert(out.kind == TILLY_VALUE_INT);
    assert(out.as.integer == 42);
    tilly_value_destroy(&out);

    /* The handler receives the borrowed user pointer. */
    out = tilly_value_int(-1);
    assert(tilly_intrin_invoke(nullptr, registry, slice("test.counter"), nullptr, 0,
                               &out) == TILLY_OK);
    assert(out.kind == TILLY_VALUE_INT && out.as.integer == 1);
    assert(counter_user == 1);
    tilly_value_destroy(&out);

    /* Variadic intrinsics accept any argument count. */
    out = tilly_value_int(-1);
    assert(tilly_intrin_invoke(nullptr, registry, slice("test.greet"), args, 4, &out) ==
           TILLY_OK);
    assert(out.kind == TILLY_VALUE_STRING);
    tilly_value_destroy(&out);

    /* A failing handler propagates its status.  `out` is zeroed immediately
     * before the handler runs, and a handler that writes nothing leaves NIL;
     * cleanup of a partially written value belongs to the handler. */
    out = tilly_value_int(555);
    assert(tilly_intrin_invoke(nullptr, registry, slice("test.fail"), nullptr, 0,
                               &out) == TILLY_REJECT);
    assert(out.kind == TILLY_VALUE_NIL);
    assert(out.host == nullptr);
    out = tilly_value_t{};

    /* Unknown names are not found. */
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_intrin_invoke(nullptr, registry, slice("test.absent"), nullptr, 0,
                               &out) == TILLY_NOT_FOUND);
    assert(diagnostic_has_code(diagnostics, "tilly.intrin.missing"));

    /* A NULL invoke is unsupported rather than a crash. */
    tilly_intrin_desc_t stub =
        make_desc("test.stub", "() -> nil", 0, SIZE_MAX, TILLY_INTRIN_DEFAULT,
                  nullptr, nullptr);
    assert(tilly_intrin_register(registry, &stub) == TILLY_OK);
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_intrin_invoke(nullptr, registry, slice("test.stub"), nullptr, 0,
                               &out) == TILLY_UNSUPPORTED);
    assert(diagnostic_has_code(diagnostics, "tilly.intrin.unsupported"));
    assert(tilly_intrin_unregister(registry, slice("test.stub")) == TILLY_OK);

    /* Register owns copies of the name and signature. */
    char mutable_name[32];
    char mutable_signature[32];
    std::strcpy(mutable_name, "test.copied");
    std::strcpy(mutable_signature, "() -> nil");
    tilly_intrin_desc_t copied{};
    copied.struct_size = sizeof(tilly_intrin_desc_t);
    copied.name = tilly_string_t{mutable_name, std::strlen(mutable_name)};
    copied.signature =
        tilly_string_t{mutable_signature, std::strlen(mutable_signature)};
    copied.min_args = 0;
    copied.max_args = 0;
    copied.invoke = test_fail;
    assert(tilly_intrin_register(registry, &copied) == TILLY_OK);
    std::memset(mutable_name, 'Z', sizeof(mutable_name) - 1);
    std::memset(mutable_signature, 'Q', sizeof(mutable_signature) - 1);
    assert(name_is(find(registry, "test.copied"), "test.copied"));

    /* Unregistration removes exactly one entry and preserves the rest. */
    assert(tilly_intrin_unregister(registry, slice("test.sum")) == TILLY_OK);
    assert(find(registry, "test.sum") == nullptr);
    assert(name_is(tilly_intrin_at(registry, 0), "test.counter"));
    assert(name_is(tilly_intrin_at(registry, 1), "test.greet"));
    assert(name_is(tilly_intrin_at(registry, 2), "test.fail"));
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_intrin_unregister(registry, slice("test.sum")) == TILLY_NOT_FOUND);
    assert(diagnostic_has_code(diagnostics, "tilly.intrin.missing"));
    assert(tilly_intrin_unregister(nullptr, slice("test.sum")) ==
           TILLY_INVALID_ARGUMENT);

    /* Batch registration runs in array order. */
    const size_t before_batch = tilly_intrin_count(registry);
    tilly_intrin_desc_t batch[2];
    batch[0] = make_desc("batch.a", "(int) -> int", 0, 1, TILLY_INTRIN_DEFAULT,
                         test_sum, nullptr);
    batch[1] = make_desc("batch.b", "(int) -> int", 0, 1, TILLY_INTRIN_DEFAULT,
                         test_sum, nullptr);
    assert(tilly_intrin_register_all(registry, batch, 2) == TILLY_OK);
    assert(tilly_intrin_count(registry) == before_batch + 2);
    assert(name_is(tilly_intrin_at(registry, before_batch), "batch.a"));
    assert(name_is(tilly_intrin_at(registry, before_batch + 1), "batch.b"));

    /* A batch failure keeps earlier registrations from the same batch. */
    tilly_intrin_desc_t partial[2];
    partial[0] = make_desc("batch.c", "", 0, 0, TILLY_INTRIN_DEFAULT, test_sum,
                           nullptr);
    partial[1] = make_desc("test.counter", "", 0, 0, TILLY_INTRIN_DEFAULT,
                           test_sum, nullptr);
    const size_t before_partial = tilly_intrin_count(registry);
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_intrin_register_all(registry, partial, 2) == TILLY_REJECT);
    assert(diagnostic_has_code(diagnostics, "tilly.intrin.duplicate"));
    assert(tilly_intrin_count(registry) == before_partial + 1);
    assert(name_is(tilly_intrin_at(registry, before_partial), "batch.c"));
    assert(tilly_intrin_at(registry, before_partial + 1) == nullptr);

    assert(tilly_intrin_register_all(registry, nullptr, 0) == TILLY_OK);
    assert(tilly_intrin_register_all(registry, nullptr, 1) ==
           TILLY_INVALID_ARGUMENT);

    /* Symbol binding: resolve a host symbol and publish it as an intrinsic.
     * The prototype is not compatible, so the entry is never invoked. */
    tilly_ffi_library_t *library = tilly_ffi_open("libc.so.6", 0, diagnostics);
    if (library) {
        const size_t before_bind = tilly_intrin_count(registry);
        assert(tilly_intrin_bind_symbol(registry, library, slice("test.printf"),
                                        slice("printf"), slice("(...) -> int"),
                                        TILLY_INTRIN_HOST, diagnostics) == TILLY_OK);
        assert(tilly_intrin_count(registry) == before_bind + 1);
        const tilly_intrin_desc_t *bound = find(registry, "test.printf");
        assert(bound != nullptr);
        assert(bound->min_args == 0);
        assert(bound->max_args == SIZE_MAX);
        assert(bound->flags == TILLY_INTRIN_HOST);
        assert(bound->invoke != nullptr);

        tilly_diagnostics_clear(diagnostics);
        assert(tilly_intrin_bind_symbol(
                   registry, library, slice("test.absent"),
                   slice("tilly_symbol_that_does_not_exist"),
                   slice("() -> nil"), 0, diagnostics) == TILLY_NOT_FOUND);
        assert(diagnostic_has_code(diagnostics, "tilly.intrin.symbol"));
        assert(find(registry, "test.absent") == nullptr);

        assert(tilly_intrin_unregister(registry, slice("test.printf")) == TILLY_OK);
        tilly_ffi_close(library);
    } else {
        std::fprintf(stderr, "intrin: libc.so.6 unavailable, skipping bind_symbol\n");
    }
    assert(tilly_intrin_bind_symbol(registry, nullptr, slice("test.null"),
                                    slice("printf"), slice(""), 0, diagnostics) ==
           TILLY_INVALID_ARGUMENT);

    tilly_intrin_registry_destroy(registry);
    tilly_diagnostics_destroy(diagnostics);

    std::printf("intrin tests passed\n");
    return 0;
}
