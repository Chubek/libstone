#ifndef MLVM_INTERP_BYTECODE_H
#define MLVM_INTERP_BYTECODE_H

#include "../support/value_ops.h"
#include <stdio.h>
#include <stdint.h>

#define MLVM_BYTECODE_MAX_LENGTH 1048576u
#define MLVM_BYTECODE_MAX_OPERANDS 32u

/* Bytecode is an array of bytes: one opcode followed by its little-endian
 * operands. An opcode-table row is {name, code, operands: ["i8", "u8", ...]}.
 * The descriptors target, constant and register are unsigned 32-bit
 * operands; their meanings are checked by the verifier. Optional fields
 * {flow, pops, pushes, handler} document control flow, stack types and dispatch.
 * Instructions are {opcode, operands: [value, ...], label?}; a label-only row
 * emits no bytes. Target operands can name a label when assembling. */
typedef struct {
    size_t width;
    int is_signed;
    const char *role;
} mlvm_bytecode_layout;

typedef struct {
    const mlvm_k_value *records[256];
    const char *names[256];
} mlvm_bytecode_table;

static inline int mlvm_bytecode_operand_layout(const mlvm_k_value *descriptor,
                                               mlvm_bytecode_layout *layout)
{
    const char *name = mlvm_value_name(descriptor);
    if (!name) return 0;
    layout->role = name;
    layout->is_signed = name[0] == 'i';
    if (!strcmp(name, "target") || !strcmp(name, "constant") || !strcmp(name, "register")) {
        layout->width = 4;
        return 1;
    }
    if (name[0] != 'i' && name[0] != 'u') return 0;
    if (!strcmp(name + 1, "8")) layout->width = 1;
    else if (!strcmp(name + 1, "16")) layout->width = 2;
    else if (!strcmp(name + 1, "32")) layout->width = 4;
    else if (!strcmp(name + 1, "64") && layout->is_signed) layout->width = 8;
    else return 0;
    return 1;
}

static inline size_t mlvm_bytecode_find(const mlvm_bytecode_table *table, const char *name)
{
    size_t i;
    for (i = 0; name && i < 256; ++i)
        if (table->names[i] && !strcmp(table->names[i], name)) break;
    return name ? i : 256;
}

static inline int mlvm_bytecode_row_valid(const mlvm_k_value *row)
{
    const mlvm_k_value *operands = mlvm_k_get(row, "operands");
    const mlvm_k_value *flow = mlvm_k_get(row, "flow"), *effects[2];
    const char *kind = mlvm_value_name(flow);
    mlvm_bytecode_layout layout;
    size_t i, effect, targets = 0;
    if (!mlvm_value_name(mlvm_k_get(row, "name")) ||
        (operands && (!mlvm_value_kind(operands, MLVM_K_ARRAY) ||
                      operands->as.array.len > MLVM_BYTECODE_MAX_OPERANDS))) return 0;
    for (i = 0; operands && i < operands->as.array.len; ++i) {
        if (!mlvm_bytecode_operand_layout(operands->as.array.items[i], &layout)) return 0;
        if (!strcmp(layout.role, "target")) ++targets;
    }
    if (flow && (!kind ||
        (strcmp(kind, "next") && strcmp(kind, "return") &&
         strcmp(kind, "jump") && strcmp(kind, "branch")))) return 0;
    if (kind && (!strcmp(kind, "jump") || !strcmp(kind, "branch")) && targets != 1) return 0;
    effects[0] = mlvm_k_get(row, "pops");
    effects[1] = mlvm_k_get(row, "pushes");
    for (effect = 0; effect < 2; ++effect) {
        if (!effects[effect]) continue;
        if (!mlvm_value_kind(effects[effect], MLVM_K_ARRAY) ||
            effects[effect]->as.array.len > MLVM_BYTECODE_MAX_OPERANDS) return 0;
        for (i = 0; i < effects[effect]->as.array.len; ++i)
            if (!mlvm_value_name(effects[effect]->as.array.items[i])) return 0;
    }
    return 1;
}

