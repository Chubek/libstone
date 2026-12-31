#include "MLVM/backend/native.h"

#include <stdio.h>
#include <string.h>

static const char assembly[] =
    ".text\n"
    ".globl mlvm_demo_sum\n"
    "mlvm_demo_sum:\n"
    "    add rdi, rsi\n"
    "    jmp mlvm_demo_adjust\n";

static int equals(const mlvm_k_value *value, const char *text)
{
    return value && value->kind == MLVM_K_STRING && strcmp(value->as.string, text) == 0;
}

static int write_object(const char *path, const mlvm_k_value *bytes)
{
    if (!bytes || bytes->kind != MLVM_K_ARRAY || bytes->as.array.len == 0)
        return 0;
    for (size_t i = 0; i < bytes->as.array.len; ++i) {
        const mlvm_k_value *byte = bytes->as.array.items[i];
        if (byte->kind != MLVM_K_INTEGER || byte->as.integer < 0 || byte->as.integer > 255)
            return 0;
    }

    FILE *object = fopen(path, "wb");
    if (!object)
        return 0;
    for (size_t i = 0; i < bytes->as.array.len; ++i)
        if (fputc((int)bytes->as.array.items[i]->as.integer, object) == EOF) {
            fclose(object);
            return 0;
        }
    return fclose(object) == 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fputs("usage: mlvm_emit_amd64 OUTPUT.o\n", stderr);
        return 2;
    }
    mlvm_k_value *payload = mlvm_k_new(MLVM_K_OBJECT);
    mlvm_k_value *options = mlvm_k_new(MLVM_K_OBJECT);
    mlvm_k_value *envelope = NULL;
    int status = 1;
    if (!mlvm_k_put(payload, "assembly", mlvm_k_string(assembly)) ||
        !mlvm_k_put(payload, "target", mlvm_k_string("amd64")) ||
        !mlvm_k_put(payload, "format", mlvm_k_string("elf")) ||
        !mlvm_k_put(options, "operation", mlvm_k_string("build_binary"))) {
        fputs("cannot build BEKERN payload\n", stderr);
        goto done;
    }
    envelope = mlvm_bekern_run("bekern.codegen.binary_encoding", payload, options);
    const mlvm_k_value *result = mlvm_k_get(envelope, "result");
    const mlvm_k_value *artifact = mlvm_k_get(result, "value");
    if (!equals(mlvm_k_get(result, "status"), "ok") ||
        !equals(mlvm_k_get(artifact, "provider"), "sandstone")) {
        const mlvm_k_value *diagnostics = mlvm_k_get(result, "diagnostics");
        const mlvm_k_value *diagnostic = diagnostics && diagnostics->kind == MLVM_K_ARRAY &&
                                         diagnostics->as.array.len != 0
                                       ? diagnostics->as.array.items[0] : NULL;
        const mlvm_k_value *message = mlvm_k_get(diagnostic, "message");
        fprintf(stderr, "cannot assemble AMD64 ELF: %s\n",
                message && message->kind == MLVM_K_STRING ? message->as.string
                                                        : "missing Sandstone artifact");
        goto done;
    }
    if (!write_object(argv[1], mlvm_k_get(artifact, "bytes"))) {
        fprintf(stderr, "cannot write ELF object: %s\n", argv[1]);
        goto done;
    }
    status = 0;

done:
    mlvm_k_free(envelope);
    mlvm_k_free(options);
    mlvm_k_free(payload);
    return status;
}
