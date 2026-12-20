#include "typecheck.h"
#include <setjmp.h>
#include <stdarg.h>
#include <string.h>

typedef struct Function Function;
typedef struct Binding {
    const char *name;
    Type *scheme;
    Function *function;
    struct Binding *next;
} Binding;
typedef struct Constructor {
    const Variant *variant;
    Type *owner, *signature;
    struct Constructor *next;
} Constructor;
struct Function {
    Decl *decl;
    Type *signature;
    size_t index, low;
    bool on_stack;
    Function *stack_next, *next;
};
typedef struct Checker {
    Types types;
    Program *program;
    Diagnostics *errors, *warnings;
    Binding *globals;
    Constructor *constructors;
    Function *functions, *stack, *current;
    size_t next_index;
    unsigned depth;
    jmp_buf failed;
} Checker;

static void error(Checker *c, Span span, const char *fmt, ...) {
    char message[512];
    va_list ap; va_start(ap, fmt);
    vsnprintf(message, sizeof message, fmt, ap); va_end(ap);
    diagnostic_add(c->errors, span, "%s", message);
    longjmp(c->failed, 1);
}
static void unify(Checker *c, Type *a, Type *b, Span span) {
    UnifyResult result = type_unify(a, b);
    if (result == UNIFY_OK) return;
    char left[160], right[160];
    type_format(a, left, sizeof left); type_format(b, right, sizeof right);
    error(c, span, "%s: %s versus %s",
          result == UNIFY_OCCURS ? "infinite type (occurs check)" : "type mismatch", left, right);
}
static Type *base(Checker *c, TypeKind kind) { return type_new(&c->types, kind); }
static Type *fresh(Checker *c, unsigned level) { return type_variable(&c->types, level); }
static Type **array(Checker *c, size_t n) {
    if (n > SIZE_MAX / sizeof(Type *)) error(c, (Span){0}, "type array too large");
    return arena_alloc(c->types.arena, n * sizeof(Type *));
}
static Binding *binding(Checker *c, Binding *env, const char *name, Type *type, Function *fn) {
    Binding *b = arena_alloc(c->types.arena, sizeof(*b));
    b->name = name; b->scheme = type; b->function = fn; b->next = env;
    return b;
}
static Binding *find(Binding *env, const char *name) {
    for (; env; env = env->next) if (!strcmp(env->name, name)) return env;
    return NULL;
}
static Constructor *constructor(Checker *c, const char *name) {
    for (Constructor *k = c->constructors; k; k = k->next)
        if (!strcmp(k->variant->name, name)) return k;
    return NULL;
}
static TypeKind primitive_type(const char *name) {
    static const char *const names[] = {"int", "bool", "unit", "string", "ptr"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i)
        if (!strcmp(name, names[i])) return (TypeKind)(TY_INT + i);
    return TY_NAMED;
}
static Type *annotation(Checker *c, const TypeSyntax *syntax, unsigned level) {
    if (!syntax) return fresh(c, level);
    if (syntax->kind == TS_NAME) {
        TypeKind kind = primitive_type(syntax->name);
        if (kind != TY_NAMED) return base(c, kind);
        for (Decl *d = c->program->decls; d; d = d->next)
            if (d->kind == DECL_TYPE && !strcmp(d->name, syntax->name)) {
                Type *t = base(c, TY_NAMED); t->name = d->name; return t;
            }
        error(c, syntax->span, "unknown type '%s'", syntax->name);
    }
    if (syntax->kind == TS_TUPLE && !syntax->count) return base(c, TY_UNIT);
    Type **items = array(c, syntax->count);
    for (size_t i = 0; i < syntax->count; ++i) items[i] = annotation(c, syntax->items[i], level);
    if (syntax->kind == TS_FUNCTION)
        return type_function(&c->types, items, syntax->count, annotation(c, syntax->result, level));
    Type *t = base(c, TY_TUPLE); t->items = items; t->count = syntax->count; return t;
}
static void distinct_params(Checker *c, const Param *params, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (!params[i].name) continue;
        for (size_t j = 0; j < i; ++j)
            if (params[j].name && !strcmp(params[i].name, params[j].name))
                error(c, params[i].span, "duplicate parameter '%s'", params[i].name);
    }
}
static Type *signature(Checker *c, Param *params, size_t n, TypeSyntax *result) {
    distinct_params(c, params, n);
    Type **items = array(c, n);
    for (size_t i = 0; i < n; ++i) items[i] = annotation(c, params[i].annotation, 1);
    return type_function(&c->types, items, n, annotation(c, result, 1));
}
static Type *infer(Checker *c, Binding *env, Expr *e, unsigned level);
static void check_function(Checker *c, Function *f);