static inline int mlvm_bytecode_parse_table(const mlvm_k_value *input, mlvm_bytecode_table *table)
{
    const mlvm_k_value *rows = mlvm_k_get(input, "opcode_table"), *row, *descriptor;
    const char *name;
    size_t i;
    long long code;
    memset(table, 0, sizeof(*table));
    if (!mlvm_value_kind(rows, MLVM_K_ARRAY) || rows->as.array.len > 256) return 0;
    for (i = 0; i < rows->as.array.len; ++i) {
        row = rows->as.array.items[i];
        name = mlvm_value_name(mlvm_k_get(row, "name"));
        descriptor = mlvm_k_get(row, "code");
        if (!mlvm_bytecode_row_valid(row) || !mlvm_value_nat(descriptor, &code) || code > 255 ||
            table->records[code] || mlvm_bytecode_find(table, name) != 256) return 0;
        table->records[code] = row;
        table->names[code] = name;
    }
    return 1;
}

static inline int mlvm_bytecode_fits(long long number, const mlvm_bytecode_layout *layout)
{
    unsigned bits = (unsigned)(layout->width * 8);
    if (layout->width == 8) return 1;
    if (layout->is_signed) {
        long long cap = 1LL << (bits - 1);
        return number >= -cap && number < cap;
    }
    return number >= 0 && number < (1LL << bits);
}

static inline mlvm_k_value *mlvm_bytecode_opcodes(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *rows = mlvm_k_get(input, "opcode_table"), *row, *operand, *spec;
    const char *name;
    mlvm_k_value *result = NULL, *copy = NULL, *item = NULL;
    mlvm_bytecode_table table;
    mlvm_bytecode_layout layout;
    size_t i, j, offset = 1;
    long long code;
    unsigned assigned[256] = {0};
    int define = !strcmp(op, "define_opcode");
    (void)options;
    (void)ctx;
    if (!strcmp(op, "layout_operands")) {
        row = mlvm_k_get(input, "instruction");
        if (!row) row = input;
        const mlvm_k_value *operands = mlvm_k_get(row, "operands");
        if (operands && (!mlvm_value_kind(operands, MLVM_K_ARRAY) ||
                         operands->as.array.len > MLVM_BYTECODE_MAX_OPERANDS))
            return mlvm_value_error(error, "expected an operand layout");
        result = mlvm_k_new(MLVM_K_ARRAY);
        if (!result) return NULL;
        for (i = 0; operands && i < operands->as.array.len; ++i) {
            operand = operands->as.array.items[i];
            if (!mlvm_bytecode_operand_layout(operand, &layout)) goto invalid;
            item = mlvm_value_object_field("kind", mlvm_k_clone(operand));
            if (!mlvm_k_put(item, "offset", mlvm_k_integer((long long)offset)) ||
                !mlvm_k_put(item, "width", mlvm_k_integer((long long)layout.width)) ||
                !mlvm_k_array_append(result, item)) goto fail;
            item = NULL;
            offset += layout.width;
        }
        return result;
    }
    if (!strcmp(op, "emit_metadata")) {
        if (!mlvm_bytecode_parse_table(input, &table)) goto invalid;
        result = mlvm_k_new(MLVM_K_ARRAY);
        if (!result) return NULL;
        for (i = 0; i < 256; ++i) {
            if (!table.records[i]) continue;
            mlvm_k_value *layouts = mlvm_bytecode_opcodes("layout_operands", table.records[i],
                                                        NULL, NULL, error);
            if (!layouts) goto fail;
            item = mlvm_k_clone(table.records[i]);
            if (!mlvm_k_put(item, "layout", layouts) || !mlvm_k_array_append(result, item)) goto fail;
            item = NULL;
        }
        return mlvm_value_object_field("opcode_table", result);
    }
    spec = mlvm_k_get(input, "instruction");
    if ((rows && !mlvm_value_kind(rows, MLVM_K_ARRAY)) || (!define && !rows) ||
        (define && !mlvm_bytecode_row_valid(spec)) ||
        (rows && rows->as.array.len > (size_t)(256 - define))) goto invalid;
    result = rows ? mlvm_k_clone(rows) : mlvm_k_new(MLVM_K_ARRAY);
    if (!result) return NULL;
    if (define && !mlvm_k_push(result, mlvm_k_clone(spec))) goto fail;
    for (i = 0; i < result->as.array.len; ++i) {
        row = result->as.array.items[i];
        if (!mlvm_bytecode_row_valid(row)) goto invalid;
        name = mlvm_value_name(mlvm_k_get(row, "name"));
        for (j = 0; j < i; ++j)
            if (!strcmp(name, mlvm_value_name(mlvm_k_get(result->as.array.items[j], "name"))))
                goto invalid;
        operand = mlvm_k_get(row, "code");
        if (!operand) continue;
        if (!mlvm_value_nat(operand, &code) || code > 255 || assigned[code]) goto invalid;
        assigned[code] = 1;
    }
    for (i = 0, j = 0; i < result->as.array.len; ++i) {
        copy = result->as.array.items[i];
        if (mlvm_k_get(copy, "code")) continue;
        while (assigned[j]) ++j;
        if (!mlvm_k_put(copy, "code", mlvm_k_integer((long long)j))) goto fail;
        assigned[j++] = 1;
    }
    return mlvm_value_object_field("opcode_table", result);
invalid:
    *error = "invalid opcode name, operand layout, stack effect, flow, or duplicate opcode";
fail:
    mlvm_k_free(item);
    mlvm_k_free(result);
    return NULL;
}

