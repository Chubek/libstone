/* tests/sdk/value.cpp - standalone tests for the Tilly value model.
 *
 * Build and run:
 *   c++ -std=c++20 -I include -I src/sdk tests/sdk/value.cpp \
 *       src/sdk/value.cpp -o /tmp/value_test && /tmp/value_test
 */
#include "tilly/TillyCore.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

int host_clone_calls = 0;
int host_destroy_calls = 0;
const void *host_last_destroyed = nullptr;

const char *host_type_name(const void *) { return "widget"; }

int host_to_boolean(const void *, int *out) {
    *out = 1;
    return 1;
}

int host_to_integer(const void *, int64_t *out) {
    *out = 7;
    return 1;
}

int host_to_string(const void *, tilly_owned_string_t *out) {
    const char *text = "widget#3";
    const size_t size = std::strlen(text);
    char *buffer = static_cast<char *>(std::malloc(size + 1));
    assert(buffer);
    std::memcpy(buffer, text, size + 1);
    out->data = buffer;
    out->size = size;
    out->owned = 1;
    return 1;
}

tilly_value_t clone_storage;

tilly_value_t *host_clone(const void *host) {
    ++host_clone_calls;
    return &clone_storage;
}

void host_destroy(void *host) {
    ++host_destroy_calls;
    host_last_destroyed = host;
}

} // namespace

static const tilly_value_ops_t kOps = {
    sizeof(tilly_value_ops_t),
    host_clone,
    host_destroy,
    host_type_name,
    host_to_boolean,
    host_to_integer,
    host_to_string,
};

static std::string owned_text(const tilly_owned_string_t &text) {
    assert(text.data != nullptr);
    const std::string result(text.data, text.size);
    assert(result.size() == text.size);
    return result;
}

static void test_status_and_strings() {
    assert(std::strcmp(tilly_status_name(TILLY_OK), "ok") == 0);
    assert(std::strcmp(tilly_status_name(TILLY_REJECT), "reject") == 0);
    assert(std::strcmp(tilly_status_name(TILLY_OUT_OF_MEMORY), "out-of-memory") == 0);
    assert(std::strcmp(tilly_status_name(static_cast<tilly_status_t>(99)), "unknown") == 0);

    const tilly_string_t hello = TILLY_STRING("hello");
    assert(tilly_string_equal(hello, TILLY_STRING("hello")));
    assert(!tilly_string_equal(hello, TILLY_STRING("hell")));
    assert(tilly_string_equal(TILLY_STRING_EMPTY, TILLY_STRING_EMPTY));
    assert(tilly_string_equal_cstr(hello, "hello"));
    assert(!tilly_string_equal_cstr(hello, "hell"));
    assert(tilly_string_equal_cstr(TILLY_STRING_EMPTY, ""));
    assert(!tilly_string_equal_cstr(hello, nullptr));

    tilly_owned_string_t empty{};
    assert(!empty.owned);
    tilly_owned_string_destroy(&empty);
    assert(empty.data == nullptr && empty.size == 0);
    tilly_owned_string_destroy(nullptr);
}

static void test_scalars() {
    tilly_value_t nil = tilly_value_nil();
    assert(tilly_value_is_nil(&nil));
    assert(tilly_value_is_nil(nullptr));
    assert(!tilly_value_is_truthy(&nil));
    assert(std::strcmp(tilly_value_kind_name(&nil), "nil") == 0);

    tilly_value_t yes = tilly_value_bool(1);
    tilly_value_t no = tilly_value_bool(0);
    assert(yes.kind == TILLY_VALUE_BOOL);
    assert(tilly_value_is_truthy(&yes));
    assert(!tilly_value_is_truthy(&no));
    assert(std::strcmp(tilly_value_kind_name(&yes), "boolean") == 0);

    int boolean = -1;
    assert(tilly_value_as_bool(&yes, &boolean) == 1);
    assert(boolean == 1);
    assert(tilly_value_as_bool(&no, &boolean) == 1);
    assert(boolean == 0);
    assert(tilly_value_as_bool(&nil, &boolean) == 0);
    assert(tilly_value_as_bool(nullptr, &boolean) == 0);
    assert(tilly_value_as_bool(&yes, nullptr) == 0);

    tilly_value_t number = tilly_value_int(-42);
    assert(std::strcmp(tilly_value_kind_name(&number), "integer") == 0);
    assert(tilly_value_is_truthy(&number));
    int64_t integer = 0;
    assert(tilly_value_as_int(&number, &integer) == 1);
    assert(integer == -42);
    /* Bool is not an integer and REAL is not narrowed. */
    assert(tilly_value_as_int(&yes, &integer) == 0);
    assert(tilly_value_as_int(&number, nullptr) == 0);

    tilly_value_t minimum = tilly_value_int(INT64_MIN);
    tilly_owned_string_t text{};
    assert(tilly_value_as_string(&minimum, &text) == 1);
    assert(owned_text(text) == "-9223372036854775808");
    tilly_owned_string_destroy(&text);

    tilly_value_t real = tilly_value_real(1.5);
    assert(std::strcmp(tilly_value_kind_name(&real), "real") == 0);
    double value = 0.0;
    assert(tilly_value_as_real(&real, &value) == 1);
    assert(value == 1.5);
    /* INT is never widened to REAL. */
    assert(tilly_value_as_real(&number, &value) == 0);
    assert(tilly_value_as_real(nullptr, &value) == 0);

    tilly_value_t handle = tilly_value_handle(9007199254740993ull);
    assert(std::strcmp(tilly_value_kind_name(&handle), "handle") == 0);
    assert(tilly_value_as_string(&handle, &text) == 1);
    assert(owned_text(text) == "9007199254740993");
    tilly_owned_string_destroy(&text);

    int callable_storage = 0;
    tilly_value_t callable = tilly_value_callable(&callable_storage);
    assert(callable.as.callable == &callable_storage);
    assert(std::strcmp(tilly_value_kind_name(&callable), "function") == 0);
    assert(tilly_value_as_string(&callable, &text) == 1);
    assert(owned_text(text) == "function");
    tilly_owned_string_destroy(&text);
}

