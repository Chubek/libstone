/*
 * Standard Skemata codecs. Build as a C99 shared module (on Linux:
 * cc -std=c99 -shared -fPIC -Iinclude plugins/standard.c -o skemata_standard.so
 * from the Skemata directory). The plugin ABI and C library are its only
 * dependencies. Generated bindings are self-contained C99 or C++ headers.
 * To enable the optional ASCII fast path, define SKEMATA_STANDARD_USE_SIMDETTE=1
 * and link standard_simdette.cpp (C++20, Simdette headers) into the same module.
 * With a manual build, use SKML_STD_PATH for stdspec and
 * SKEMATA_PLUGINS_PATH for the directory containing the module.
 *
 * Codecs consume and produce byte spans. Validation succeeds with no output;
 * failed operations return a diagnostic. Generation ignores input and emits
 * the same header for either language. See stdspec for the wire formats.
 */
#include "skemata/plugin.h"
#include "standard_codecs.h"

#define STANDARD_INDENT_0 ""
#define STANDARD_INDENT_1 "    "
#define STANDARD_INDENT_2 STANDARD_INDENT_1 STANDARD_INDENT_1
#define STANDARD_INDENT_3 STANDARD_INDENT_2 STANDARD_INDENT_1
#define STANDARD_TEXT(indent, ...) STANDARD_INDENT_##indent #__VA_ARGS__ "\n"
#define STANDARD_BINDING_START(guard, prefix, wire) \
    "#ifndef " #guard "\n" \
    "#define " #guard "\n\n" \
    "/* " #prefix "_{validate,serialize,deserialize} (C99 and C++).\n" \
    " * " wire "\n" \
    " * Return 1 on success. A null input is allowed only with size zero.\n" \
    " * Serialize and deserialize require a separate output_size pointer.\n" \
    " * Pass null output to query the exact required size. Otherwise the output\n" \
    " * buffer must be at least that size; on insufficient capacity the size is\n" \
    " * reported and no bytes are written. Invalid input leaves output_size alone.\n" \
    " * Input and output bytes may overlap. No implicit NUL is written.\n" \
    " */\n\n"

static const char common_binding[] =
    "#ifndef SKEMATA_STD_BINDING_COMMON_H\n"
    "#define SKEMATA_STD_BINDING_COMMON_H\n\n"
    "#include <limits.h>\n"
    "#include <stddef.h>\n"
    "#include <string.h>\n\n"
    "#if CHAR_BIT != 8\n"
    "#error \"Skemata standard codecs require eight-bit bytes\"\n"
    "#endif\n\n"
    SKEMATA_STANDARD_COMMON_CODE(STANDARD_TEXT)
    "#endif\n\n";

static const char raw_header[] =
    STANDARD_BINDING_START(SKEMATA_RAW_OCTETS_H, skemata_raw_octets,
                           "The wire representation is the unmodified octet sequence.");
static const char raw_binding[] =
    SKEMATA_STANDARD_RAW_CODE(STANDARD_TEXT)
    "#endif\n";
static const char utf8_header[] =
    STANDARD_BINDING_START(SKEMATA_UTF8_TEXT_H, skemata_utf8_text,
                           "The wire representation is well-formed UTF-8 (RFC 3629).");
static const char utf8_binding[] =
    SKEMATA_STANDARD_UTF8_CODE(STANDARD_TEXT)
    "#endif\n";
static const char netstring_header[] =
    STANDARD_BINDING_START(SKEMATA_NETSTRING_H, skemata_netstring,
                           "The wire representation is one netstring: ASCII length, colon,\n"
                           " * payload bytes, comma. The length has no leading zeroes.");
static const char netstring_binding[] =
    SKEMATA_STANDARD_NETSTRING_CODE(STANDARD_TEXT)
    "#endif\n";

#undef STANDARD_BINDING_START
#undef STANDARD_TEXT
#undef STANDARD_INDENT_3
#undef STANDARD_INDENT_2
#undef STANDARD_INDENT_1
#undef STANDARD_INDENT_0

static skemata_status write_bytes(skemata_writer writer, const void *data, size_t size) {
    if (!size) return SKEMATA_OK;
    if (!writer.write) return SKEMATA_ERROR;
    return writer.write(writer.context, (skemata_view){data, size});
}

static skemata_status reject(skemata_writer diagnostic, const char *message,
                             skemata_status status) {
    if (diagnostic.write) {
        const skemata_status result = write_bytes(diagnostic, message, strlen(message));
        if (result != SKEMATA_OK) return result;
    }
    return status;
}

static const char invalid_utf8[] = "input is not well-formed UTF-8";
static const char invalid_netstring[] = "input is not exactly one canonical netstring";

#if defined(SKEMATA_STANDARD_USE_SIMDETTE) && SKEMATA_STANDARD_USE_SIMDETTE
size_t skemata_standard_ascii_prefix(const unsigned char *input, size_t size);
#endif

static int validate_utf8(const unsigned char *input, size_t size) {
#if defined(SKEMATA_STANDARD_USE_SIMDETTE) && SKEMATA_STANDARD_USE_SIMDETTE
    if (input && size >= 64) {
        const size_t prefix_size = skemata_standard_ascii_prefix(input, size);
        input += prefix_size;
        size -= prefix_size;
    }
#endif
    return skemata_utf8_text_validate(input, size);
}

