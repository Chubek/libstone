#include "aggregate_fixture.h"
#include "sequentir/interop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if(!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        abort(); \
    } \
} while(0)

static void check_status(seq_context *ctx, int status, const char *error) {
    if(error ? (!status || !strstr(seq_error(ctx), error)) : status) {
        fprintf(stderr, "status %d, expected %s, error: %s\n",
                status, error ? error : "success", seq_error(ctx));
        abort();
    }
}

static const seq_ffi_value_type u32_type = {SEQ_FFI_U32, NULL};
static const seq_ffi_field pair_fields[] = {
    {offsetof(fixture_pair, flag), {SEQ_FFI_BOOL, NULL}},
    {offsetof(fixture_pair, word), {SEQ_FFI_U32, NULL}}
};
static const seq_ffi_struct pair_layout = {
    sizeof(fixture_pair), _Alignof(fixture_pair), pair_fields, 2
};
static const seq_ffi_field vector_fields[] = {
    {offsetof(fixture_vector, x), {SEQ_FFI_DOUBLE, NULL}},
    {offsetof(fixture_vector, y), {SEQ_FFI_DOUBLE, NULL}}
};
static const seq_ffi_struct vector_layout = {
    sizeof(fixture_vector), _Alignof(fixture_vector), vector_fields, 2
};
static const seq_ffi_field record_fields[] = {
    {offsetof(fixture_record, prefix), {SEQ_FFI_U8, NULL}},
    {offsetof(fixture_record, pair), {SEQ_FFI_STRUCT, &pair_layout}},
    {offsetof(fixture_record, vector), {SEQ_FFI_STRUCT, &vector_layout}},
    {offsetof(fixture_record, scale), {SEQ_FFI_FLOAT, NULL}},
    {offsetof(fixture_record, stamp), {SEQ_FFI_U64, NULL}}
};
static const seq_ffi_struct record_layout = {
    sizeof(fixture_record), _Alignof(fixture_record), record_fields, 5
};
static const seq_ffi_value_type record_type = {SEQ_FFI_STRUCT, &record_layout};

static void bind_shift(seq_context *ctx, const char *module) {
    seq_ffi_field fields[] = {pair_fields[0], pair_fields[1]};
    seq_ffi_struct layout = pair_layout;
    layout.fields = fields;
    seq_ffi_value_type result = {SEQ_FFI_STRUCT, &layout};
    seq_ffi_value_type args[] = {u32_type, result, {SEQ_FFI_BOOL, NULL}};
    check_status(ctx, seq_bind_typed_native_foreign(ctx, "shift", module,
                 "seq_aggregate_shift", &result, args, 3), NULL);
    /* No part of the caller's signature may be read after binding. */
    memset(fields, 0, sizeof(fields));
    memset(&layout, 0, sizeof(layout));
    memset(&result, 0, sizeof(result));
    memset(args, 0, sizeof(args));
}

static void bind_calls(seq_context *ctx, const char *module) {
    check_status(ctx, seq_bind_typed_native_foreign(ctx, "calls", module, "seq_aggregate_calls",
                                                   &u32_type, NULL, 0), NULL);
}

static uint32_t module_calls(seq_context *ctx) {
    uint32_t result;
    check_status(ctx, seq_call_typed_native_foreign(ctx, "calls", NULL, 0, &result, sizeof(result)), NULL);
    return result;
}

static int no_output(void *user, const char *bytes, size_t size) {
    (void)user;
    (void)bytes;
    (void)size;
    abort();
}

static void malformed_layouts(seq_context *ctx, const char *module) {
    seq_ffi_field fields[] = {pair_fields[0], pair_fields[1]};
    seq_ffi_struct layout = pair_layout;
    layout.fields = fields;
    const seq_ffi_value_type result = {SEQ_FFI_STRUCT, &layout};
    const seq_ffi_value_type args[] = {u32_type, result, {SEQ_FFI_BOOL, NULL}};
    #define BIND_SHIFT(symbol) seq_bind_typed_native_foreign(ctx, "shift", module, symbol, &result, args, 3)
    layout.size = SIZE_MAX;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "result: struct size or alignment mismatch");
    layout.size = pair_layout.size;
    layout.alignment = 3;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "alignment mismatch");
    layout.alignment = pair_layout.alignment;
    fields[1].offset = fields[0].offset;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "result field 2: struct offset mismatch");
    fields[1].offset = SIZE_MAX;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "struct offset mismatch");
    fields[1] = pair_fields[1];
    layout.field_count = 0;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "empty struct");
    layout.field_count = SIZE_MAX;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "too many typed native fields");
    layout.field_count = 2;
    layout.fields = NULL;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "empty struct");
    layout.fields = fields;
    fields[0].type = result;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "recursive struct layout");
    fields[0].type.kind = SEQ_FFI_BOOL;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "unexpected struct layout");
    fields[0].type.layout = NULL;
    fields[0].type.kind = SEQ_FFI_VOID;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "void is only valid as a result");
    fields[0].type.kind = UINT32_MAX;
    check_status(ctx, BIND_SHIFT("seq_aggregate_shift"), "unsupported typed native type tag");
    fields[0] = pair_fields[0];
    check_status(ctx, BIND_SHIFT("missing"), "missing shared library symbol");
    #undef BIND_SHIFT

    const seq_ffi_value_type no_layout = {SEQ_FFI_STRUCT, NULL};
    check_status(ctx, seq_bind_typed_native_foreign(ctx, "shift", module, "seq_aggregate_shift",
                 &no_layout, args, 3), "missing or empty struct");
    check_status(ctx, seq_bind_typed_native_foreign(ctx, "shift", module, "seq_aggregate_shift",
                 &result, &u32_type, SIZE_MAX), "too many arguments");
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", NULL, 0, NULL, 0),
                 "unknown typed native binding");
    bind_shift(ctx, module);
    check_status(ctx, seq_bind_native_foreign(ctx, "shift", module, "seq_aggregate_calls",
                                              SEQ_FFI_U32, NULL, 0), "duplicate foreign binding");
}