static inline int mlvm_bytecode_instruction(const mlvm_k_value *instruction,
    const mlvm_bytecode_table *table, size_t *code, size_t *width)
{
    const mlvm_k_value *opcode = mlvm_k_get(instruction, "opcode");
    const mlvm_k_value *values = mlvm_k_get(instruction, "operands"), *layout;
    mlvm_bytecode_layout operand;
    size_t count, i;
    *code = mlvm_bytecode_find(table, mlvm_value_name(opcode));
    if (*code == 256) return 0;
    layout = mlvm_k_get(table->records[*code], "operands");
    count = layout ? layout->as.array.len : 0;
    if ((!values && count) ||
        (values && (!mlvm_value_kind(values, MLVM_K_ARRAY) || values->as.array.len != count)))
        return 0;
    *width = 1;
    for (i = 0; i < count; ++i) {
        if (!mlvm_bytecode_operand_layout(layout->as.array.items[i], &operand)) return 0;
        *width += operand.width;
    }
    return 1;
}

static inline mlvm_k_value *mlvm_bytecode_encode(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *rows = mlvm_k_get(input, "instructions"), *row, *label, *layout, *value;
    const mlvm_k_value *operands;
    mlvm_bytecode_table table;
    mlvm_bytecode_layout operand;
    mlvm_k_value *labels = NULL, *bytes = NULL, *rows_out = NULL, *resolved = NULL, *item = NULL;
    uint64_t bits;
    long long number;
    size_t i, j, k, count, offset = 0, width, code;
    int one = !strcmp(op, "encode_instruction") || !strcmp(op, "pack_operands");
    int resolve = !strcmp(op, "resolve_labels"), pack = !strcmp(op, "pack_operands");
    (void)options;
    (void)ctx;
    if (!mlvm_bytecode_parse_table(input, &table))
        return mlvm_value_error(error, "expected a valid opcode_table");
    if (one) {
        row = mlvm_k_get(input, "instruction");
        if (!row) row = input;
        count = 1;
    } else {
        if (!mlvm_value_kind(rows, MLVM_K_ARRAY) || rows->as.array.len > MLVM_BYTECODE_MAX_LENGTH)
            return mlvm_value_error(error, "expected a bounded instructions array");
        count = rows->as.array.len;
        row = NULL;
    }
    labels = mlvm_k_new(MLVM_K_OBJECT);
    bytes = mlvm_k_new(MLVM_K_ARRAY);
    rows_out = mlvm_k_new(MLVM_K_ARRAY);
    if (!labels || !bytes || !rows_out) goto fail;
    for (i = 0; i < count; ++i) {
        if (!one) row = rows->as.array.items[i];
        label = mlvm_k_get(row, "label");
        if (label) {
            const char *name = mlvm_value_name(label);
            if (!name || mlvm_k_get(labels, name)) goto invalid;
            if (!mlvm_k_put(labels, name, mlvm_k_integer((long long)offset))) goto fail;
            if (!one && !mlvm_k_get(row, "opcode")) continue;
        }
        if (!mlvm_bytecode_instruction(row, &table, &code, &width)) goto invalid;
        if (width > MLVM_BYTECODE_MAX_LENGTH - offset) {
            *error = "encoded bytecode length limit exceeded";
            goto fail;
        }
        offset += width;
    }
    offset = 0;
    for (i = 0; i < count; ++i) {
        if (!one) row = rows->as.array.items[i];
        if (!mlvm_k_get(row, "opcode")) continue;
        if (!mlvm_bytecode_instruction(row, &table, &code, &width)) goto invalid;
        if (!resolve && !pack && !mlvm_k_push(bytes, mlvm_k_integer((long long)code))) goto fail;
        layout = mlvm_k_get(table.records[code], "operands");
        operands = mlvm_k_get(row, "operands");
        if (resolve) {
            item = mlvm_value_object_field("opcode", mlvm_k_string(table.names[code]));
            resolved = mlvm_k_new(MLVM_K_ARRAY);
            if (!mlvm_k_put(item, "operands", resolved) ||
                !mlvm_k_put(item, "offset", mlvm_k_integer((long long)offset))) goto fail;
        }
        for (j = 0; layout && j < layout->as.array.len; ++j) {
            if (!mlvm_bytecode_operand_layout(layout->as.array.items[j], &operand)) goto invalid;
            value = operands->as.array.items[j];
            if (!strcmp(operand.role, "target") && mlvm_value_kind(value, MLVM_K_STRING))
                value = mlvm_k_get(labels, value->as.string);
            if (!mlvm_value_kind(value, MLVM_K_INTEGER) || !mlvm_bytecode_fits(value->as.integer, &operand))
                goto invalid;
            number = value->as.integer;
            if (resolve) {
                if (!mlvm_k_push(resolved, mlvm_k_integer(number))) goto fail;
            } else {
                bits = (uint64_t)number;
                for (k = 0; k < operand.width; ++k)
                    if (!mlvm_k_push(bytes, mlvm_k_integer((long long)((bits >> (k * 8)) & 255))))
                        goto fail;
            }
        }
        if (resolve && !mlvm_k_array_append(rows_out, item)) goto fail;
        item = NULL;
        offset += width;
    }
    mlvm_k_free(labels);
    if (resolve) {
        mlvm_k_free(bytes);
        return mlvm_value_object_field("instructions", rows_out);
    }
    mlvm_k_free(rows_out);
    return mlvm_value_object_field("bytecode", bytes);
invalid:
    *error = "invalid opcode, operand count/range, or label";
fail:
    mlvm_k_free(item);
    mlvm_k_free(labels);
    mlvm_k_free(bytes);
    mlvm_k_free(rows_out);
    return NULL;
}