static void test_string_values() {
    tilly_status_t status = TILLY_FAIL;
    tilly_value_t text = tilly_value_string(TILLY_STRING("hello"), &status);
    assert(status == TILLY_OK);
    assert(text.kind == TILLY_VALUE_STRING);
    assert(text.flags & TILLY_VALUE_FLAG_OWNED);
    assert(text.as.string.size == 5);
    assert(std::memcmp(text.as.string.data, "hello", 5) == 0);
    assert(tilly_value_is_truthy(&text));

    tilly_owned_string_t rendered{};
    assert(tilly_value_as_string(&text, &rendered) == 1);
    assert(rendered.owned == 1);
    assert(rendered.data != text.as.string.data);
    assert(owned_text(rendered) == "hello");
    tilly_owned_string_destroy(&rendered);

    /* Embedded NULs survive and the size stays exact. */
    const char embedded[] = {'a', '\0', 'b'};
    tilly_value_t binary = tilly_value_string(tilly_string_t{embedded, sizeof embedded},
                                              &status);
    assert(status == TILLY_OK);
    assert(binary.as.string.size == 3);
    assert(std::memcmp(binary.as.string.data, embedded, 3) == 0);
    assert(tilly_value_as_string(&binary, &rendered) == 1);
    assert(rendered.size == 3);
    assert(std::memcmp(rendered.data, embedded, 3) == 0);
    tilly_owned_string_destroy(&rendered);

    tilly_value_t cstr = tilly_value_string_cstr("c string", &status);
    assert(status == TILLY_OK);
    assert(cstr.as.string.size == 8);
    assert(tilly_value_as_string(&cstr, &rendered) == 1);
    assert(owned_text(rendered) == "c string");
    tilly_owned_string_destroy(&rendered);

    /* A NULL data pointer is treated as the empty string. */
    tilly_value_t missing = tilly_value_string(tilly_string_t{nullptr, 0}, &status);
    assert(status == TILLY_OK);
    assert(missing.kind == TILLY_VALUE_STRING);
    assert(missing.as.string.size == 0);
    tilly_value_destroy(&missing);

    tilly_value_destroy(&cstr);
    assert(tilly_value_is_nil(&cstr));
    tilly_value_destroy(&binary);
    tilly_value_destroy(&text);
    assert(tilly_value_is_nil(&text));

    /* Destroying a zeroed record and NULL are both safe. */
    tilly_value_t zeroed{};
    tilly_value_destroy(&zeroed);
    tilly_value_destroy(nullptr);
}