static void shift_pair(seq_context *ctx) {
    const fixture_pair input = {1, UINT32_MAX};
    const uint32_t increment = 6;
    uint8_t flip = 1;
    const fixture_pair expected = seq_aggregate_shift(increment, input, flip);
    /* Deliberately use byte buffers at an odd address and nonzero input padding. */
    _Alignas(fixture_pair) unsigned char storage[sizeof(fixture_pair) + 1];
    unsigned char *bytes = storage + 1;
    memset(bytes, 0xa5, sizeof(fixture_pair));
    memcpy(bytes + offsetof(fixture_pair, flag), &input.flag, sizeof(input.flag));
    memcpy(bytes + offsetof(fixture_pair, word), &input.word, sizeof(input.word));
    const seq_ffi_argument args[] = {
        {&increment, sizeof(increment)}, {bytes, sizeof(fixture_pair)}, {&flip, sizeof(flip)}
    };
    unsigned char before[sizeof(fixture_pair)];
    memcpy(before, bytes, sizeof(before));
    const uint32_t calls = module_calls(ctx);
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", args, 2, bytes, sizeof(before)),
                 "argument count mismatch");
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", NULL, 3, bytes, sizeof(before)),
                 "invalid typed native foreign call");
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", args, 3, bytes, sizeof(before) - 1),
                 "result buffer");
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", args, 3, NULL, sizeof(before)),
                 "result buffer");
    seq_ffi_argument bad_args[] = {args[0], {bytes, sizeof(before) + 1}, args[2]};
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", bad_args, 3, bytes, sizeof(before)),
                 "argument 2 buffer");
    bad_args[1].data = NULL;
    bad_args[1].size = sizeof(before);
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", bad_args, 3, bytes, sizeof(before)),
                 "argument 2 buffer");
    flip = 2;
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", args, 3, bytes, sizeof(before)),
                 "invalid bool in typed native argument 3");
    CHECK(module_calls(ctx) == calls && memcmp(before, bytes, sizeof(before)) == 0);

    flip = 1;
    check_status(ctx, seq_call_typed_native_foreign(ctx, "shift", args, 3, bytes, sizeof(before)), NULL);
    CHECK(module_calls(ctx) == calls + 1);
    unsigned char expected_bytes[sizeof(fixture_pair)] = {0};
    memcpy(expected_bytes + offsetof(fixture_pair, flag), &expected.flag, sizeof(expected.flag));
    memcpy(expected_bytes + offsetof(fixture_pair, word), &expected.word, sizeof(expected.word));
    CHECK(memcmp(expected_bytes, bytes, sizeof(expected_bytes)) == 0);
}