static inline int mlvm_bytecode_read(const mlvm_k_value *bytes, size_t *offset, unsigned *out)
{
    long long byte;
    if (*offset >= bytes->as.array.len ||
        !mlvm_value_nat(bytes->as.array.items[*offset], &byte) || byte > 255) return 0;
    ++*offset;
    *out = (unsigned)byte;
    return 1;
}

static inline mlvm_k_value *mlvm_bytecode_decode_one(const mlvm_k_value *bytes,
    const mlvm_bytecode_table *table, size_t *offset, const char **error)
{
    const mlvm_k_value *layout;
    mlvm_k_value *result = NULL, *operands;
    mlvm_bytecode_layout operand;
    uint64_t bits, mask;
    long long number;
    size_t i, j, start = *offset;
    unsigned raw, code;
    if (!mlvm_bytecode_read(bytes, offset, &code) || !table->records[code])
        return mlvm_value_error(error, "invalid, missing, or unknown opcode byte");
    layout = mlvm_k_get(table->records[code], "operands");
    result = mlvm_value_object_field("opcode", mlvm_k_string(table->names[code]));
    operands = mlvm_k_new(MLVM_K_ARRAY);
    if (!mlvm_k_put(result, "operands", operands) ||
        !mlvm_k_put(result, "offset", mlvm_k_integer((long long)start))) goto fail;
    for (i = 0; layout && i < layout->as.array.len; ++i) {
        if (!mlvm_bytecode_operand_layout(layout->as.array.items[i], &operand)) goto fail;
        bits = 0;
        for (j = 0; j < operand.width; ++j) {
            if (!mlvm_bytecode_read(bytes, offset, &raw)) {
                *error = "truncated or invalid operand byte";
                goto fail;
            }
            bits |= (uint64_t)raw << (j * 8);
        }
        if (operand.is_signed && (raw & 128u)) {
            mask = operand.width < 8 ? (UINT64_C(1) << (operand.width * 8)) - 1 : UINT64_MAX;
            number = -(long long)(mask ^ bits) - 1;
        } else {
            number = (long long)bits;
        }
        if (!mlvm_k_push(operands, mlvm_k_integer(number))) goto fail;
    }
    if (!mlvm_k_put(result, "size", mlvm_k_integer((long long)(*offset - start)))) goto fail;
    return result;
fail:
    mlvm_k_free(result);
    return NULL;
}

