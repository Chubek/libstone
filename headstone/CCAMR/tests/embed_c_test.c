/* CCAMR C ABI test: compiled as C11 with -Wall -Wextra -Werror and linked
 * against exactly one C++ translation unit that defines
 * `CCAMR_C_IMPLEMENTATION` (tests/embed_test.cpp built with
 * -DCCAMR_EMBED_C_SHIM). Nothing here may throw: every call returns a
 * `ccamr_status` and the test asserts on it.
 *
 * Covered: every public entry point of ABI 1.0 in `ccamr_c.h` — open/close,
 * execution, the tagged value transport in both directions, constructors and
 * accessors, C callback registration with userdata, single- and multi-result
 * calls, the owned value-list lifetime (including a detected double release),
 * raw table accessors, the frozen enumerator values and `ccamr_value` layout,
 * the error codes, and the guarantee that a C++ exception raised inside the
 * implementation becomes a status instead of unwinding through `extern "C"`.
 */

#include "ccamr/ccamr_c.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CCAMR_CHECK(condition)                                                       \
    do {                                                                             \
        if (!(condition)) {                                                          \
            fprintf(stderr, "FAILED: %s (line %d)\n", #condition, (int)__LINE__);    \
            ++failures;                                                              \
        }                                                                            \
    } while (0)

/* Adds its integer arguments. Returns one result. */
static ccamr_status c_add(ccamr_state *state, void *userdata, const ccamr_value *args,
                          size_t argc, ccamr_value *results, size_t capacity, size_t *count) {
    int64_t total = 0;
    size_t i = 0;
    (void)state;
    if (userdata == NULL || results == NULL || capacity < 1 || count == NULL)
        return CCAMR_STATUS_INVALID_ARGUMENT;
    for (i = 0; i < argc; ++i) {
        int64_t value = 0;
        if (ccamr_value_to_integer(&args[i], &value) != CCAMR_STATUS_OK)
            return CCAMR_STATUS_INVALID_ARGUMENT;
        total += value;
    }
    *((int *)userdata) += 1; /* proves the userdata pointer reached the callback */
    results[0] = ccamr_value_integer(total);
    *count = 1;
    return CCAMR_STATUS_OK;
}

/* Returns two results: the argument count and the first argument's tag name. */
static ccamr_status c_pair(ccamr_state *state, void *userdata, const ccamr_value *args,
                           size_t argc, ccamr_value *results, size_t capacity, size_t *count) {
    (void)state;
    (void)userdata;
    (void)args;
    if (results == NULL || capacity < 2 || count == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    results[0] = ccamr_value_integer((int64_t)argc);
    results[1] = ccamr_value_boolean(argc > 0);
    *count = 2;
    return CCAMR_STATUS_OK;
}

/* Fails with a message recorded through the ABI. */
static ccamr_status c_fail(ccamr_state *state, void *userdata, const ccamr_value *args,
                           size_t argc, ccamr_value *results, size_t capacity, size_t *count) {
    size_t *calls = (size_t *)userdata;
    (void)argc;
    (void)args;
    (void)results;
    (void)capacity;
    if (calls != NULL) *calls += 1;
    if (count != NULL) *count = 0;
    (void)ccamr_report_error(state, CCAMR_STATUS_RUNTIME_ERROR, "c_fail: expected failure");
    return CCAMR_STATUS_RUNTIME_ERROR;
}

/* Reads and writes a table supplied by Lua using the raw accessors, iterates
 * it with ccamr_next and returns a freshly allocated table. */
static ccamr_status c_table_probe(ccamr_state *state, void *userdata, const ccamr_value *args,
                                  size_t argc, ccamr_value *results, size_t capacity,
                                  size_t *count) {
    ccamr_value key;
    ccamr_value value;
    ccamr_value answer;
    ccamr_value result;
    ccamr_value probe;
    size_t length = 0;
    size_t entries = 0;
    int done = 0;
    (void)userdata;
    if (state == NULL || args == NULL || argc < 1 || results == NULL || capacity < 1 ||
        count == NULL)
        return CCAMR_STATUS_INVALID_ARGUMENT;
    if (ccamr_value_tag(&args[0]) != CCAMR_TAG_TABLE) return CCAMR_STATUS_INVALID_ARGUMENT;
    if (ccamr_gettable(state, &args[0], NULL, &answer) != CCAMR_STATUS_INVALID_ARGUMENT)
        return CCAMR_STATUS_RUNTIME_ERROR; /* NULL key is rejected */
    {
        const ccamr_value answer_key = ccamr_value_string("answer", 6);
        if (ccamr_gettable(state, &args[0], &answer_key, &answer) != CCAMR_STATUS_OK)
            return CCAMR_STATUS_RUNTIME_ERROR;
        if (ccamr_value_tag(&answer) != CCAMR_TAG_INTEGER || answer.as.integer != 42)
            return CCAMR_STATUS_RUNTIME_ERROR;
        if (ccamr_rawlen(state, &args[0], &length) != CCAMR_STATUS_OK || length != 3)
            return CCAMR_STATUS_RUNTIME_ERROR;
        probe = ccamr_value_integer(7);
        if (ccamr_settable(state, &args[0], &answer_key, &probe) != CCAMR_STATUS_OK)
            return CCAMR_STATUS_RUNTIME_ERROR;
    }
    key = ccamr_value_nil();
    value = ccamr_value_nil();
    while (!done) {
        ccamr_value next_key = ccamr_value_nil();
        ccamr_value next_value = ccamr_value_nil();
        const ccamr_status status = ccamr_next(state, &args[0], &key, &next_key, &next_value, &done);
        if (status != CCAMR_STATUS_OK) return status;
        if (!done) {
            ++entries;
            key = next_key; /* the key bytes stay valid until the next call */
            value = next_value;
            (void)value;
        }
    }
    if (entries != 4) return CCAMR_STATUS_RUNTIME_ERROR;
    if (ccamr_newtable(state, &result) != CCAMR_STATUS_OK) return CCAMR_STATUS_RUNTIME_ERROR;
    {
        const ccamr_value answer_key = ccamr_value_string("answer", 6);
        const ccamr_value entries_key = ccamr_value_string("entries", 7);
        const ccamr_value entries_value = ccamr_value_integer((int64_t)entries);
        const ccamr_value length_value = ccamr_value_integer((int64_t)length);
        if (ccamr_gettable(state, &args[0], &answer_key, &answer) != CCAMR_STATUS_OK)
            return CCAMR_STATUS_RUNTIME_ERROR;
        if (ccamr_settable(state, &result, &answer_key, &answer) != CCAMR_STATUS_OK)
            return CCAMR_STATUS_RUNTIME_ERROR;
        if (ccamr_settable(state, &result, &entries_key, &entries_value) != CCAMR_STATUS_OK)
            return CCAMR_STATUS_RUNTIME_ERROR;
        const ccamr_value index_one = ccamr_value_integer(1);
        if (ccamr_settable(state, &result, &index_one, &length_value) != CCAMR_STATUS_OK)
            return CCAMR_STATUS_RUNTIME_ERROR;
    }
    results[0] = result;
    *count = 1;
    return CCAMR_STATUS_OK;
}

static void check_value_transport(ccamr_state *state) {
    ccamr_value value = ccamr_value_nil();
    int64_t integer = 0;
    int truth = -1;
    size_t size = 0;
    const char *bytes = NULL;

    CCAMR_CHECK(ccamr_execute_string(state, "return 41 + 1") == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_result(state, &value) == CCAMR_STATUS_OK);
    CCAMR_CHECK(value.tag == CCAMR_TAG_INTEGER);
    CCAMR_CHECK(value.as.integer == 42);
    CCAMR_CHECK(ccamr_value_to_integer(&value, &integer) == CCAMR_STATUS_OK && integer == 42);

    /* ABI 1.0 uses unchecked compilation; Lua can still use the typing library. */
    CCAMR_CHECK(ccamr_execute_string(state,
        "local n: String = 21; "
        "local twice = typing.NewTerm('Twice', function(x) return x * 2 end); "
        "return twice(n)") == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_result(state, &value) == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_value_to_integer(&value, &integer) == CCAMR_STATUS_OK && integer == 42);

    CCAMR_CHECK(ccamr_execute_string(state, "return 1.25") == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_NUMBER);
    CCAMR_CHECK(value.as.number == 1.25);
    CCAMR_CHECK(ccamr_value_to_integer(&value, &integer) == CCAMR_STATUS_INVALID_ARGUMENT);

    CCAMR_CHECK(ccamr_execute_string(state, "return 'hi'") == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_STRING);
    bytes = ccamr_value_string_bytes(&value, &size);
    CCAMR_CHECK(bytes != NULL && size == 2 && memcmp(bytes, "hi", 2) == 0);

    CCAMR_CHECK(ccamr_execute_string(state, "return true") == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_BOOLEAN);
    CCAMR_CHECK(value.as.boolean == 1);
    CCAMR_CHECK(ccamr_value_to_boolean(&value, &truth) == CCAMR_STATUS_OK && truth == 1);

    CCAMR_CHECK(ccamr_execute_string(state, "return nil") == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.tag == CCAMR_TAG_NIL);
    CCAMR_CHECK(ccamr_value_to_boolean(&value, &truth) == CCAMR_STATUS_OK && truth == 0);

    /* Globals round-trip through the same transport. */
    {
        const ccamr_value name = ccamr_value_string("c-abi", 5);
        const ccamr_value number = ccamr_value_integer(7);
        CCAMR_CHECK(ccamr_global_set(state, "who", &name) == CCAMR_STATUS_OK);
        CCAMR_CHECK(ccamr_global_get(state, "who", &value) == CCAMR_STATUS_OK);
        bytes = ccamr_value_string_bytes(&value, &size);
        CCAMR_CHECK(bytes != NULL && size == 5 && memcmp(bytes, "c-abi", 5) == 0);
        CCAMR_CHECK(ccamr_global_set(state, "seven", &number) == CCAMR_STATUS_OK);
        CCAMR_CHECK(ccamr_global_get(state, "seven", &value) == CCAMR_STATUS_OK &&
                    value.tag == CCAMR_TAG_INTEGER && value.as.integer == 7);
    }

    CCAMR_CHECK(strcmp(ccamr_tag_name(CCAMR_TAG_STRING), "string") == 0);
    CCAMR_CHECK(strcmp(ccamr_status_name(CCAMR_STATUS_LIMIT_EXCEEDED), "limit_exceeded") == 0);
    CCAMR_CHECK(ccamr_abi_version() == CCAMR_C_ABI_VERSION);
}

static void check_registration(ccamr_state *state) {
    int calls = 0;
    size_t failures_before = 0;
    size_t call_count = 0;
    ccamr_value args[2];
    ccamr_value results[2];

    CCAMR_CHECK(ccamr_register_function(state, "c_add", &c_add, &calls) == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_register_function(state, "c_pair", &c_pair, NULL) == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_register_function(state, "c_add", &c_add, &calls) ==
                CCAMR_STATUS_INVALID_ARGUMENT); /* duplicate */
    CCAMR_CHECK(ccamr_register_function(NULL, "x", &c_add, NULL) == CCAMR_STATUS_INVALID_ARGUMENT);

    args[0] = ccamr_value_integer(20);
    args[1] = ccamr_value_integer(22);
    CCAMR_CHECK(ccamr_call(state, "c_add", args, 2, results, 2, &call_count) == CCAMR_STATUS_OK);
    CCAMR_CHECK(call_count == 1 && results[0].tag == CCAMR_TAG_INTEGER && results[0].as.integer == 42);
    CCAMR_CHECK(calls == 1); /* userdata reached the callback */

    /* The same callback is reachable from Lua source. */
    CCAMR_CHECK(ccamr_execute_string(state, "return c_add(1, 2)") == CCAMR_STATUS_OK);
    {
        ccamr_value value = ccamr_value_nil();
        CCAMR_CHECK(ccamr_result(state, &value) == CCAMR_STATUS_OK && value.as.integer == 3);
    }

    /* Multi-result delivery with explicit truncation. */
    CCAMR_CHECK(ccamr_call(state, "c_pair", args, 2, results, 2, &call_count) == CCAMR_STATUS_OK);
    CCAMR_CHECK(call_count == 2 && results[0].as.integer == 2 && results[1].as.boolean == 1);
    CCAMR_CHECK(ccamr_call(state, "c_pair", args, 2, results, 1, &call_count) == CCAMR_STATUS_OK &&
                call_count == 1);

    /* Value-list transport: every result is retained until release, and the
     * list owns its string payloads. */
    {
        ccamr_values *list = NULL;
        ccamr_value element = ccamr_value_nil();
        size_t list_count = 0;
        CCAMR_CHECK(ccamr_call_values(state, "c_pair", args, 2, &list) == CCAMR_STATUS_OK);
        CCAMR_CHECK(list != NULL);
        CCAMR_CHECK(ccamr_values_count(list, &list_count) == CCAMR_STATUS_OK && list_count == 2);
        CCAMR_CHECK(ccamr_values_get(list, 0, &element) == CCAMR_STATUS_OK &&
                    element.tag == CCAMR_TAG_INTEGER && element.as.integer == 2);
        CCAMR_CHECK(ccamr_values_get(list, 1, &element) == CCAMR_STATUS_OK &&
                    element.tag == CCAMR_TAG_BOOLEAN && element.as.boolean == 1);
        CCAMR_CHECK(ccamr_values_get(list, 2, &element) == CCAMR_STATUS_INVALID_ARGUMENT);
        CCAMR_CHECK(ccamr_values_release(list) == CCAMR_STATUS_OK);
        /* A second release is a detected error, not a double free, and a
         * released handle refuses to be read. */
        CCAMR_CHECK(ccamr_values_release(list) == CCAMR_STATUS_INVALID_ARGUMENT);
        CCAMR_CHECK(ccamr_values_count(list, &list_count) == CCAMR_STATUS_INVALID_ARGUMENT);
        CCAMR_CHECK(ccamr_values_get(list, 0, &element) == CCAMR_STATUS_INVALID_ARGUMENT);
        CCAMR_CHECK(ccamr_values_release(NULL) == CCAMR_STATUS_INVALID_ARGUMENT);
        CCAMR_CHECK(ccamr_call_values(state, "missing", NULL, 0, &list) ==
                    CCAMR_STATUS_INVALID_ARGUMENT);
        CCAMR_CHECK(list == NULL);
    }

    /* Raw table accessors: called from Lua with a real table handle. */
    CCAMR_CHECK(ccamr_register_function(state, "c_table_probe", &c_table_probe, NULL) ==
                CCAMR_STATUS_OK);
    {
        ccamr_value value = ccamr_value_nil();
        CCAMR_CHECK(ccamr_execute_string(
                        state,
                        "local t = {10, 20, 30, answer = 42};"
                        "local out = c_table_probe(t);"
                        "return out.answer + out.entries + out[1] + t.answer") ==
                    CCAMR_STATUS_OK);
        /* out.answer is the post-probe value 7; entries=4, out[1]=3, t.answer=7. */
        CCAMR_CHECK(ccamr_result(state, &value) == CCAMR_STATUS_OK &&
                    value.tag == CCAMR_TAG_INTEGER && value.as.integer == 21);
    }
    {
        size_t length = 99;
        ccamr_value integer = ccamr_value_integer(1);
        CCAMR_CHECK(ccamr_rawlen(state, &integer, &length) == CCAMR_STATUS_INVALID_ARGUMENT &&
                    length == 0);
        CCAMR_CHECK(ccamr_newtable(state, NULL) == CCAMR_STATUS_INVALID_ARGUMENT);
    }

    CCAMR_CHECK(ccamr_call(state, "missing", NULL, 0, NULL, 0, &call_count) ==
                CCAMR_STATUS_INVALID_ARGUMENT);

    /* Error path: a failing callback returns a status and a message. */
    CCAMR_CHECK(ccamr_register_function(state, "c_fail", &c_fail, &failures_before) ==
                CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_call(state, "c_fail", NULL, 0, NULL, 0, &call_count) ==
                CCAMR_STATUS_RUNTIME_ERROR);
    {
        const char *message = ccamr_error(state, NULL, NULL);
        CCAMR_CHECK(message != NULL && strcmp(message, "c_fail: expected failure") == 0);
    }

    /* Error path: a C++ exception raised inside the implementation is
     * converted, so no exception crosses `extern "C"`. `c_add` with a string
     * argument hits the conversion failure inside the callback first, and the
     * VM error path below exercises the implementation's own throw sites. */
    args[0] = ccamr_value_string("not an integer", 14);
    CCAMR_CHECK(ccamr_call(state, "c_add", args, 1, results, 1, &call_count) ==
                CCAMR_STATUS_INVALID_ARGUMENT);
    CCAMR_CHECK(ccamr_call(state, NULL, NULL, 0, NULL, 0, &call_count) ==
                CCAMR_STATUS_INVALID_ARGUMENT);

    /* Lua-level failures: runtime and compile errors keep their codes. */
    CCAMR_CHECK(ccamr_execute_string(state, "local t = nil; return t.field") ==
                CCAMR_STATUS_RUNTIME_ERROR);
    CCAMR_CHECK(ccamr_execute_string(state, "local") == CCAMR_STATUS_COMPILE_ERROR);
    {
        size_t line = 0;
        size_t column = 0;
        CCAMR_CHECK(ccamr_error(state, &line, &column) != NULL);
        CCAMR_CHECK(line == 1 && column == 6);
    }
}

/* Frozen-layout and pure-value contract of ABI 1.0. These are the guarantees
 * docs/embedding.md publishes: enumerator values, tag at offset 0, one shared
 * union body, and every constructor/accessor behaving as a pure C function. */
_Static_assert(sizeof(ccamr_tag) == sizeof(int), "ccamr_tag must be an int-sized enum");
_Static_assert(sizeof(ccamr_status) == sizeof(int), "ccamr_status must be an int-sized enum");
_Static_assert(offsetof(ccamr_value, tag) == 0, "tag is the first member of ccamr_value");
_Static_assert(offsetof(ccamr_value, as) >= sizeof(ccamr_tag),
               "the union follows the tag");
_Static_assert(offsetof(ccamr_value, as.integer) == offsetof(ccamr_value, as),
               "every union payload starts at the union offset");
_Static_assert(offsetof(ccamr_value, as.string) == offsetof(ccamr_value, as),
               "string payload shares the union");
_Static_assert(CCAMR_C_ABI_VERSION == 10000, "ABI 1.0 packed value is frozen");

static void check_abi_contract(void) {
    ccamr_value value;
    ccamr_tag tag = CCAMR_TAG_NIL;
    ccamr_status status = CCAMR_STATUS_OK;
    double number = 0.0;
    int64_t integer = 0;
    int truth = -1;

    /* Frozen enumerator values: a stored/transported code keeps its meaning. */
    CCAMR_CHECK(CCAMR_STATUS_OK == 0 && CCAMR_STATUS_COMPILE_ERROR == 1);
    CCAMR_CHECK(CCAMR_STATUS_RUNTIME_ERROR == 2 && CCAMR_STATUS_LIMIT_EXCEEDED == 3);
    CCAMR_CHECK(CCAMR_STATUS_UNSUPPORTED == 4 && CCAMR_STATUS_INVALID_ARGUMENT == 5);
    CCAMR_CHECK(CCAMR_STATUS_OUT_OF_MEMORY == 6 && CCAMR_STATUS_CLOSED == 7);
    CCAMR_CHECK(CCAMR_TAG_NIL == 0 && CCAMR_TAG_BOOLEAN == 1 && CCAMR_TAG_INTEGER == 2);
    CCAMR_CHECK(CCAMR_TAG_NUMBER == 3 && CCAMR_TAG_STRING == 4 && CCAMR_TAG_TABLE == 5);
    CCAMR_CHECK(CCAMR_TAG_FUNCTION == 6 && CCAMR_TAG_USERDATA == 7 && CCAMR_TAG_THREAD == 8);

    /* Constants have stable names, and never return NULL. */
    for (status = CCAMR_STATUS_OK; status <= CCAMR_STATUS_CLOSED;
         status = (ccamr_status)((int)status + 1))
        CCAMR_CHECK(ccamr_status_name(status) != NULL);
    for (tag = CCAMR_TAG_NIL; tag <= CCAMR_TAG_THREAD; tag = (ccamr_tag)((int)tag + 1))
        CCAMR_CHECK(ccamr_tag_name(tag) != NULL);
    CCAMR_CHECK(strcmp(ccamr_status_name(CCAMR_STATUS_CLOSED), "closed") == 0);
    CCAMR_CHECK(strcmp(ccamr_tag_name(CCAMR_TAG_THREAD), "thread") == 0);

    /* Pure value constructors: no state, no allocation, no callback. */
    value = ccamr_value_nil();
    CCAMR_CHECK(ccamr_value_tag(&value) == CCAMR_TAG_NIL && ccamr_value_is_nil(&value));
    CCAMR_CHECK(!ccamr_value_is_table(&value) && !ccamr_value_is_function(&value));
    value = ccamr_value_number(2.5);
    CCAMR_CHECK(ccamr_value_tag(&value) == CCAMR_TAG_NUMBER);
    CCAMR_CHECK(ccamr_value_to_number(&value, &number) == CCAMR_STATUS_OK && number == 2.5);
    CCAMR_CHECK(ccamr_value_to_integer(&value, &integer) == CCAMR_STATUS_INVALID_ARGUMENT);
    value = ccamr_value_integer(-7);
    CCAMR_CHECK(ccamr_value_to_number(&value, &number) == CCAMR_STATUS_OK && number == -7.0);
    value = ccamr_value_boolean(0);
    CCAMR_CHECK(ccamr_value_to_boolean(&value, &truth) == CCAMR_STATUS_OK && truth == 0);
    value = ccamr_value_boolean(5); /* normalised to 1 */
    CCAMR_CHECK(value.as.boolean == 1);
    value = ccamr_value_handle(CCAMR_TAG_TABLE, (const void *)&value);
    CCAMR_CHECK(ccamr_value_is_table(&value) && value.as.object.handle == (const void *)&value);
    value = ccamr_value_handle(CCAMR_TAG_FUNCTION, NULL);
    CCAMR_CHECK(ccamr_value_is_function(&value) && !ccamr_value_is_table(&value));
    /* A string that contains an embedded NUL is transported with its length. */
    value = ccamr_value_string("a\0b", 3);
    {
        size_t size = 0;
        const char *bytes = ccamr_value_string_bytes(&value, &size);
        CCAMR_CHECK(bytes != NULL && size == 3 && bytes[0] == 'a' && bytes[2] == 'b');
    }
    /* Accessor argument checks are statuses, never crashes. */
    CCAMR_CHECK(ccamr_value_tag(NULL) == CCAMR_TAG_NIL);
    CCAMR_CHECK(ccamr_value_string_bytes(&value, NULL) != NULL); /* size is optional */
    {
        const ccamr_value nil = ccamr_value_nil();
        CCAMR_CHECK(ccamr_value_string_bytes(&nil, NULL) == NULL);
    }
    CCAMR_CHECK(ccamr_value_to_integer(NULL, &integer) == CCAMR_STATUS_INVALID_ARGUMENT);
    CCAMR_CHECK(ccamr_value_to_number(&value, NULL) == CCAMR_STATUS_INVALID_ARGUMENT);
    CCAMR_CHECK(ccamr_tag_name((ccamr_tag)99) != NULL);
    CCAMR_CHECK(ccamr_status_name((ccamr_status)99) != NULL);
    CCAMR_CHECK(ccamr_options_default(NULL) == CCAMR_STATUS_INVALID_ARGUMENT);
    CCAMR_CHECK(ccamr_error(NULL, NULL, NULL) == NULL);
    CCAMR_CHECK(ccamr_abi_version() == CCAMR_C_ABI_VERSION);
}

int main(void) {
    ccamr_options options;
    ccamr_state *first = NULL;
    ccamr_state *second = NULL;
    int shutdown_calls = 0;

    CCAMR_CHECK(ccamr_abi_version() == CCAMR_C_ABI_VERSION);
    CCAMR_CHECK(ccamr_options_default(&options) == CCAMR_STATUS_OK);
    CCAMR_CHECK(options.instructions > 0 && options.allow_io == 0);
    CCAMR_CHECK(ccamr_options_default(NULL) == CCAMR_STATUS_INVALID_ARGUMENT);
    CCAMR_CHECK(ccamr_open(NULL, NULL) == CCAMR_STATUS_INVALID_ARGUMENT);

    CCAMR_CHECK(ccamr_open(&options, &first) == CCAMR_STATUS_OK && first != NULL);
    CCAMR_CHECK(ccamr_open(NULL, &second) == CCAMR_STATUS_OK && second != NULL);
    CCAMR_CHECK(ccamr_execute(NULL, "return 1", 8) == CCAMR_STATUS_INVALID_ARGUMENT);
    CCAMR_CHECK(ccamr_close(NULL) == CCAMR_STATUS_INVALID_ARGUMENT);

    check_abi_contract();
    check_value_transport(first);
    check_registration(first);

    /* States are isolated: the second one never sees the first's work. */
    {
        ccamr_value value = ccamr_value_nil();
        size_t calls = 99;
        CCAMR_CHECK(ccamr_global_get(second, "who", &value) == CCAMR_STATUS_OK &&
                    value.tag == CCAMR_TAG_NIL);
        CCAMR_CHECK(ccamr_call(second, "c_add", NULL, 0, NULL, 0, &calls) ==
                    CCAMR_STATUS_INVALID_ARGUMENT);
        CCAMR_CHECK(ccamr_error(second, NULL, NULL) == NULL);
    }

    /* Bounded limits are enforced through the C options struct. */
    {
        ccamr_options small;
        ccamr_state *limited = NULL;
        CCAMR_CHECK(ccamr_options_default(&small) == CCAMR_STATUS_OK);
        small.instructions = 1;
        CCAMR_CHECK(ccamr_open(&small, &limited) == CCAMR_STATUS_OK && limited != NULL);
        CCAMR_CHECK(ccamr_execute_string(limited, "return 1") == CCAMR_STATUS_LIMIT_EXCEEDED);
        CCAMR_CHECK(ccamr_error(limited, NULL, NULL) != NULL);
        CCAMR_CHECK(ccamr_close(limited) == CCAMR_STATUS_OK);
    }

    CCAMR_CHECK(ccamr_close(first) == CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_register_function(second, "on_shutdown", &c_add, &shutdown_calls) ==
                CCAMR_STATUS_OK);
    CCAMR_CHECK(ccamr_execute_string(second,
        "keep = setmetatable({}, {__gc = function() on_shutdown(42) end})") == CCAMR_STATUS_OK);
    CCAMR_CHECK(shutdown_calls == 1); /* per-execution VM has closed */
    CCAMR_CHECK(ccamr_close(second) == CCAMR_STATUS_OK);
    CCAMR_CHECK(shutdown_calls == 1);

    if (failures != 0) {
        fprintf(stderr, "embed_c: %d check(s) failed\n", failures);
        return 1;
    }
    printf("embed_c tests passed\n");
    return 0;
}
