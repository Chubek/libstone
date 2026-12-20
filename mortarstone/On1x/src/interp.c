#define _POSIX_C_SOURCE 200809L
#include "interp.h"
#include <inttypes.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

typedef enum { V_INT, V_BOOL, V_UNIT, V_STRING, V_PTR, V_CLOSURE, V_PRIMITIVE,
               V_TUPLE, V_CONSTRUCTOR } VKind;
typedef struct Value Value;
typedef struct Env Env;
typedef struct Ctor Ctor;
typedef struct Ctx Ctx;

typedef struct Closure {
    const Decl *decl;       /* top-level fn, or NULL for anonymous */
    const Expr *expr;       /* anonymous fn */
    Env *env;
} Closure;

struct Value {
    VKind kind;
    union {
        int64_t i;
        bool b;
        struct { char *data; size_t len; } s;
        void *ptr;
        Closure closure;
        const char *prim;
        struct { Value **items; size_t count; } tuple;
        struct { const Ctor *ctor; Value **args; size_t count; } con;
    } as;
};

struct Env { const char *name; Value *value; Env *next; };

struct Ctor {
    const char *name;
    const char *type_name;
    size_t arity;
    int tag;
    const Ctor *next;
};

struct Ctx {
    FILE *out;
    Arena *arena;          /* temporary allocations for values are malloc'd */
    Ctor *ctors;
    Env *globals;
    jmp_buf fail;
    char *err;
    size_t errcap;
};

static void fail(Ctx *c, Span sp, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    if (c->errcap) {
        int n = snprintf(c->err, c->errcap, "line %u:%u: ", sp.line, sp.column);
        if (n < 0) n = 0;
        if ((size_t)n < c->errcap) vsnprintf(c->err + n, c->errcap - (size_t)n, fmt, ap);
        else c->err[c->errcap - 1] = 0;
    }
    va_end(ap);
    longjmp(c->fail, 1);
}

static void *xcalloc(Ctx *c, size_t n, size_t s) {
    void *p = calloc(n ? n : 1, s ? s : 1);
    if (!p) fail(c, (Span){0}, "out of memory");
    return p;
}
static char *xstrndup(Ctx *c, const char *s, size_t n) {
    char *p = xcalloc(c, n + 1, 1); memcpy(p, s, n); p[n] = 0; return p;
}
static Value *value(Ctx *c, VKind k) {
    Value *v = xcalloc(c, 1, sizeof(*v)); v->kind = k; return v;
}
static Value *vint(Ctx *c, int64_t i) { Value *v=value(c,V_INT); v->as.i=i; return v; }
static Value *vbool(Ctx *c, bool b) { Value *v=value(c,V_BOOL); v->as.b=b; return v; }
static Value *vunit(Ctx *c) { return value(c,V_UNIT); }
static Value *vstr(Ctx *c, const char *s, size_t n) {
    Value *v=value(c,V_STRING); v->as.s.data=xstrndup(c,s,n); v->as.s.len=n; return v;
}
static Env *bind(Ctx *c, Env *env, const char *name, Value *v) {
    Env *e=xcalloc(c,1,sizeof(*e)); e->name=name; e->value=v; e->next=env;
    return e;
}
static Value *lookup(Ctx *c, Env *env, const char *name, Span sp) {
    for (; env; env=env->next) if (!strcmp(env->name,name)) return env->value;
    fail(c,sp,"unbound variable '%s'",name); return NULL;
}
static const Ctor *find_ctor(Ctx *c, const char *name) {
    for (const Ctor *k=c->ctors;k;k=k->next) if (!strcmp(k->name,name)) return k;
    return NULL;
}

static Value *eval(Ctx *c, Env *env, const Expr *e);
static Value *primitive(Ctx *c, const char *name, Value **args, size_t n, Span sp);

static bool truth(Ctx *c, Value *v, Span sp) {
    if (v->kind != V_BOOL) fail(c,sp,"condition is not bool");
    return v->as.b;
}

static Value *make_primitive(Ctx *c, const char *name) {
    Value *v=value(c,V_PRIMITIVE); v->as.prim=name; return v;
}
static Value *make_closure(Ctx *c, const Decl *d, const Expr *e, Env *env) {
    Value *v=value(c,V_CLOSURE); v->as.closure.decl=d; v->as.closure.expr=e; v->as.closure.env=env; return v;
}

