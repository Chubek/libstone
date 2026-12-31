#include "skemata/plugin.h"

#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_PROTOBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_VARINT
#include "mulib-bson-native.h"
#include "mulib-cbor-native.h"
#include "mulib-protobuf.h"

#include <limits.h>
#include <string.h>

#if CHAR_BIT != 8
#error "Skemata structured binary codecs require eight-bit bytes"
#endif

static int validate_bson(const void *data, size_t size)
{
    mulib_bin_slice elements;
    return mulib_bson_native_document(data, size, &elements);
}

static int validate_protobuf(const void *data, size_t size)
{
    if (size > INT32_MAX) return 0;
    mulib_schemawire_reader_t reader = {data, size, 0};
    mulib_protobuf_item_t item;
    /* Each field counted by the scanner consumes at least one tag byte. */
    size_t field_budget = size;
    while (reader.offset < reader.length) {
        if (mulib_protobuf_next(&reader, 64, &field_budget, &item) != 1)
            return 0;
    }
    return 1;
}

typedef int (*wire_validator)(const void *, size_t);

struct wire_operation {
    const char *name;
    skemata_action action;
    wire_validator validate;
    const char *invalid_wire;
};

#define WIRE_OPERATIONS(format, validate, error) \
    {"structured_" #format "_serialize", SKEMATA_SERIALIZE, validate, error}, \
    {"structured_" #format "_deserialize", SKEMATA_DESERIALIZE, validate, error}, \
    {"structured_" #format "_validate", SKEMATA_VALIDATE, validate, error}

/* The ABI takes a mutable user_data pointer. Callbacks only read the table. */
static struct wire_operation operations[] = {
    WIRE_OPERATIONS(bson, validate_bson,
                    "expected one complete BSON document within the nesting limit"),
    WIRE_OPERATIONS(cbor, mulib_cbor_native_validate,
                    "expected one complete CBOR item with valid UTF-8 within the nesting limit"),
    WIRE_OPERATIONS(protobuf, validate_protobuf,
                    "invalid Protocol Buffers wire fields or message exceeds size/nesting limits"),
};
#undef WIRE_OPERATIONS

static skemata_status reject(skemata_writer diagnostic, skemata_status status,
                             const char *message)
{
    if (diagnostic.write) {
        const skemata_view view = {message, strlen(message)};
        const skemata_status written = diagnostic.write(diagnostic.context, view);
        if (written != SKEMATA_OK) return written;
    }
    return status;
}

static skemata_status run(void *user_data, const skemata_request *request,
                          skemata_writer output, skemata_writer diagnostic)
{
    const struct wire_operation *operation = user_data;
    if (!request || request->action != operation->action)
        return reject(diagnostic, SKEMATA_UNSUPPORTED,
                      "operation does not support requested action");

    const skemata_view input = request->input;
    if ((!input.data && input.size) || !operation->validate(input.data, input.size))
        return reject(diagnostic, SKEMATA_ERROR, operation->invalid_wire);

    /* The public data model is a validated wire buffer for each format. */
    if (request->action == SKEMATA_VALIDATE || !input.size) return SKEMATA_OK;
    if (!output.write) return SKEMATA_ERROR;
    return output.write(output.context, input);
}

SKEMATA_PLUGIN_EXPORT skemata_status skemata_plugin_init_v1(const skemata_plugin_host *host)
{
    if (!host) return SKEMATA_ERROR;
    if (host->abi_version != SKEMATA_PLUGIN_ABI_VERSION || !host->register_operation)
        return reject(host->diagnostic, SKEMATA_UNSUPPORTED,
                      "incompatible Skemata plugin host");

    for (size_t i = 0; i < sizeof(operations) / sizeof(*operations); ++i) {
        const char *name = operations[i].name;
        const skemata_view view = {name, strlen(name)};
        const skemata_status status = host->register_operation(host->context, view,
                                                              run, &operations[i]);
        if (status != SKEMATA_OK) return status;
    }
    return SKEMATA_OK;
}