static Type *variable(Checker *c, Binding *env, Expr *e, unsigned level) {
    Constructor *k = constructor(c, e->as.name);
    if (k) {
        if (k->variant->count)
            error(c, e->span, "constructor '%s' needs %zu argument(s); it is not a first-class function",
                  e->as.name, k->variant->count);
        return k->owner;
    }
    Binding *b = find(env, e->as.name);
    if (!b) error(c, e->span, "unbound name '%s'", e->as.name);
    if (b->function) {
        Function *f = b->function;
        if (!f->index) {
            check_function(c, f);
            if (f->on_stack && c->current && f->low < c->current->low)
                c->current->low = f->low;
        } else if (f->on_stack && c->current && f->index < c->current->low) {
            c->current->low = f->index;
        }
        /* Recursive groups share monotypes until every body is checked. */
        if (f->on_stack) return f->signature;
    }
    return type_instantiate(&c->types, b->scheme, level);
}
static Type *call(Checker *c, Binding *env, Expr *e, unsigned level) {
    Expr *callee = e->as.call.callee;
    Constructor *k = callee->kind == EX_VAR ? constructor(c, callee->as.name) : NULL;
    Type *fn = k ? k->signature : infer(c, env, callee, level);
    if (k) callee->type = fn; /* callee-only constructor signature, not a runtime closure */
    fn = type_prune(fn);
    if (fn->kind != TY_VAR && fn->kind != TY_FUNCTION)
        error(c, callee->span, "attempt to call a non-function");
    if (fn->kind == TY_FUNCTION && fn->count != e->as.call.count)
        error(c, e->span, "arity mismatch: expected %zu argument(s), got %zu", fn->count, e->as.call.count);
    if (fn->kind == TY_VAR) {
        Type **params = array(c, e->as.call.count);
        for (size_t i = 0; i < e->as.call.count; ++i) params[i] = fresh(c, level);
        Type *shape = type_function(&c->types, params, e->as.call.count, fresh(c, level));
        unify(c, fn, shape, callee->span); fn = shape;
    }
    for (size_t i = 0; i < e->as.call.count; ++i)
        unify(c, fn->items[i], infer(c, env, e->as.call.args[i], level), e->as.call.args[i]->span);
    return fn->result;
}
static Type *match(Checker *c, Binding *env, Expr *e, unsigned level) {
    Type *subject = infer(c, env, e->as.match.subject, level), *result = fresh(c, level);
    for (size_t i = 0; i < e->as.match.count; ++i) {
        MatchArm *arm = &e->as.match.arms[i];
        Constructor *k = constructor(c, arm->constructor);
        if (!k) error(c, arm->span, "unknown constructor '%s'", arm->constructor);
        if (arm->count != k->variant->count)
            error(c, arm->span, "pattern arity mismatch for '%s': expected %zu, got %zu",
                  arm->constructor, k->variant->count, arm->count);
        unify(c, subject, k->owner, arm->span);
        Binding *local = env;
        for (size_t j = 0; j < arm->count; ++j) {
            for (size_t n = 0; n < j; ++n)
                if (!strcmp(arm->bindings[j], arm->bindings[n]))
                    error(c, arm->span, "duplicate pattern binding '%s'", arm->bindings[j]);
            local = binding(c, local, arm->bindings[j], k->signature->items[j], NULL);
        }
        unify(c, result, infer(c, local, arm->body, level), arm->body->span);
    }
    subject = type_prune(subject);
    if (c->warnings && subject->kind == TY_NAMED) {
        for (Constructor *k = c->constructors; k; k = k->next) {
            if (strcmp(k->owner->name, subject->name)) continue;
            bool covered = false;
            for (size_t i = 0; i < e->as.match.count; ++i)
                if (!strcmp(k->variant->name, e->as.match.arms[i].constructor)) covered = true;
            if (!covered) diagnostic_add(c->warnings, e->span,
                "non-exhaustive match: missing constructor '%s'", k->variant->name);
        }
    }
    return result;
}
static Type *infer(Checker *c, Binding *env, Expr *e, unsigned level) {
    if (++c->depth > 512) error(c, e->span, "type inference nesting limit exceeded");
    Type *t = NULL;
    switch (e->kind) {
    case EX_INT: t = base(c, TY_INT); break;
    case EX_BOOL: t = base(c, TY_BOOL); break;
    case EX_UNIT: t = base(c, TY_UNIT); break;
    case EX_STRING: t = base(c, TY_STRING); break;
    case EX_VAR: t = variable(c, env, e, level); break;
    case EX_UNARY:
        t = base(c, e->as.unary.op == TOK_MINUS ? TY_INT : TY_BOOL);
        unify(c, t, infer(c, env, e->as.unary.operand, level), e->as.unary.operand->span);
        break;
    case EX_BINARY: {
        TokenKind op = e->as.binary.op;
        Type *left = infer(c, env, e->as.binary.left, level);
        Type *right = infer(c, env, e->as.binary.right, level);
        if (op == TOK_EQEQ || op == TOK_NE) {
            unify(c, left, right, e->as.binary.right->span); t = base(c, TY_BOOL);
        } else {
            Type *operand = base(c, op == TOK_AND || op == TOK_OR ? TY_BOOL : TY_INT);
            unify(c, operand, left, e->as.binary.left->span);
            unify(c, operand, right, e->as.binary.right->span);
            t = base(c, op == TOK_AND || op == TOK_OR || op == TOK_LT || op == TOK_LE ||
                        op == TOK_GT || op == TOK_GE ? TY_BOOL : TY_INT);
        }
        break;
    }
    case EX_LET: {
        Type *value = infer(c, env, e->as.let.value, level + 1);
        if (e->as.let.annotation)
            unify(c, value, annotation(c, e->as.let.annotation, level + 1), e->as.let.value->span);
        type_generalize(value, level);
        t = infer(c, binding(c, env, e->as.let.name, value, NULL), e->as.let.body, level);
        break;
    }
    case EX_BLOCK:
        t = base(c, TY_UNIT);
        for (size_t i = 0; i < e->as.list.count; ++i) t = infer(c, env, e->as.list.items[i], level);
        break;
    case EX_IF: {
        unify(c, base(c, TY_BOOL), infer(c, env, e->as.conditional.condition, level),
              e->as.conditional.condition->span);
        t = infer(c, env, e->as.conditional.then_branch, level);
        unify(c, t, infer(c, env, e->as.conditional.else_branch, level), e->as.conditional.else_branch->span);
        break;
    }
    case EX_FN: {
        distinct_params(c, e->as.fn.params, e->as.fn.count);
        Type **params = array(c, e->as.fn.count);
        Binding *local = env;
        for (size_t i = 0; i < e->as.fn.count; ++i) {
            params[i] = annotation(c, e->as.fn.params[i].annotation, level);
            local = binding(c, local, e->as.fn.params[i].name, params[i], NULL);
        }
        Type *result = infer(c, local, e->as.fn.body, level);
        if (e->as.fn.result) unify(c, result, annotation(c, e->as.fn.result, level), e->as.fn.body->span);
        t = type_function(&c->types, params, e->as.fn.count, result);
        break;
    }
    case EX_CALL: t = call(c, env, e, level); break;
    case EX_TUPLE:
        t = base(c, TY_TUPLE); t->count = e->as.list.count; t->items = array(c, t->count);
        for (size_t i = 0; i < t->count; ++i) t->items[i] = infer(c, env, e->as.list.items[i], level);
        break;
    case EX_MATCH: t = match(c, env, e, level); break;
    case EX_WHILE:
        unify(c, base(c, TY_BOOL), infer(c, env, e->as.loop.condition, level), e->as.loop.condition->span);
        (void)infer(c, env, e->as.loop.body, level);
        t = base(c, TY_UNIT); break;
    }
    e->type = t; --c->depth; return t;
}
/* On-demand Tarjan traversal of top-level dependencies. A reference to an
 * active function shares its monotype; a finished component is instantiated.
 * Local bindings never create dependency edges. This permits forward calls
 * without making unrelated top-level declarations monomorphic together. */