static Value *apply(Ctx *c, Value *fn, Value **args, size_t n, Span sp) {
    if (fn->kind == V_PRIMITIVE) return primitive(c,fn->as.prim,args,n,sp);
    if (fn->kind != V_CLOSURE) fail(c,sp,"attempt to call a non-function");
    const Decl *d=fn->as.closure.decl;
    const Expr *e=fn->as.closure.expr;
    Param *params=d?d->params:(Param *)e->as.fn.params;
    size_t count=d?d->param_count:e->as.fn.count;
    if (n != count) fail(c,sp,"expected %zu arguments, got %zu",count,n);
    Env *local=fn->as.closure.env;
    /* Bind right-to-left so the first parameter shadows later duplicates. */
    for (size_t i=count;i>0;--i) {
        const char *name=params[i-1].name;
        if (name) local=bind(c,local,name,args[i-1]);
    }
    return eval(c,local,d?d->body:e->as.fn.body);
}

static Value *eval(Ctx *c, Env *env, const Expr *e) {
    if (!e) fail(c,(Span){0},"missing expression");
    switch (e->kind) {
    case EX_INT: return vint(c,e->as.integer);
    case EX_BOOL: return vbool(c,e->as.boolean);
    case EX_UNIT: return vunit(c);
    case EX_STRING: return vstr(c,e->as.string.data,e->as.string.length);
    case EX_VAR: {
        const Ctor *k=find_ctor(c,e->as.name);
        if (k) {
            if (k->arity) fail(c,e->span,"constructor '%s' needs %zu argument(s)",k->name,k->arity);
            Value *v=value(c,V_CONSTRUCTOR); v->as.con.ctor=k; v->as.con.args=NULL; v->as.con.count=0; return v;
        }
        return lookup(c,env,e->as.name,e->span);
    }
    case EX_UNARY: {
        Value *v=eval(c,env,e->as.unary.operand);
        if (e->as.unary.op==TOK_MINUS) {
            if (v->kind!=V_INT) fail(c,e->span,"unary - expects int");
            if (v->as.i==INT64_MIN) fail(c,e->span,"integer overflow");
            return vint(c,-v->as.i);
        }
        if (v->kind!=V_BOOL) fail(c,e->span,"! expects bool");
        return vbool(c,!v->as.b);
    }
    case EX_BINARY: {
        Value *l=eval(c,env,e->as.binary.left);
        if (e->as.binary.op==TOK_AND || e->as.binary.op==TOK_OR) {
            bool lb=truth(c,l,e->span);
            if (e->as.binary.op==TOK_AND && !lb) return vbool(c,false);
            if (e->as.binary.op==TOK_OR && lb) return vbool(c,true);
            return vbool(c,truth(c,eval(c,env,e->as.binary.right),e->span));
        }
        Value *r=eval(c,env,e->as.binary.right);
        if (e->as.binary.op==TOK_EQEQ || e->as.binary.op==TOK_NE) {
            bool eq;
            if (l->kind!=r->kind) eq=false;
            else switch(l->kind) {
                case V_INT: eq=l->as.i==r->as.i; break;
                case V_BOOL: eq=l->as.b==r->as.b; break;
                case V_UNIT: eq=true; break;
                default: eq=l==r; break;
            }
            return vbool(c,e->as.binary.op==TOK_EQEQ?eq:!eq);
        }
        if (l->kind!=V_INT || r->kind!=V_INT) fail(c,e->span,"arithmetic/comparison expects ints");
        int64_t a=l->as.i,b=r->as.i;
        switch(e->as.binary.op) {
        case TOK_PLUS: { int64_t z; if(__builtin_add_overflow(a,b,&z)) fail(c,e->span,"integer overflow"); return vint(c,z); }
        case TOK_MINUS: { int64_t z; if(__builtin_sub_overflow(a,b,&z)) fail(c,e->span,"integer overflow"); return vint(c,z); }
        case TOK_STAR: { int64_t z; if(__builtin_mul_overflow(a,b,&z)) fail(c,e->span,"integer overflow"); return vint(c,z); }
        case TOK_SLASH: if(!b) fail(c,e->span,"division by zero"); if(a==INT64_MIN&&b==-1) fail(c,e->span,"integer overflow"); return vint(c,a/b);
        case TOK_PERCENT: if(!b) fail(c,e->span,"division by zero"); if(a==INT64_MIN&&b==-1) fail(c,e->span,"integer overflow"); return vint(c,a%b);
        case TOK_LT:return vbool(c,a<b); case TOK_LE:return vbool(c,a<=b);
        case TOK_GT:return vbool(c,a>b); case TOK_GE:return vbool(c,a>=b);
        default: fail(c,e->span,"unsupported binary operator");
        }
        break;
    }
    case EX_LET: {
        Value *v=eval(c,env,e->as.let.value);
        return eval(c,bind(c,env,e->as.let.name,v),e->as.let.body);
    }
    case EX_BLOCK: {
        Value *v=vunit(c);
        for (size_t i=0;i<e->as.list.count;++i) v=eval(c,env,e->as.list.items[i]);
        return v;
    }
    case EX_IF:
        return eval(c,env,truth(c,eval(c,env,e->as.conditional.condition),e->span)
                        ? e->as.conditional.then_branch : e->as.conditional.else_branch);
    case EX_FN: return make_closure(c,NULL,e,env);
    case EX_CALL: {
        /* A constructor is not a first-class function in this tutorial, but
         * constructor application has the same surface form as a call. */
        if (e->as.call.callee->kind == EX_VAR) {
            const Ctor *k=find_ctor(c,e->as.call.callee->as.name);
            if (k) {
                if (e->as.call.count != k->arity)
                    fail(c,e->span,"constructor '%s' expects %zu argument(s), got %zu",
                         k->name,k->arity,e->as.call.count);
                Value *v=value(c,V_CONSTRUCTOR); v->as.con.ctor=k;
                v->as.con.count=k->arity;
                v->as.con.args=xcalloc(c,k->arity,sizeof(Value*));
                for (size_t i=0;i<k->arity;++i) v->as.con.args[i]=eval(c,env,e->as.call.args[i]);
                return v;
            }
        }
        Value *fn=eval(c,env,e->as.call.callee);
        Value **args=xcalloc(c,e->as.call.count,sizeof(*args));
        for (size_t i=0;i<e->as.call.count;++i) args[i]=eval(c,env,e->as.call.args[i]);
        return apply(c,fn,args,e->as.call.count,e->span);
    }
    case EX_TUPLE: {
        Value *v=value(c,V_TUPLE);
        v->as.tuple.count=e->as.list.count;
        v->as.tuple.items=xcalloc(c,v->as.tuple.count,sizeof(Value*));
        for (size_t i=0;i<v->as.tuple.count;++i) v->as.tuple.items[i]=eval(c,env,e->as.list.items[i]);
        return v;
    }
    case EX_MATCH: {
        Value *subject=eval(c,env,e->as.match.subject);
        if (subject->kind!=V_CONSTRUCTOR) fail(c,e->span,"match subject is not a constructor value");
        for (size_t i=0;i<e->as.match.count;++i) {
            const MatchArm *arm=&e->as.match.arms[i];
            if (strcmp(arm->constructor,subject->as.con.ctor->name)) continue;
            if (arm->count != subject->as.con.count)
                fail(c,arm->span,"pattern '%s' binds %zu values, constructor has %zu",
                     arm->constructor,arm->count,subject->as.con.count);
            Env *local=env;
            for (size_t j=arm->count;j>0;--j) local=bind(c,local,arm->bindings[j-1],subject->as.con.args[j-1]);
            return eval(c,local,arm->body);
        }
        fail(c,e->span,"non-exhaustive match for constructor '%s'",subject->as.con.ctor->name);
        break;
    }
    case EX_WHILE: {
        while (truth(c,eval(c,env,e->as.loop.condition),e->span)) (void)eval(c,env,e->as.loop.body);
        return vunit(c);
    }
    }
    fail(c,e->span,"unsupported expression");
    return NULL;
}