static inline mlvm_k_value *mlvm_bytecode_disassemble(const mlvm_k_value *instruction)
{
    const mlvm_k_value *operands = mlvm_k_get(instruction, "operands");
    const char *name = mlvm_value_name(mlvm_k_get(instruction, "opcode"));
    size_t i, used, capacity = strlen(name) + 32 + operands->as.array.len * 24;
    char *text = (char *)malloc(capacity);
    mlvm_k_value *line;
    if (!text) return NULL;
    used = (size_t)snprintf(text, capacity, "%lld: %s",
                            mlvm_k_get(instruction, "offset")->as.integer, name);
    for (i = 0; i < operands->as.array.len; ++i)
        used += (size_t)snprintf(text + used, capacity - used, "%s%lld",
                                 i ? ", " : " ", operands->as.array.items[i]->as.integer);
    line = mlvm_k_string(text);
    free(text);
    return line;
}

static inline mlvm_k_value *mlvm_bytecode_decode_stream(const mlvm_k_value *bytes,
    const mlvm_bytecode_table *table, const char *mode, const char **error)
{
    mlvm_k_value *result = NULL, *inst = NULL, *line = NULL;
    size_t offset = 0, code;
    int listing = !strcmp(mode, "disassemble"), threading = !strcmp(mode, "thread_code");
    if (!mlvm_value_kind(bytes, MLVM_K_ARRAY) || bytes->as.array.len > MLVM_BYTECODE_MAX_LENGTH)
        return mlvm_value_error(error, "expected a bounded bytecode byte array");
    result = mlvm_k_new(MLVM_K_ARRAY);
    if (!result) return NULL;
    while (offset < bytes->as.array.len) {
        inst = mlvm_bytecode_decode_one(bytes, table, &offset, error);
        if (!inst) goto fail;
        if (listing) {
            line = mlvm_bytecode_disassemble(inst);
            mlvm_k_free(inst);
            inst = line;
        } else if (threading) {
            const mlvm_k_value *handler;
            const mlvm_k_value *opcode = mlvm_k_get(inst, "opcode");
            code = mlvm_bytecode_find(table, opcode->as.string);
            handler = mlvm_k_get(table->records[code], "handler");
            if (!mlvm_k_put(inst, "handler", mlvm_k_clone(handler ? handler : opcode))) goto fail;
        }
        if (!mlvm_k_array_append(result, inst)) goto fail;
        inst = NULL;
    }
    return result;
fail:
    mlvm_k_free(inst);
    mlvm_k_free(result);
    return NULL;
}

