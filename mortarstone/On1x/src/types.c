#include "types.h"
#include <limits.h>
#include <stdarg.h>
#include <string.h>

Type *type_new(Types *types, TypeKind kind) {
    Type *t = arena_alloc(types->arena, sizeof(*t));
    t->kind = kind;
    return t;
}
Type *type_variable(Types *types, unsigned level) {
    Type *t = type_new(types, TY_VAR);
    t->id = types->next_id++;
    t->level = level;
    return t;
}
Type *type_function(Types *types, Type **params, size_t count, Type *result) {
    Type *t = type_new(types, TY_FUNCTION);
    t->items = params; t->count = count; t->result = result;
    return t;
}
Type *type_prune(Type *t) {
    if (t->kind == TY_VAR && t->link) t->link = type_prune(t->link);
    return t->kind == TY_VAR && t->link ? t->link : t;
}
static bool occurs_and_lower(Type *var, Type *t) {
    t = type_prune(t);
    if (var == t) return true;
    if (t->kind == TY_VAR) {
        if (t->level > var->level) t->level = var->level;
    }
    for (size_t i = 0; i < t->count; ++i)
        if (occurs_and_lower(var, t->items[i])) return true;
    return t->result && occurs_and_lower(var, t->result);
}
UnifyResult type_unify(Type *a, Type *b) {
    a = type_prune(a); b = type_prune(b);
    if (a == b) return UNIFY_OK;
    if (a->kind == TY_VAR || b->kind == TY_VAR) {
        if (a->kind != TY_VAR) { Type *tmp = a; a = b; b = tmp; }
        /* Quantified variables must be instantiated before unification. */
        if (a->level == UINT_MAX || (b->kind == TY_VAR && b->level == UINT_MAX))
            return UNIFY_MISMATCH;
        if (occurs_and_lower(a, b)) return UNIFY_OCCURS;
        a->link = b;
        return UNIFY_OK;
    }
    if (a->kind != b->kind || a->count != b->count) return UNIFY_MISMATCH;
    if (a->kind == TY_NAMED && strcmp(a->name, b->name)) return UNIFY_MISMATCH;
    for (size_t i = 0; i < a->count; ++i) {
        UnifyResult r = type_unify(a->items[i], b->items[i]);
        if (r != UNIFY_OK) return r;
    }
    return a->kind == TY_FUNCTION ? type_unify(a->result, b->result) : UNIFY_OK;
}
void type_generalize(Type *t, unsigned level) {
    t = type_prune(t);
    if (t->kind == TY_VAR && t->level > level) t->level = UINT_MAX;
    for (size_t i = 0; i < t->count; ++i) type_generalize(t->items[i], level);
    if (t->result) type_generalize(t->result, level);
}
typedef struct Copy { Type *old, *fresh; struct Copy *next; } Copy;
static Type *instantiate(Types *types, Type *t, unsigned level, Copy **map) {
    t = type_prune(t);
    if (t->kind == TY_VAR) {
        if (t->level != UINT_MAX) return t;
        for (Copy *m = *map; m; m = m->next) if (m->old == t) return m->fresh;
        Copy *m = arena_alloc(types->arena, sizeof(*m));
        m->old = t; m->fresh = type_variable(types, level); m->next = *map; *map = m;
        return m->fresh;
    }
    if (!t->count && !t->result) return t;
    Type *copy = type_new(types, t->kind);
    copy->name = t->name; copy->count = t->count;
    copy->items = arena_alloc(types->arena, t->count * sizeof(*copy->items));
    for (size_t i = 0; i < t->count; ++i)
        copy->items[i] = instantiate(types, t->items[i], level, map);
    if (t->result) copy->result = instantiate(types, t->result, level, map);
    return copy;
}
Type *type_instantiate(Types *types, Type *scheme, unsigned level) {
    Copy *map = NULL;
    return instantiate(types, scheme, level, &map);
}
typedef struct Text { char *buffer; size_t capacity, used; unsigned budget; } Text;
static void append(Text *out, const char *fmt, ...) {
    if (out->used >= out->capacity) return;
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(out->buffer + out->used, out->capacity - out->used, fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t left = out->capacity - out->used;
        out->used += (size_t)n < left ? (size_t)n : left - 1;
    }
}
static void format(Type *t, Text *out, unsigned depth) {
    if (!out->budget || depth > 16) { append(out, "..."); return; }
    --out->budget;
    t = type_prune(t);
    static const char *const names[] = {NULL, "int", "bool", "unit", "string", "ptr"};
    if (t->kind == TY_VAR) append(out, "'t%zu", t->id);
    else if (t->kind <= TY_PTR) append(out, "%s", names[t->kind]);
    else if (t->kind == TY_NAMED) append(out, "%s", t->name);
    else {
        append(out, "(");
        for (size_t i = 0; i < t->count; ++i) {
            if (i) append(out, ", ");
            format(t->items[i], out, depth + 1);
        }
        append(out, ")");
        if (t->kind == TY_FUNCTION) { append(out, " -> "); format(t->result, out, depth + 1); }
    }
}
void type_format(Type *t, char *buffer, size_t capacity) {
    if (!capacity) return;
    buffer[0] = 0;
    Text out = {buffer, capacity, 0, 128};
    format(t, &out, 0);
}
