#include "shiba30.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x);                                \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
static int custom(sh_context *c, const sh_request *r, void *user) {
    (void)c;
    CHECK(r->line > 0);
    return r->write(r->writer, user, strlen(user));
}
static int format(sh_context *c, const sh_request *r, void *user) {
    (void)user;
    CHECK(sh_count(c, SH_AST) > 0 && r->size && *(const char *)r->data == '{');
    return r->write(r->writer, "A\0B", 3);
}
static int sink(sh_context *c, const sh_request *r, void *user) {
    (void)c;
    CHECK(r->size == 3 && !memcmp(r->data, "A\0B", 3));
    ++*(int *)user;
    return 1;
}
static int count(void *user, sh_id id, const sh_node *node, size_t depth) {
    (void)id;
    (void)depth;
    CHECK(node->begin <= node->end);
    ++*(size_t *)user;
    return 1;
}
static int analyze(sh_context *c, void *user) {
    return sh_walk(c, SH_AST, count, user);
}
static int transform(sh_context *c, void *user) {
    (void)user;
    sh_node n;
    for (sh_id i = 0; i < sh_count(c, SH_AST); ++i) {
        CHECK(sh_get(c, SH_AST, i, &n));
        if (!strcmp(n.kind, "number")) CHECK(sh_rewrite(c, i, "integer", "99"));
    }
    return 1;
}
static int adapt(sh_context *c, void *user) {
    (void)user;
    CHECK(sh_instruction_count(c) > 1 && sh_edge_count(c) > 0);
    CHECK(sh_reachable(c, sh_instruction_count(c) - 1, 0));
    CHECK(sh_clear_ir(c));
    sh_instruction a = {"load", "x", SH_NONE}, b = {"ret", "", sh_root(c, SH_AST)};
    sh_edge edge = {sh_emit(c, &a), 0, "value"};
    edge.to = sh_emit(c, &b);
    CHECK(edge.from == 0 && edge.to == 1);
    return sh_connect(c, &edge);
}
static int language(sh_context *c, const sh_request *r, void *user) {
    (void)user;
    CHECK(r->size == 4 && !memcmp(r->data, "ping", 4));
    sh_node n = {"word", "ping", 0, 4, NULL, 0};
    sh_id id = sh_add(c, SH_AST, &n);
    sh_node doc = {"doc", "", 0, 4, &id, 1};
    return sh_set_root(c, SH_AST, sh_add(c, SH_AST, &doc));
}
static int event(void *user, const char *name, const char *value, size_t depth) {
    if (depth == 0) CHECK(!strcmp(value, "tree"));
    CHECK(name && value);
    ++*(int *)user;
    return 1;
}
static int cancel(void *user, const char *name, const char *value, size_t depth) {
    (void)user;
    (void)name;
    (void)value;
    (void)depth;
    return 0;
}
static int bad_transform(sh_context *c, void *user) {
    (void)user;
    sh_id id = sh_root(c, SH_AST);
    sh_node n = {"cycle", "", 0, 1, &id, 1};
    return sh_replace(c, id, &n);
}
static int reject(void *user, const void *data, size_t size) {
    (void)user;
    (void)data;
    (void)size;
    return 0;
}
int main(void) {
    sh_context *c = sh_new();
    CHECK(c);
    CHECK(sh_define(c, "VALUE=7"));
    CHECK(sh_register(c, SH_DIRECTIVE, "build", custom, "int a = VALUE;"));
    CHECK(sh_register(c, SH_PRAGMA, "config", custom, "int b;"));
    CHECK(sh_register(c, SH_BLOCK, "Emit", custom, "int c;"));
    CHECK(sh_script_hook(c, SH_DIRECTIVE, "t", "tcl", "puts {int d;}"));
    CHECK(sh_script_hook(c, SH_DIRECTIVE, "l", "lua", "print('int e;')"));
    CHECK(sh_contract(c, "translation-unit", 5, 5));
    const char *input = "#build\n#pragma config abc\n#begin(Emit)\nxx\n#end(Emit)\n#t\n#l\n";
    size_t visited = 0, n = 0;
    CHECK(sh_add_pass(c, SH_ANALYZE, analyze, &visited));
    CHECK(sh_add_pass(c, SH_TRANSFORM, transform, NULL));
    CHECK(sh_add_pass(c, SH_ADAPT, adapt, NULL));
    CHECK(sh_compile(c, input, strlen(input), "sdk.c", NULL));
    CHECK(visited == sh_count(c, SH_AST));
    CHECK(sh_root(c, SH_CST) != SH_NONE && sh_count(c, SH_CST) > visited);
    CHECK(strstr(sh_output(c, &n), "integer") && n);
    CHECK(strstr(sh_source(c, NULL), "7"));
    const char *file;
    size_t line;
    CHECK(sh_location(c, 0, &file, &line) && line == 1 && !strcmp(file, "sdk.c"));
    CHECK(!sh_location(c, SIZE_MAX, &file, &line));
    sh_pragma p;
    CHECK(sh_pragma_count(c) == 1 && sh_pragma_at(c, 0, &p));
    CHECK(!strcmp(p.name, "config") && p.line == 2);
    int events = 0;
    CHECK(sh_events(c, event, &events) && events > 0 && !sh_events(c, cancel, NULL));
    sh_options o = {.target = "graph"};
    CHECK(sh_compile(c, input, strlen(input), "sdk.c", &o));
    CHECK(sh_reachable(c, 0, 1) && !sh_reachable(c, 1, 0));
    sh_edge edge;
    sh_instruction op;
    CHECK(sh_edge_at(c, 0, &edge) && !strcmp(edge.relation, "value"));
    CHECK(sh_instruction_at(c, 1, &op) && !strcmp(op.op, "ret"));
    int calls = 0;
    CHECK(sh_register(c, SH_FORMAT, "special", format, NULL));
    CHECK(sh_register(c, SH_SINK, "capture", sink, &calls));
    o.format = "special";
    o.sink = "capture";
    CHECK(sh_compile(c, input, strlen(input), "sdk.c", &o) && calls == 1);
    CHECK(!sh_compile(c, "int x;", 6, NULL, &o) && calls == 1);
    CHECK(strstr(sh_error(c), "contract"));
    sh_free(c);
    c = sh_new();
    CHECK(sh_register(c, SH_LANGUAGE, "ping", language, NULL) && sh_set_language(c, "ping"));
    CHECK(sh_contract(c, "doc", 1, 1));
    sh_options raw = {.no_preprocess = 1};
    CHECK(sh_compile(c, "ping", 4, "buffer", &raw));
    CHECK(sh_count(c, SH_AST) == 2 && !sh_get(c, SH_AST, SH_NONE, NULL));
    CHECK(sh_add_pass(c, SH_TRANSFORM, bad_transform, NULL));
    CHECK(!sh_compile(c, "ping", 4, NULL, &raw) && strstr(sh_error(c), "cyclic"));
    CHECK(!sh_compile(c, NULL, 1, NULL, NULL));
    sh_output(c, &n);
    CHECK(!n);
    sh_free(c);
    sh_script_data data = {0};
    char error[512] = {0};
    CHECK(!sh_lua("print('x')", &data, reject, NULL, error, sizeof error));
    CHECK(!sh_tcl("puts x", &data, reject, NULL, error, sizeof error));
    return 0;
}
