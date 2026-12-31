#include "mulib-capnproto.h"
#include "skemata/plugin.h"
#include "standard_codecs.h"

/* Validators return a static diagnostic on failure. No validator reads beyond
 * the supplied span or allocates memory based on its contents. */
typedef const char *(*misc_validator)(const unsigned char *, size_t);

static int horizontal_space(unsigned char byte) {
    return byte == ' ' || byte == '\t';
}

static int ini_comment(unsigned char byte) {
    return byte == ';' || byte == '#';
}

static const char *validate_ini_line(const unsigned char *line, size_t size) {
    size_t start = 0;
    for (size_t i = 0; i < size; ++i) {
        if ((line[i] < 0x20 && line[i] != '\t') || line[i] == 0x7f)
            return "INI line contains an ASCII control character";
    }

    while (start < size && horizontal_space(line[start])) ++start;
    while (size > start && horizontal_space(line[size - 1])) --size;
    if (start == size || ini_comment(line[start])) return NULL;

    if (line[start] == '[') {
        size_t end = start + 1;
        int nonempty = 0;
        for (; end < size && line[end] != ']'; ++end) {
            if (line[end] == '[') return "INI section name contains an opening bracket";
            if (!horizontal_space(line[end])) nonempty = 1;
        }
        if (!nonempty || end == size || end + 1 != size)
            return "INI section must be a nonempty name enclosed in brackets on its own line";
        return NULL;
    }

    for (size_t i = start; i < size; ++i) {
        if (line[i] == '=') return i == start ? "INI assignment has an empty key" : NULL;
        if (line[i] == '[' || line[i] == ']') return "INI key contains a bracket";
    }
    return "INI assignment is missing '='";
}

static const char *validate_ini(const unsigned char *input, size_t size) {
    if (!skemata_utf8_text_validate(input, size))
        return "INI input is not well-formed UTF-8";

    size_t start = 0;
    if (size >= 3 && input[0] == 0xef && input[1] == 0xbb && input[2] == 0xbf)
        start = 3;
    while (start < size) {
        size_t end = start;
        /* Look for LF first; only CR immediately before LF is a line ending. */
        while (end < size && input[end] != '\n') ++end;
        size_t length = end - start;
        if (end < size && length && input[end - 1] == '\r') --length;
        const char *error = validate_ini_line(input + start, length);
        if (error) return error;
        start = end + (end < size);
    }
    return NULL;
}

enum sexp_token {
    SEXP_END,
    SEXP_INVALID,
    SEXP_OPEN,
    SEXP_CLOSE,
    SEXP_QUOTE,
    SEXP_DOT,
    SEXP_ATOM,
};

struct sexp_reader {
    const unsigned char *input;
    size_t size;
    size_t cursor;
};

static int sexp_space(unsigned char byte) {
    return horizontal_space(byte) || byte == '\n' || byte == '\r';
}

static int sexp_atom_byte(unsigned char byte) {
    return byte > 0x20 && byte != 0x7f && byte != '(' && byte != ')'
        && byte != '"' && byte != '\'' && byte != ';'
        && byte != '\\' && byte != '`' && byte != ',';
}

static enum sexp_token sexp_string(struct sexp_reader *reader) {
    while (reader->cursor < reader->size) {
        const unsigned char byte = reader->input[reader->cursor++];
        if (byte == '"') return SEXP_ATOM;
        if (byte < 0x20 || byte == 0x7f) return SEXP_INVALID;
        if (byte != '\\') continue;
        if (reader->cursor == reader->size) return SEXP_INVALID;
        const unsigned char escape = reader->input[reader->cursor++];
        if (escape != '"' && escape != '\\' && escape != 'n' && escape != 'r' && escape != 't')
            return SEXP_INVALID;
    }
    return SEXP_INVALID;
}

static enum sexp_token sexp_next(struct sexp_reader *reader) {
    while (reader->cursor < reader->size) {
        const unsigned char byte = reader->input[reader->cursor++];
        if (sexp_space(byte)) continue;
        switch (byte) {
        case ';':
            while (reader->cursor < reader->size) {
                const unsigned char comment = reader->input[reader->cursor];
                if (comment == '\r' || comment == '\n') break;
                if ((comment < 0x20 && comment != '\t') || comment == 0x7f)
                    return SEXP_INVALID;
                ++reader->cursor;
            }
            continue;
        case '(':
            return SEXP_OPEN;
        case ')':
            return SEXP_CLOSE;
        case '\'':
            return SEXP_QUOTE;
        case '"':
            return sexp_string(reader);
        default:
            if (!sexp_atom_byte(byte)) return SEXP_INVALID;
            const size_t start = reader->cursor;
            while (reader->cursor < reader->size && sexp_atom_byte(reader->input[reader->cursor]))
                ++reader->cursor;
            return byte == '.' && reader->cursor == start ? SEXP_DOT : SEXP_ATOM;
        }
    }
    return SEXP_END;
}