static inline mlvm_k_value *mlvm_bytecode_decode(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload), *bytes = mlvm_k_get(input, "bytecode");
    mlvm_bytecode_table table;
    size_t offset;
    long long position;
    (void)options;
    (void)ctx;
    if (!mlvm_bytecode_parse_table(input, &table) || !mlvm_value_kind(bytes, MLVM_K_ARRAY) ||
        bytes->as.array.len > MLVM_BYTECODE_MAX_LENGTH)
        return mlvm_value_error(error, "expected a valid opcode_table and bounded bytecode array");
    if (!strcmp(op, "decode_instruction")) {
        if (!mlvm_value_optional_nat(input, "offset", 0, &position) ||
            (unsigned long long)position >= bytes->as.array.len)
            return mlvm_value_error(error, "bytecode offset out of range");
        offset = (size_t)position;
        return mlvm_bytecode_decode_one(bytes, &table, &offset, error);
    }
    return mlvm_value_object_field(!strcmp(op, "disassemble") ? "disassembly" : "instructions",
                                    mlvm_bytecode_decode_stream(bytes, &table, op, error));
}

static inline mlvm_k_value *mlvm_bytecode_dispatch(const char *op, const mlvm_k_value *payload,
    const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload), *value, *handler;
    const char *strategy = mlvm_value_name(mlvm_k_get(input, "strategy"));
    mlvm_bytecode_table table;
    mlvm_k_value *entries = NULL, *entry = NULL;
    size_t i;
    (void)options;
    (void)ctx;
    if (!strcmp(op, "select_strategy")) {
        const mlvm_k_value *host = mlvm_k_get(input, "computed_goto");
        if ((!strategy && mlvm_k_get(input, "strategy")) ||
            (host && !mlvm_value_kind(host, MLVM_K_BOOL)))
            return mlvm_value_error(error, "invalid dispatch strategy or computed_goto capability");
        if (!strategy) strategy = host && host->as.boolean ? "table" : "switch";
        if (strcmp(strategy, "switch") && strcmp(strategy, "table") && strcmp(strategy, "threaded"))
            return mlvm_value_error(error, "unknown dispatch strategy");
        if (strcmp(strategy, "switch") && (!host || !host->as.boolean))
            return mlvm_value_error(error, "requested dispatch strategy requires computed goto");
        return mlvm_k_string(strategy);
    }
    if (!mlvm_bytecode_parse_table(input, &table))
        return mlvm_value_error(error, "expected a valid opcode_table");
    if (!strcmp(op, "thread_code"))
        return mlvm_value_object_field("threaded", mlvm_bytecode_decode_stream(
            mlvm_k_get(input, "bytecode"), &table, op, error));
    entries = mlvm_k_new(MLVM_K_ARRAY);
    if (!entries) return NULL;
    for (i = 0; i < 256; ++i) {
        value = table.records[i];
        if (!value) continue;
        handler = mlvm_k_get(value, "handler");
        entry = mlvm_value_object_field("code", mlvm_k_integer((long long)i));
        if (!mlvm_k_put(entry, "handler", handler ? mlvm_k_clone(handler) : mlvm_k_string(table.names[i])) ||
            !mlvm_k_array_append(entries, entry)) {
            mlvm_k_free(entry);
            mlvm_k_free(entries);
            return NULL;
        }
    }
    return mlvm_value_object_field("dispatch_table", entries);
}

#endif
