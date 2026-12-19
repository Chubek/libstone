#include "shiba30_pp.h"
#include <stdio.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "line %d: %s (%s)\n", __LINE__, #test, sh_error(c)); \
    sh_free(c); return 1; } } while (0)

static sh_id find(const sh_context *c, const char *kind) {
    sh_node node;
    for (sh_id id = 0; id < sh_count(c, SH_AST); ++id)
        if (sh_get(c, SH_AST, id, &node) && !strcmp(node.kind, kind)) return id;
    return SH_NONE;
}

static int locked(void *user, sh_id id, const sh_node *node, size_t depth) {
    (void)id; (void)node; (void)depth;
    return !sh_atx_remove(user, 0) && !sh_contract_child(user, "port", 1, NULL, NULL);
}

/* #consume expands a single macro once and removes the definition. */
static int consume(sh_context *c, const sh_request *req, void *user) {
    (void)user;
    int present;
    if (!sh_pp_defined(c, req->argument, &present)) return 0;
    if (!present) return sh_fail(c, "already consumed");
    return sh_pp_expand(c, req->argument, req->line, req->write, req->writer) &&
           sh_pp_undef(c, req->argument);
}

int main(void) {
    sh_context *c = sh_new();
    CHECK(c && !sh_atx_count(c));
    char label[] = "base";
    sh_atx_spec rule = {SH_PRIMARY, label, "R = 'get' '(' '@id' ')';", "get", 0, 0};
    CHECK(sh_atx_register(c, &rule));
    label[0] = 'X';
    sh_atx_spec view;
    CHECK(sh_atx_at(c, 0, &view) && !strcmp(view.label, "base") && view.max_tokens == 512);
    CHECK(!sh_atx_at(c, 1, &view) && !sh_atx_at(c, 0, NULL));
    rule.label = "winner";
    rule.priority = 4;
    rule.max_tokens = 4;
    CHECK(sh_atx_register(c, &rule));
    rule.label = "short";
    rule.ebnf = "S = 'get';";
    rule.priority = 20;
    CHECK(sh_atx_register(c, &rule));
    rule.max_tokens = 513;
    CHECK(!sh_atx_register(c, &rule));
    rule.max_tokens = 0;
    rule.ebnf = "R = 'other' 'get';";
    CHECK(!sh_atx_register(c, &rule) && strstr(sh_error(c), "first terminal"));
    CHECK(!sh_atx(c, SH_PRIMARY, "empty", "E = [ 'nothing' ];"));
    CHECK(sh_atx_count(c) == 3);
    const char source[] = "\nint value = get(console);";
    CHECK(sh_parse_c(c, source, sizeof source - 1, "raw.c"));
    sh_id id = find(c, "winner");
    sh_node node;
    CHECK(id != SH_NONE && sh_get(c, SH_AST, id, &node) && node.count == 4);
    CHECK(sh_root(c, SH_CST) != SH_NONE && sh_instruction_count(c) == 0);
    CHECK(sh_walk(c, SH_AST, locked, c) && sh_atx_count(c) == 3);
    CHECK(sh_contract(c, "winner", 4, 4));
    CHECK(sh_contract_child(c, "winner", 2, "identifier", "console"));
    CHECK(sh_validate(c));
    CHECK(sh_rewrite(c, node.children[2], "identifier", "other"));
    CHECK(!sh_validate(c) && strstr(sh_error(c), "raw.c:2:") && strstr(sh_error(c), "child 2"));
    CHECK(sh_contract_child(c, "winner", 2, NULL, NULL) && sh_validate(c));
    CHECK(sh_contract_child(c, "winner", 4, "number", NULL));
    CHECK(!sh_validate(c) && strstr(sh_error(c), "missing child 4"));
    CHECK(sh_atx_remove(c, 2) && sh_atx_remove(c, 1) && !sh_atx_remove(c, 1));
    CHECK(sh_parse_c(c, source, sizeof source - 1, "raw.c") && find(c, "base") != SH_NONE);
    const char bad[] = "int value = get(42);";
    CHECK(!sh_parse_c(c, bad, sizeof bad - 1, "bad.c"));
    CHECK(strstr(sh_error(c), "expected ATX base") && !sh_count(c, SH_AST));
    CHECK(sh_atx_remove(c, 0));
    CHECK(sh_parse_c(c, bad, sizeof bad - 1, "plain.c"));
    CHECK(sh_atx(c, SH_PRIMARY, "first", "R = 'get' '(' '@number' ')';"));
    CHECK(sh_atx(c, SH_PRIMARY, "second", "R = 'get' '(' '@number' ')';"));
    CHECK(sh_parse_c(c, bad, sizeof bad - 1, "plain.c") && find(c, "first") != SH_NONE);
    int present;
    CHECK(!sh_pp_defined(c, "VALUE", &present));
    CHECK(!sh_pp_undef(c, "VALUE") && !sh_pp_expand(c, "", 1, NULL, NULL));
    CHECK(sh_register(c, SH_DIRECTIVE, "consume", consume, NULL));
    CHECK(sh_define_object(c, "VALUE", "__LINE__"));
    const char twice[] = "#consume VALUE\n#consume VALUE\n";
    CHECK(!sh_preprocess(c, twice, sizeof twice - 1, "pp.c", NULL));
    CHECK(strstr(sh_error(c), "already consumed"));
    const char once[] = "#line 27\n#consume VALUE\nVALUE\n";
    CHECK(sh_preprocess(c, once, sizeof once - 1, "pp.c", NULL));
    size_t size;
    const char *out = sh_source(c, &size);
    CHECK(out && size && strstr(out, "27") && strstr(out, "VALUE"));
    sh_free(c);
    return 0;
}
