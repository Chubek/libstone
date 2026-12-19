#include "shiba30.h"
#include <stdio.h>
#include <string.h>

static int region(sh_context *ctx, const sh_request *request, void *user) {
    (void)ctx;
    (void)user;
    return request->write(request->writer, "int ", 4) &&
           request->write(request->writer, request->argument, strlen(request->argument)) &&
           request->write(request->writer, ";", 1);
}

static int list_symbols(void *user, sh_id id, const sh_node *node, size_t depth) {
    (void)id;
    (void)depth;
    if (strcmp(node->kind, "binding") == 0) return fprintf(user, "%s\n", node->text) > 0;
    return 1;
}

int main(void) {
    sh_context *ctx = sh_new();
    const char input[] = "#region sample\nint other;\n";
    sh_options options = {.target = "graph", .format = "bson", .sink = "memory"};
    if (!ctx || !sh_register(ctx, SH_DIRECTIVE, "region", region, NULL) ||
        !sh_contract(ctx, "binding", 1, 2) ||
        !sh_compile(ctx, input, sizeof input - 1, "example.c", &options) ||
        !sh_walk(ctx, SH_AST, list_symbols, stdout)) {
        fprintf(stderr, "%s\n", sh_error(ctx));
        sh_free(ctx);
        return 1;
    }
    size_t bytes;
    const void *bson = sh_output(ctx, &bytes);
    if (bson) printf("%zu bytes, %zu edges\n", bytes, sh_edge_count(ctx));
    sh_free(ctx);
    return 0;
}