static void check_function(Checker *c, Function *f) {
    f->index = f->low = ++c->next_index;
    f->on_stack = true; f->stack_next = c->stack; c->stack = f;
    Function *previous = c->current; c->current = f;
    Binding *env = c->globals;
    for (size_t i = 0; i < f->decl->param_count; ++i)
        env = binding(c, env, f->decl->params[i].name, f->signature->items[i], NULL);
    unify(c, f->signature->result, infer(c, env, f->decl->body, 1), f->decl->body->span);
    c->current = previous;
    if (f->low == f->index) {
        Function *member;
        do {
            member = c->stack; c->stack = member->stack_next; member->on_stack = false;
            type_generalize(member->signature, 0);
        } while (member != f);
    }
}
static void builtin(Checker *c, const char *name, size_t n, TypeKind a, TypeKind b, TypeKind result) {
    Type **params = array(c, n);
    if (n) params[0] = base(c, a);
    if (n > 1) params[1] = base(c, b);
    c->globals = binding(c, c->globals, name,
        type_function(&c->types, params, n, base(c, result)), NULL);
}
static void initialize(Checker *c) {
    for (Decl *d = c->program->decls; d; d = d->next) {
        if (d->kind == DECL_TYPE && primitive_type(d->name) != TY_NAMED)
            error(c, d->span, "cannot redeclare primitive type '%s'", d->name);
        for (Decl *p = c->program->decls; p != d; p = p->next)
            if ((p->kind == DECL_TYPE) == (d->kind == DECL_TYPE) && !strcmp(p->name, d->name))
                error(c, d->span, "duplicate declaration '%s'", d->name);
    }
    builtin(c, "print_int", 1, TY_INT, TY_UNIT, TY_UNIT);
    builtin(c, "print_string", 1, TY_STRING, TY_UNIT, TY_UNIT);
    builtin(c, "putchar", 1, TY_INT, TY_UNIT, TY_INT);
    builtin(c, "read_byte", 0, TY_UNIT, TY_UNIT, TY_INT);
    builtin(c, "alloc", 1, TY_INT, TY_UNIT, TY_PTR);
    builtin(c, "load", 1, TY_PTR, TY_UNIT, TY_INT);
    builtin(c, "store", 2, TY_PTR, TY_INT, TY_UNIT);
    builtin(c, "free", 1, TY_PTR, TY_UNIT, TY_UNIT);
    for (Decl *d = c->program->decls; d; d = d->next) {
        if (d->kind != DECL_TYPE) continue;
        Type *owner = base(c, TY_NAMED); owner->name = d->name;
        for (size_t i = 0; i < d->variant_count; ++i) {
            Variant *v = &d->variants[i];
            if (constructor(c, v->name) || find(c->globals, v->name))
                error(c, v->span, "duplicate constructor or builtin name '%s'", v->name);
            Constructor *k = arena_alloc(c->types.arena, sizeof(*k));
            k->variant = v; k->owner = owner;
            Type **fields = array(c, v->count);
            for (size_t j = 0; j < v->count; ++j) fields[j] = annotation(c, v->fields[j], 0);
            k->signature = type_function(&c->types, fields, v->count, owner);
            k->next = c->constructors; c->constructors = k;
        }
    }
    for (Decl *d = c->program->decls; d; d = d->next) {
        if (d->kind == DECL_TYPE) continue;
        if (constructor(c, d->name)) error(c, d->span, "declaration collides with constructor '%s'", d->name);
        Type *sig = signature(c, d->params, d->param_count, d->result);
        Function *f = NULL;
        if (d->kind == DECL_FN) {
            f = arena_alloc(c->types.arena, sizeof(*f));
            f->decl = d; f->signature = sig; f->next = c->functions; c->functions = f;
        } else {
            Binding *primitive = find(c->globals, d->name);
            if (primitive) unify(c, primitive->scheme, sig, d->span);
            /* Externs have signatures, but no inferred definition to generalize. */
            for (size_t i = 0; i < d->param_count; ++i)
                if (!d->params[i].annotation) error(c, d->span, "extern parameter needs a type");
            if (!d->result) error(c, d->span, "extern result needs a type");
        }
        c->globals = binding(c, c->globals, d->name, sig, f);
    }
}
bool typecheck_program(Program *program, Arena *arena, Diagnostics *errors, Diagnostics *warnings) {
    if (!program || errors->count || errors == warnings) return false;
    /* Keep mutable state in the arena, not automatic objects across longjmp. */
    Checker *c = arena_alloc(arena, sizeof(*c));
    c->types.arena = arena; c->program = program; c->errors = errors; c->warnings = warnings;
    if (setjmp(c->failed)) return false;
    initialize(c);
    for (Function *f = c->functions; f; f = f->next) if (!f->index) check_function(c, f);
    return true;
}