static skemata_status write_netstring(skemata_view input, skemata_writer output,
                                      skemata_writer diagnostic) {
    unsigned char prefix[sizeof(size_t) * CHAR_BIT + 1];
    const size_t prefix_size = skemata_std_netstring_prefix(input.size, prefix);
    if (input.size > (size_t)-1 - prefix_size - 1)
        return reject(diagnostic, "encoded netstring length overflows size_t", SKEMATA_ERROR);
    skemata_status status = write_bytes(output, prefix, prefix_size);
    if (status != SKEMATA_OK) return status;
    status = write_bytes(output, input.data, input.size);
    if (status != SKEMATA_OK) return status;
    static const unsigned char comma = 0x2c;
    return write_bytes(output, &comma, 1);
}

static skemata_status read_netstring(skemata_view input, skemata_writer output,
                                     skemata_writer diagnostic) {
    size_t offset, length;
    if (!skemata_std_netstring_payload((const unsigned char *)input.data, input.size,
                                      &offset, &length))
        return reject(diagnostic, invalid_netstring, SKEMATA_ERROR);
    return write_bytes(output, input.data + offset, length);
}

typedef skemata_status (*standard_transform)(skemata_view, skemata_writer, skemata_writer);

struct standard_codec {
    int (*validate)(const unsigned char *, size_t);
    const char *invalid_wire;
    standard_transform serialize;
    standard_transform deserialize;
    skemata_view header;
    skemata_view binding;
};

static const struct standard_codec raw = {
    skemata_raw_octets_validate, "invalid octet buffer", NULL, NULL,
    {raw_header, sizeof(raw_header) - 1}, {raw_binding, sizeof(raw_binding) - 1},
};
static const struct standard_codec utf8 = {
    validate_utf8, invalid_utf8, NULL, NULL,
    {utf8_header, sizeof(utf8_header) - 1}, {utf8_binding, sizeof(utf8_binding) - 1},
};
static const struct standard_codec netstring = {
    skemata_netstring_validate, invalid_netstring, write_netstring, read_netstring,
    {netstring_header, sizeof(netstring_header) - 1},
    {netstring_binding, sizeof(netstring_binding) - 1},
};

struct standard_operation {
    const char *name;
    skemata_action action;
    const struct standard_codec *codec;
};

#define STANDARD_OPERATIONS(prefix, codec) \
    {prefix "_serialize", SKEMATA_SERIALIZE, &codec}, \
    {prefix "_deserialize", SKEMATA_DESERIALIZE, &codec}, \
    {prefix "_validate", SKEMATA_VALIDATE, &codec}, \
    {prefix "_binding", SKEMATA_GENERATE, &codec}

/* The ABI takes a mutable user_data pointer; callbacks only read the table. */
static struct standard_operation operations[] = {
    STANDARD_OPERATIONS("standard_raw", raw),
    STANDARD_OPERATIONS("standard_utf8", utf8),
    STANDARD_OPERATIONS("standard_netstring", netstring),
};
#undef STANDARD_OPERATIONS

static skemata_status run(void *user_data, const skemata_request *request,
                          skemata_writer output, skemata_writer diagnostic) {
    const struct standard_operation *operation = user_data;
    const struct standard_codec *codec = operation->codec;
    if (!request || request->action != operation->action)
        return reject(diagnostic, "operation does not support requested action", SKEMATA_UNSUPPORTED);
    if (request->action == SKEMATA_GENERATE) {
        skemata_status status = write_bytes(output, codec->header.data, codec->header.size);
        if (status != SKEMATA_OK) return status;
        status = write_bytes(output, common_binding, sizeof(common_binding) - 1);
        if (status != SKEMATA_OK) return status;
        return write_bytes(output, codec->binding.data, codec->binding.size);
    }

    const skemata_view input = request->input;
    if (!input.data && input.size)
        return reject(diagnostic, "null input buffer with nonzero size", SKEMATA_ERROR);
    if (request->action == SKEMATA_SERIALIZE && codec->serialize)
        return codec->serialize(input, output, diagnostic);
    if (request->action == SKEMATA_DESERIALIZE && codec->deserialize)
        return codec->deserialize(input, output, diagnostic);
    if (!codec->validate((const unsigned char *)input.data, input.size))
        return reject(diagnostic, codec->invalid_wire, SKEMATA_ERROR);
    if (request->action == SKEMATA_VALIDATE) return SKEMATA_OK;
    return write_bytes(output, input.data, input.size);
}

SKEMATA_PLUGIN_EXPORT skemata_status skemata_plugin_init_v1(const skemata_plugin_host *host) {
    if (!host) return SKEMATA_ERROR;
    if (host->abi_version != SKEMATA_PLUGIN_ABI_VERSION || !host->register_operation)
        return reject(host->diagnostic, "incompatible Skemata plugin host", SKEMATA_UNSUPPORTED);

    for (size_t i = 0; i < sizeof(operations) / sizeof(operations[0]); ++i) {
        const char *name = operations[i].name;
        const skemata_status status = host->register_operation(
            host->context, (skemata_view){name, strlen(name)}, run, &operations[i]);
        if (status != SKEMATA_OK) return status;
    }
    return SKEMATA_OK;
}