static void nested_and_mixed(seq_context *ctx, const char *module) {
    const seq_ffi_value_type pair_type = {SEQ_FFI_STRUCT, &pair_layout};
    const seq_ffi_value_type types[] = {pair_type, {SEQ_FFI_STRUCT, &vector_layout}, record_type};

    seq_ffi_field bad_vector_fields[] = {vector_fields[0], vector_fields[1]};
    bad_vector_fields[1].offset = 0;
    const seq_ffi_struct bad_vector = {
        sizeof(fixture_vector), _Alignof(fixture_vector), bad_vector_fields, 2
    };
    seq_ffi_field bad_record_fields[5];
    memcpy(bad_record_fields, record_fields, sizeof(bad_record_fields));
    bad_record_fields[2].type.layout = &bad_vector;
    const seq_ffi_struct bad_record = {
        sizeof(fixture_record), _Alignof(fixture_record), bad_record_fields, 5
    };
    const seq_ffi_value_type bad_types[] = {pair_type, types[1], {SEQ_FFI_STRUCT, &bad_record}};
    check_status(ctx, seq_bind_typed_native_foreign(ctx, "combine", module, "seq_aggregate_combine",
                 &record_type, bad_types, 3), "argument 3 field 3 field 2: struct offset mismatch");

    check_status(ctx, seq_bind_typed_native_foreign(ctx, "combine", module, "seq_aggregate_combine",
                                                   &record_type, types, 3), NULL);
    const fixture_pair pair = {1, 23};
    const fixture_vector offset = {4.25, 3.125};
    fixture_record record = {13, {0, 3}, {2.5, 9.75}, -7.5f, UINT64_C(0xfedcba9876543210)};
    const fixture_record expected = seq_aggregate_combine(pair, offset, record);
    const seq_ffi_argument args[] = {
        {&pair, sizeof(pair)}, {&offset, sizeof(offset)}, {&record, sizeof(record)}
    };
    fixture_record result;
    check_status(ctx, seq_call_typed_native_foreign(ctx, "combine", args, 3, &result, sizeof(result)), NULL);
    CHECK(result.prefix == expected.prefix && result.pair.flag == expected.pair.flag &&
          result.pair.word == expected.pair.word && result.vector.x == expected.vector.x &&
          result.vector.y == expected.vector.y && result.scale == expected.scale &&
          result.stamp == expected.stamp);

    const seq_ffi_value_type float_type = {SEQ_FFI_FLOAT, NULL};
    check_status(ctx, seq_bind_typed_native_foreign(ctx, "scale", module, "seq_aggregate_scale",
                                                   &float_type, &record_type, 1), NULL);
    float scale;
    const seq_ffi_argument aggregate_arg = {&result, sizeof(result)};
    check_status(ctx, seq_call_typed_native_foreign(ctx, "scale", &aggregate_arg, 1, &scale, sizeof(scale)), NULL);
    CHECK(scale == seq_aggregate_scale(expected));

    const uint32_t calls = module_calls(ctx);
    unsigned char poison[sizeof(result)];
    memset(poison, 0xa5, sizeof(poison));
    record.pair.flag = 3;
    check_status(ctx, seq_call_typed_native_foreign(ctx, "combine", args, 3, poison, sizeof(poison)),
                 "invalid bool in typed native argument 3");
    CHECK(module_calls(ctx) == calls);
    record.pair.flag = 0;
    record.prefix = 255;
    CHECK(seq_aggregate_combine(pair, offset, record).pair.flag == 2);
    check_status(ctx, seq_call_typed_native_foreign(ctx, "combine", args, 3, poison, sizeof(poison)),
                 "invalid bool in typed native result");
    CHECK(module_calls(ctx) == calls + 1);
    for(size_t i = 0; i < sizeof(poison); ++i)CHECK(poison[i] == 0xa5);

    const seq_ffi_value_type void_type = {SEQ_FFI_VOID, NULL};
    check_status(ctx, seq_bind_typed_native_foreign(ctx, "consume", module, "seq_aggregate_consume",
                                                    &void_type, &pair_type, 1), NULL);
    check_status(ctx, seq_call_typed_native_foreign(ctx, "consume", args, 1, &scale, 0), "result buffer");
    check_status(ctx, seq_call_typed_native_foreign(ctx, "consume", args, 1, NULL, 0), NULL);
    CHECK(module_calls(ctx) == calls + 1 + pair.word);
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    const char *module = argv[1];
    seq_context *ctx = seq_create();
    CHECK(ctx && seq_version() == 1);
    check_status(ctx, seq_load_extension(ctx, module), NULL);
    bind_calls(ctx, module);
    malformed_layouts(ctx, module);
    check_status(ctx, seq_core(ctx, "run",
        "start\nsequent 1\nextern calls u32 seq_aggregate_calls x calls\n"
        "func start u32\njoin entry\ncut call.calls -> x:u32\nreturn x\nend\n",
        no_output, NULL), "host-only");

    check_status(ctx, seq_unload_extension(ctx, "aggregate_fixture"), NULL);
    CHECK(module_calls(ctx) == 0);
    shift_pair(ctx);
    nested_and_mixed(ctx, module);

    const seq_ffi_field flag_field = {offsetof(fixture_flag, value), {SEQ_FFI_BOOL, NULL}};
    const seq_ffi_struct flag_layout = {sizeof(fixture_flag), _Alignof(fixture_flag), &flag_field, 1};
    const seq_ffi_value_type flag_type = {SEQ_FFI_STRUCT, &flag_layout};
    check_status(ctx, seq_bind_typed_native_foreign(ctx, "flag", module, "seq_aggregate_flag",
                                                   &flag_type, NULL, 0), NULL);
    fixture_flag flag = {0};
    check_status(ctx, seq_call_typed_native_foreign(ctx, "flag", NULL, 0, &flag, sizeof(flag)), NULL);
    CHECK(flag.value == seq_aggregate_flag().value);

    seq_context *other = seq_create();
    CHECK(other);
    check_status(other, seq_call_typed_native_foreign(other, "calls", NULL, 0, NULL, 0),
                 "unknown typed native binding");
    bind_calls(other, module);
    uint32_t calls = module_calls(ctx);
    CHECK(calls > 0);
    seq_destroy(ctx);
    CHECK(module_calls(other) == calls);
    seq_destroy(other);

    ctx = seq_create();
    CHECK(ctx);
    bind_calls(ctx, module);
    CHECK(module_calls(ctx) == 0);
    seq_destroy(ctx);
    return 0;
}