static Value *primitive(Ctx *c, const char *name, Value **args, size_t n, Span sp) {
    if (!strcmp(name,"print_int")) {
        if(n!=1||args[0]->kind!=V_INT) fail(c,sp,"print_int expects one int");
        fprintf(c->out,"%" PRId64 "\n",args[0]->as.i); return vunit(c);
    }
    if (!strcmp(name,"print_string")) {
        if(n!=1||args[0]->kind!=V_STRING) fail(c,sp,"print_string expects one string");
        fwrite(args[0]->as.s.data,1,args[0]->as.s.len,c->out); fputc('\n',c->out); return vunit(c);
    }
    if (!strcmp(name,"putchar")) {
        if(n!=1||args[0]->kind!=V_INT) fail(c,sp,"putchar expects one int");
        return vint(c,(unsigned char)fputc((int)args[0]->as.i,c->out));
    }
    if (!strcmp(name,"read_byte")) {
        if(n!=0) fail(c,sp,"read_byte expects no arguments");
        return vint(c,fgetc(stdin));
    }
    if (!strcmp(name,"alloc")) {
        if(n!=1||args[0]->kind!=V_INT||args[0]->as.i<=0) fail(c,sp,"alloc expects a positive byte count");
        Value *v=value(c,V_PTR); v->as.ptr=xcalloc(c,1,(size_t)args[0]->as.i); return v;
    }
    if (!strcmp(name,"load")) {
        if(n!=1||args[0]->kind!=V_PTR) fail(c,sp,"load expects a pointer");
        int64_t z; memcpy(&z,args[0]->as.ptr,sizeof z); return vint(c,z);
    }
    if (!strcmp(name,"store")) {
        if(n!=2||args[0]->kind!=V_PTR||args[1]->kind!=V_INT) fail(c,sp,"store expects (ptr, int)");
        int64_t z=args[1]->as.i; memcpy(args[0]->as.ptr,&z,sizeof z); return vunit(c);
    }
    if (!strcmp(name,"free")) {
        if(n!=1||args[0]->kind!=V_PTR) fail(c,sp,"free expects a pointer");
        free(args[0]->as.ptr); args[0]->as.ptr=NULL; return vunit(c);
    }
    fail(c,sp,"unknown primitive '%s'",name); return NULL;
}