enum { SEXP_MAX_DEPTH = 256 };

static const char *sexp_datum(struct sexp_reader *reader, enum sexp_token token, unsigned depth) {
    switch (token) {
    case SEXP_ATOM:
        return NULL;
    case SEXP_QUOTE:
        if (depth == SEXP_MAX_DEPTH) return "S-expression nesting exceeds 256 lists or quotes";
        return sexp_datum(reader, sexp_next(reader), depth + 1);
    case SEXP_OPEN:
        if (depth == SEXP_MAX_DEPTH) return "S-expression nesting exceeds 256 lists or quotes";
        break;
    case SEXP_INVALID:
        return "S-expression contains an invalid token or string escape";
    case SEXP_END:
        return "S-expression ended before a complete datum";
    case SEXP_CLOSE:
    case SEXP_DOT:
        return "S-expression has an unexpected ')' or standalone dot";
    }

    int has_element = 0;
    for (token = sexp_next(reader); token != SEXP_CLOSE; token = sexp_next(reader)) {
        if (token == SEXP_DOT) {
            if (!has_element) return "S-expression dotted list has no element before the dot";
            const char *error = sexp_datum(reader, sexp_next(reader), depth + 1);
            if (error) return error;
            return sexp_next(reader) == SEXP_CLOSE ? NULL
                : "S-expression dotted list must end after the datum following the dot";
        }
        const char *error = sexp_datum(reader, token, depth + 1);
        if (error) return error;
        has_element = 1;
    }
    return NULL;
}

static const char *validate_sexp(const unsigned char *input, size_t size) {
    if (!skemata_utf8_text_validate(input, size))
        return "S-expression input is not well-formed UTF-8";

    struct sexp_reader reader = {input, size, 0};
    const char *error = sexp_datum(&reader, sexp_next(&reader), 0);
    if (error) return error;
    if (sexp_next(&reader) != SEXP_END) return "expected exactly one S-expression datum";
    return NULL;
}

static const char *validate_capnproto(const unsigned char *input, size_t size) {
    enum { MAX_SEGMENTS = 512 };
    const uint32_t max_payload_bytes = UINT32_C(67108864); /* 64 MiB */
    mulib_schemawire_reader_t reader = {input, size, 0};
    mulib_capnproto_segment_t segments[MAX_SEGMENTS];
    size_t count;
    if (!mulib_capnproto_message_read(&reader, segments, MAX_SEGMENTS, &count))
        return "invalid Cap'n Proto unpacked stream framing or segment count exceeds 512";
    if (reader.offset != size) return "trailing bytes after Cap'n Proto frame";

    /* MuLIB points the first segment just after the bounded segment table. */
    const size_t table_size = (size_t)(segments[0].data - input);
    if (size - table_size > max_payload_bytes)
        return "Cap'n Proto frame exceeds the 64 MiB payload limit";
    return NULL;
}

struct misc_format_operation {
    const char *name;
    skemata_action action;
    misc_validator validate;
};

#define MISC_FORMAT_OPERATIONS(name, validator) \
    {"standard_" name "_serialize", SKEMATA_SERIALIZE, validator}, \
    {"standard_" name "_deserialize", SKEMATA_DESERIALIZE, validator}, \
    {"standard_" name "_validate", SKEMATA_VALIDATE, validator}

/* The ABI accepts mutable user data; operations only read these entries. */
static struct misc_format_operation operations[] = {
    MISC_FORMAT_OPERATIONS("ini", validate_ini),
    MISC_FORMAT_OPERATIONS("sexp", validate_sexp),
    MISC_FORMAT_OPERATIONS("capnproto", validate_capnproto),
};
#undef MISC_FORMAT_OPERATIONS

static skemata_status reject(skemata_writer diagnostic, const char *message,
                             skemata_status status) {
    if (diagnostic.write) {
        const skemata_status result = diagnostic.write(
            diagnostic.context, (skemata_view){message, strlen(message)});
        if (result != SKEMATA_OK) return result;
    }
    return status;
}

static skemata_status run(void *user_data, const skemata_request *request,
                          skemata_writer output, skemata_writer diagnostic) {
    const struct misc_format_operation *operation = user_data;
    if (!request || request->action != operation->action)
        return reject(diagnostic, "operation does not support requested action", SKEMATA_UNSUPPORTED);
    const skemata_view input = request->input;
    if (!input.data && input.size)
        return reject(diagnostic, "null input buffer with nonzero size", SKEMATA_ERROR);
    const char *error = operation->validate((const unsigned char *)input.data, input.size);
    if (error) return reject(diagnostic, error, SKEMATA_ERROR);
    if (operation->action == SKEMATA_VALIDATE || !input.size) return SKEMATA_OK;
    if (!output.write) return SKEMATA_ERROR;
    return output.write(output.context, input);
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