static void test_clone() {
    tilly_status_t status = TILLY_FAIL;
    tilly_value_t original = tilly_value_string(TILLY_STRING("deep copy"), &status);
    assert(status == TILLY_OK);

    tilly_value_t copy = tilly_value_clone(&original);
    assert(copy.kind == TILLY_VALUE_STRING);
    assert(copy.flags & TILLY_VALUE_FLAG_OWNED);
    assert(copy.as.string.data != original.as.string.data);
    assert(copy.as.string.size == original.as.string.size);
    assert(std::memcmp(copy.as.string.data, original.as.string.data, copy.as.string.size) == 0);

    tilly_value_destroy(&original);
    /* The clone still owns valid bytes after the original is gone. */
    tilly_owned_string_t rendered{};
    assert(tilly_value_as_string(&copy, &rendered) == 1);
    assert(owned_text(rendered) == "deep copy");
    tilly_owned_string_destroy(&rendered);
    tilly_value_destroy(&copy);

    /* Borrowed strings are cloned shallowly and never freed. */
    tilly_value_t borrowed{};
    borrowed.kind = TILLY_VALUE_STRING;
    borrowed.as.string.data = "borrowed";
    borrowed.as.string.size = 8;
    tilly_value_t borrowed_copy = tilly_value_clone(&borrowed);
    assert(borrowed_copy.as.string.data == borrowed.as.string.data);
    assert((borrowed_copy.flags & TILLY_VALUE_FLAG_OWNED) == 0);
    tilly_value_destroy(&borrowed_copy);
    assert(std::memcmp(borrowed.as.string.data, "borrowed", 8) == 0);

    tilly_value_t scalars[] = {tilly_value_bool(1), tilly_value_int(9),
                               tilly_value_real(-0.5), tilly_value_handle(3),
                               tilly_value_callable(nullptr)};
    for (const tilly_value_t &scalar : scalars) {
        tilly_value_t clone = tilly_value_clone(&scalar);
        assert(clone.kind == scalar.kind);
        assert(clone.flags == scalar.flags);
        assert(clone.ops == scalar.ops);
        assert(clone.host == scalar.host);
    }
    tilly_value_t nil_clone = tilly_value_clone(nullptr);
    assert(tilly_value_is_nil(&nil_clone));

    /* Host values clone and destroy through the operations table. */
    int host_target = 0;
    tilly_value_t host = tilly_value_host(&host_target, &kOps);
    assert(std::strcmp(tilly_value_kind_name(&host), "widget") == 0);

    clone_storage = host;
    tilly_value_t host_copy = tilly_value_clone(&host);
    assert(host_clone_calls == 1);
    assert(host_copy.kind == TILLY_VALUE_HOST);
    assert(host_copy.host == &host_target);
    assert(host_copy.ops == &kOps);

    int boolean = 0;
    assert(tilly_value_as_bool(&host, &boolean) == 1 && boolean == 1);
    int64_t integer = 0;
    assert(tilly_value_as_int(&host, &integer) == 1 && integer == 7);
    tilly_owned_string_t rendered_host{};
    assert(tilly_value_as_string(&host, &rendered_host) == 1);
    assert(owned_text(rendered_host) == "widget#3");
    tilly_owned_string_destroy(&rendered_host);

    tilly_value_destroy(&host);
    assert(host_destroy_calls == 1);
    assert(host_last_destroyed == &host_target);
    assert(tilly_value_is_nil(&host));
    tilly_value_destroy(&host_copy);

    /* A host without an ops table falls back to the generic name. */
    tilly_value_t bare = tilly_value_host(nullptr, nullptr);
    assert(std::strcmp(tilly_value_kind_name(&bare), "host") == 0);
    tilly_owned_string_t bare_text{};
    assert(tilly_value_as_string(&bare, &bare_text) == 1);
    assert(owned_text(bare_text) == "host");
    tilly_owned_string_destroy(&bare_text);
    tilly_value_destroy(&bare);
}

static void test_renderings() {
    tilly_owned_string_t text{};
    tilly_value_t nil = tilly_value_nil();
    assert(tilly_value_as_string(&nil, &text) == 1);
    assert(owned_text(text) == "nil");
    tilly_owned_string_destroy(&text);

    tilly_value_t yes = tilly_value_bool(1);
    tilly_value_t no = tilly_value_bool(0);
    assert(tilly_value_as_string(&yes, &text) == 1);
    assert(owned_text(text) == "true");
    tilly_owned_string_destroy(&text);
    assert(tilly_value_as_string(&no, &text) == 1);
    assert(owned_text(text) == "false");
    tilly_owned_string_destroy(&text);

    tilly_value_t real = tilly_value_real(0.25);
    assert(tilly_value_as_string(&real, &text) == 1);
    assert(owned_text(text) == "0.25");
    tilly_owned_string_destroy(&text);

    assert(tilly_value_as_string(nullptr, &text) == 0);
    assert(text.data == nullptr && text.size == 0 && text.owned == 0);
    assert(tilly_value_as_string(&nil, nullptr) == 0);
}

int main() {
    test_status_and_strings();
    test_scalars();
    test_string_values();
    test_clone();
    test_renderings();
    std::puts("value tests passed");
    return 0;
}