static void install_ctor(Ctx *c, const Decl *d) {
    for (size_t i=0;i<d->variant_count;++i) {
        const Variant *v=&d->variants[i];
        Ctor *k=xcalloc(c,1,sizeof(*k)); k->name=v->name; k->type_name=d->name;
        k->arity=v->count; k->tag=(int)i; k->next=c->ctors; c->ctors=k;
    }
}

int interp_program(const Program *program, FILE *out, char *err, size_t errcap,
                   int *exit_status) {
    Ctx c; memset(&c,0,sizeof c); c.out=out; c.err=err; c.errcap=errcap;
    if (errcap) err[0]=0;
    if (exit_status) *exit_status=0;
    if (setjmp(c.fail)) return 0;
    for (const Decl *d=program->decls;d;d=d->next) if (d->kind==DECL_TYPE) install_ctor(&c,d);
    const char *names[]={"print_int","print_string","putchar","read_byte","alloc","load","store","free"};
    for (size_t i=0;i<sizeof(names)/sizeof(names[0]);++i)
        c.globals=bind(&c,c.globals,names[i],make_primitive(&c,names[i]));
    /* Publish user functions after primitives so an explicit binding wins.
     * The environment is populated before closure capture is finalised, which
     * makes mutually recursive top-level definitions visible to one another. */
    for (const Decl *d=program->decls;d;d=d->next) if (d->kind==DECL_FN) {
        Value *v=make_closure(&c,d,NULL,NULL);
        c.globals=bind(&c,c.globals,d->name,v);
    }
    for (Env *e=c.globals;e;e=e->next)
        if (e->value && e->value->kind==V_CLOSURE && e->value->as.closure.decl)
            e->value->as.closure.env=c.globals;
    Value *mainv=lookup(&c,c.globals,"main",(Span){0});
    if (!mainv) fail(&c,(Span){0},"no main function");
    Value *result=apply(&c,mainv,NULL,0,(Span){0});
    if (exit_status && result->kind==V_INT) *exit_status=(int)result->as.i;
    if (result->kind!=V_INT && result->kind!=V_UNIT)
        fail(&c,(Span){0},"main must return int or unit");
    return 1;
}
