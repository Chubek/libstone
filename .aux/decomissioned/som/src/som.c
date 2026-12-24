#ifdef SOM_JIT
#include "som_jit.h"
#endif
#include "som_sdk.h"
#include "ir_internal.h"
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <utf8proc.h>

#define ARGS 32
#define SAME(a,b) (strcmp((a),(b))==0)
typedef som_value Obj;
typedef struct Node Node;
typedef struct Env Env;
typedef struct Method Method;
typedef struct Slot Slot;
enum HeapKind { HEAP_BYTES, HEAP_OBJECT, HEAP_SLOT, HEAP_NODE, HEAP_ENV, HEAP_METHOD };
typedef union Heap Heap;
union Heap {
    max_align_t align;
    struct {
        Heap *next, *pending;
        size_t size;
        enum HeapKind kind;
        unsigned marked:1, published:1;
    } cell;
};
struct Slot { const char *name; Obj value; Slot *next; };
struct Method {
#ifdef SOM_JIT
    size_t calls,cost; int tried; som_jit_code *native; Method *linked;
#endif
    const char *name;
    int side, primitive, builtin;
    size_t count;
    Node *body;
    som_primitive fn;
    void *ctx;
    const SomIRCode *ir;
    size_t ir_function;
    Obj reflection, holder;
    Method *next;
};
typedef struct BigInt BigInt;
struct som_object {
    som_vm *vm;
    som_kind kind;
    Obj cls;
    Slot *fields;
    size_t byte_length;
    int64_t identity;
    unsigned wide_integer:1;
    unsigned ir_class:1;
    union {
        int64_t i;
        const BigInt *big;
        double d;
        const char *str;
        struct { size_t n, capacity; Obj *items; } array;
        struct { Env *outer; Node *node; } block;
        Method *invokable;
        struct { size_t count; Obj pairs; } hash;
        struct {
            const char *name;
            Obj parent, instance_class;
            Slot *layout;
            Method *methods, *builtins;
        } type;
    } u;
};
struct Env {
    Env *outer, *home;
    Obj self, owner;
    Slot *locals;
    size_t epoch;
    int live;
};
typedef struct ClassLoad {
    struct ClassLoad *next;
    const char *name;
    char *source;
    size_t capacity;
    char path[];
} ClassLoad;
typedef struct CallFrame CallFrame;
struct CallFrame {
    CallFrame *previous;
    Obj receiver, start;
    Method *method;
    const char *selector;
    size_t line, count;
    Obj args[ARGS];
    const Obj *wide_args;
};
typedef struct Activation Activation;
struct Activation { Activation *previous; Env *env; Node *body; };
typedef struct ValueRoots ValueRoots;
struct ValueRoots { ValueRoots *previous; const Obj *items; size_t count; };
struct som_vm {
#ifdef SOM_JIT
    size_t threshold; Method *compiled; som_jit_stats stats;
#endif
    som_config conf;
    Heap *heap;
    size_t used, allocations, collections, fuel, depth, epoch, line;
    double collection_ms;
    int64_t next_identity;
    Slot *globals, *symbols;
    const char **classpath;
    size_t classpath_count, source_bytes;
    ClassLoad *loading;
    Obj types[SOM_INSTANCE+1], nil, yes, no, system, root;
    Obj block_classes[3];
    Obj metaclass, method_class, primitive_class;
    Activation *activation;
    Env *returning;
    Obj result;
    char error[256];
    jmp_buf trap;
    int busy, in_callback, bigints;
    int exited, exit_status, clock_started;
    struct timespec started;
    int64_t last_ticks;
    uint32_t random_state;
    CallFrame *calls;
    ValueRoots *roots;
    SomIRFrame *ir_frame;
    Obj ir_hash_class;
};

static void message(som_vm *v,const char *fmt,...) {
    va_list ap;
    va_start(ap,fmt);
    vsnprintf(v->error,sizeof v->error,fmt,ap);
    va_end(ap);
}
static _Noreturn void stop(som_vm *v,const char *fmt,...) {
    char text[192];
    va_list ap;
    va_start(ap,fmt);
    vsnprintf(text,sizeof text,fmt,ap);
    va_end(ap);
    snprintf(v->error,sizeof v->error,"line %zu: %s",v->line,text);
    longjmp(v->trap,1);
}
static void tick(som_vm *v) {
    if(!v->fuel) stop(v,"instruction budget exhausted");
    v->fuel--;
}
static void enter(som_vm *v) {
    tick(v);
    if(++v->depth>v->conf.depth) stop(v,"nesting limit exceeded");
}
static void *reserve(som_vm *v,size_t n,enum HeapKind kind) {
    size_t left=v->conf.heap_bytes-v->used;
    if(left<sizeof(Heap)||n>left-sizeof(Heap)) return NULL;
    Heap *h=calloc(1,sizeof *h+n);
    if(!h) return NULL;
    h->cell.next=v->heap;
    h->cell.size=n;
    h->cell.kind=kind;
    v->heap=h;
    v->used+=sizeof *h+n;
    v->allocations++;
    return h+1;
}
static void release(som_vm *v,Heap **link) {
    Heap *h=*link;
    *link=h->cell.next;
    v->used-=sizeof *h+h->cell.size;
    v->allocations--;
    free(h);
}
static void *alloc_cell(som_vm *v,size_t n,enum HeapKind kind) {
    void *p=reserve(v,n,kind);
    if(!p) stop(v,"heap budget exhausted");
    return p;
}
static void *alloc_vm(som_vm *v,size_t n) {
    return alloc_cell(v,n,HEAP_BYTES);
}
static Obj publish(Obj x) {
    /* A public value handle is valid until som_destroy. Internal calls reuse
     * the same API helpers without publishing temporary guest values. */
    if(x&&(!x->vm->busy||x->vm->in_callback)) {
        Heap *h=(Heap *)x-1;
        h->cell.published=1;
    }
    return x;
}
static char *copy(som_vm *v,const char *s,size_t n) {
    char *r=alloc_vm(v,n+1);
    memcpy(r,s,n);
    r[n]=0;
    return r;
}
static Obj make(som_vm *v,som_kind kind) {
    Obj x=alloc_cell(v,sizeof *x,HEAP_OBJECT);
    x->vm=v; x->kind=kind; x->cls=v->types[kind];
    return x;
}
#include "bigint.h"

int som_enable_bigints(som_vm *v) {
    if(!v||v->busy) return 0;
    v->bigints=1;
    return 1;
}
static Slot *find(Slot *s,const char *name) {
    while(s&&!SAME(s->name,name)) s=s->next;
    return s;
}
static void bind(som_vm *v,Slot **head,const char *name,Obj x) {
    Slot *s=alloc_cell(v,sizeof *s,HEAP_SLOT);
    s->name=name; s->value=x; s->next=*head; *head=s;
}
static Obj raw_class(som_vm *v,const char *name,Obj parent) {
    Obj k=make(v,SOM_CLASS);
    k->u.type.name=name; k->u.type.parent=parent;
    return k;
}
static void attach_metaclass(som_vm *v,Obj k) {
    const char *name=k->u.type.name;
    size_t len=strlen(name);
    char *meta_name=alloc_vm(v,len+sizeof " class");
    memcpy(meta_name,name,len);
    memcpy(meta_name+len," class",sizeof " class");
    Obj parent=k->u.type.parent;
    /* A root metaclass inherits the instance protocol of Class. */
    Obj meta=raw_class(v,meta_name,parent?parent->cls:v->types[SOM_CLASS]);
    meta->cls=v->metaclass;
    meta->u.type.instance_class=k;
    k->cls=meta;
}
static Obj klass(som_vm *v,const char *name,Obj parent) {
    Obj k=raw_class(v,name,parent);
    attach_metaclass(v,k);
    return k;
}
static int inherits(Obj k,Obj parent) {
    for(;k;k=k->u.type.parent)
        if(k==parent) return 1;
    return 0;
}
static void init_fields(som_vm *v,Obj x) {
    for(Obj k=x->cls;k;k=k->u.type.parent) {
        Slot *first=NULL,**tail=&first;
        for(Slot *s=k->u.type.layout;s;s=s->next) {
            bind(v,tail,s->name,v->nil);
            tail=&(*tail)->next;
        }
        *tail=x->fields;
        x->fields=first;
    }
}
static Obj instance(som_vm *v,Obj k) {
    Obj x=make(v,SOM_INSTANCE);
    x->cls=k;
    init_fields(v,x);
    return x;
}
static int output(void *ctx,const char *s,size_t n) {
    (void)ctx;
    return fwrite(s,1,n,stdout)==n;
}
static void bootstrap_protocol(som_vm *);
uint32_t som_abi_version(void) { return SOM_ABI_VERSION; }
som_config som_defaults(void) {
    som_config c={SOM_ABI_VERSION,64u*1024*1024,2000000,256,output,NULL};
    return c;
}
void som_destroy(som_vm *v) {
    if(!v || v->busy) return;
#ifdef SOM_JIT
    for(Method *m=v->compiled;m;m=m->linked)som_jit_free(m->native);
#endif
    while(v->heap) release(v,&v->heap);
    free(v->classpath);
    free(v);
}
static int bootstrap(som_vm *v) {
    if(setjmp(v->trap)) return 0;
    const char *names[]={"","Nil","Boolean","Integer","Double","String","Symbol","Array","Block","Class","Object"};
    Obj object=raw_class(v,"Object",NULL);
    v->types[SOM_INSTANCE]=object;
    Obj class_class=raw_class(v,"Class",object);
    v->types[SOM_CLASS]=class_class;
    v->metaclass=raw_class(v,"Metaclass",class_class);
    attach_metaclass(v,object);
    attach_metaclass(v,class_class);
    attach_metaclass(v,v->metaclass);
    bind(v,&v->globals,"Metaclass",v->metaclass);
    for(int i=1;i<SOM_CLASS;i++) {
        Obj parent=i==SOM_SYMBOL?v->types[SOM_STRING]:object;
        v->types[i]=klass(v,names[i],parent);
    }
    for(int i=1;i<=SOM_INSTANCE;i++)
        bind(v,&v->globals,names[i],v->types[i]);
    static const char *const block_names[]={"Block1","Block2","Block3"};
    for(size_t i=0;i<sizeof block_names/sizeof *block_names;i++) {
        v->block_classes[i]=klass(v,block_names[i],v->types[SOM_BLOCK]);
        bind(v,&v->globals,block_names[i],v->block_classes[i]);
    }
    v->method_class=klass(v,"Method",object);
    v->primitive_class=klass(v,"Primitive",object);
    bind(v,&v->globals,"Method",v->method_class);
    bind(v,&v->globals,"Primitive",v->primitive_class);
    Obj true_class=klass(v,"True",v->types[SOM_BOOLEAN]);
    Obj false_class=klass(v,"False",v->types[SOM_BOOLEAN]);
    bind(v,&v->globals,"True",true_class);
    bind(v,&v->globals,"False",false_class);
    v->nil=make(v,SOM_NIL);
    v->yes=make(v,SOM_BOOLEAN); v->yes->u.i=1; v->yes->cls=true_class;
    v->no=make(v,SOM_BOOLEAN); v->no->cls=false_class;
    v->root=instance(v,object);
    Obj sys=klass(v,"System",object);
    v->system=instance(v,sys);
    bind(v,&v->globals,"System",sys);
    bind(v,&v->globals,"system",v->system);
    bind(v,&v->globals,"true",v->yes);
    bind(v,&v->globals,"false",v->no);
    bind(v,&v->globals,"nil",v->nil);
    bootstrap_protocol(v);
    return 1;
}
som_vm *som_create(const som_config *config) {
    som_config c=config?*config:som_defaults();
    if(c.version!=SOM_ABI_VERSION||!c.depth||c.depth>512||!c.steps||!c.write) return NULL;
    som_vm *v=calloc(1,sizeof *v);
    if(v) {
        v->conf=c;
        if(!bootstrap(v)) { som_destroy(v); return NULL; }
        v->clock_started=timespec_get(&v->started,TIME_UTC)==TIME_UTC;
    }
    return v;
}
const char *som_error(const som_vm *v) { return v?v->error:"invalid VM"; }
int som_exit_status(const som_vm *v,int *status) {
    if(!v||!v->exited) return 0;
    if(status) *status=v->exit_status;
    return 1;
}
size_t som_used(const som_vm *v) { return v?v->used:0; }
som_kind som_type(Obj x) { return x?x->kind:SOM_INVALID; }
Obj som_nil(som_vm *v) { return v?v->nil:NULL; }
Obj som_bool(som_vm *v,int b) { return v?(b?v->yes:v->no):NULL; }
Obj som_fail(som_vm *v,const char *s) {
    if(v) {
        if(!s) s="primitive failed";
        size_t n=strlen(s);
        if(n>=sizeof v->error) n=sizeof v->error-1;
        memmove(v->error,s,n);
        v->error[n]=0;
    }
    return NULL;
}
static Obj external(som_vm *v,som_kind k,size_t extra) {
    if(!v) return NULL;
    if(extra>SIZE_MAX-sizeof(struct som_object)) return som_fail(v,"heap budget exhausted");
    Obj x=reserve(v,sizeof *x+extra,HEAP_OBJECT);
    if(!x) return som_fail(v,"heap budget exhausted");
    x->vm=v; x->kind=k; x->cls=v->types[k]; return publish(x);
}
Obj som_int(som_vm *v,int64_t n) { Obj x=external(v,SOM_INTEGER,0); if(x) x->u.i=n; return x; }
Obj som_double(som_vm *v,double n) { Obj x=external(v,SOM_DOUBLE,0); if(x) x->u.d=n; return x; }
Obj som_string(som_vm *v,const char *s) {
    return s?som_string_bytes(v,s,strlen(s)):som_fail(v,"null string");
}
Obj som_string_bytes(som_vm *v,const char *s,size_t n) {
    if(!s) return som_fail(v,"null string");
    if(n==SIZE_MAX) return som_fail(v,"heap budget exhausted");
    Obj x=external(v,SOM_STRING,n+1);
    if(x) {
        char *data=memcpy(x+1,s,n);
        data[n]=0;
        x->u.str=data;
        x->byte_length=n;
    }
    return x;
}
Obj som_symbol(som_vm *v,const char *s) {
    return s?som_symbol_bytes(v,s,strlen(s)):som_fail(v,"null symbol");
}
Obj som_symbol_bytes(som_vm *v,const char *s,size_t n) {
    if(!v||!s) return som_fail(v,"null symbol");
    if(n>=SIZE_MAX-sizeof(Slot)) return som_fail(v,"heap budget exhausted");
    for(Slot *slot=v->symbols;slot;slot=slot->next) {
        Obj symbol=slot->value;
        if(symbol->byte_length==n&&!memcmp(symbol->u.str,s,n)) return symbol;
    }
    Obj x=external(v,SOM_SYMBOL,sizeof(Slot)+n+1);
    if(!x) return NULL;
    Slot *slot=(Slot *)(x+1);
    char *data=memcpy(slot+1,s,n);
    data[n]=0;
    x->u.str=data;
    x->byte_length=n;
    *slot=(Slot){x->u.str,x,v->symbols};
    v->symbols=slot;
    return x;
}
int som_get_int(Obj x,int64_t *n) {
    if(!n||som_type(x)!=SOM_INTEGER||x->wide_integer) return 0;
    *n=x->u.i;
    return 1;
}
int som_get_double(Obj x,double *n) { if(!n||som_type(x)!=SOM_DOUBLE) return 0; *n=x->u.d; return 1; }
const char *som_get_string(Obj x) { return x&&(x->kind==SOM_STRING||x->kind==SOM_SYMBOL)?x->u.str:NULL; }
const char *som_get_string_bytes(Obj x,size_t *length) {
    const char *data=som_get_string(x);
    if(length) *length=data?x->byte_length:0;
    return data;
}
static const char *name_text(som_vm *v,Obj x) {
    const char *name=som_get_string(x);
    if(!name||memchr(name,0,x->byte_length)) stop(v,"expected a text name without NUL bytes");
    return name;
}
Obj som_array(som_vm *v,size_t n) {
    if(!v||n>(SIZE_MAX-sizeof(struct som_object))/sizeof(Obj))
        return som_fail(v,"invalid array length");
    Obj x=external(v,SOM_ARRAY,n*sizeof(Obj));
    if(!x) return NULL;
    Obj *p=(Obj *)(x+1);
    for(size_t i=0;i<n;i++) p[i]=v->nil;
    x->u.array.n=x->u.array.capacity=n; x->u.array.items=p; return x;
}
size_t som_length(Obj x) { return som_type(x)==SOM_ARRAY?x->u.array.n:0; }
Obj som_at(Obj x,size_t i) { return i&&i<=som_length(x)?publish(x->u.array.items[i-1]):NULL; }
int som_put(Obj x,size_t i,Obj y) {
    if(!i||i>som_length(x)||!y||y->vm!=x->vm) return 0;
    x->u.array.items[i-1]=y; return 1;
}
Obj som_global(som_vm *v,const char *name) {
    Slot *s=v&&name?find(v->globals,name):NULL;
    return s?publish(s->value):NULL;
}
const char *som_class_name(Obj x) { return x?x->cls->u.type.name:NULL; }
Obj som_field(Obj x,const char *name) {
    Slot *s=x&&name?find(x->fields,name):NULL;
    return s?publish(s->value):NULL;
}
int som_set_field(Obj x,const char *name,Obj value) {
    Slot *s=x&&name?find(x->fields,name):NULL;
    if(!s||!value||value->vm!=x->vm) return 0;
    s->value=value; return 1;
}

/* Recursive descent parser. A send's arguments form a linked list. */
enum { ID=256, KEY, OP, STR, NUM, ASSIGN, SIDE };
typedef struct { int kind; char *text; size_t line; const char *start; size_t byte_length; } Token;
typedef struct ParseScope ParseScope;
struct ParseScope {
    const ParseScope *outer;
    Slot *vars;
};
typedef struct {
    som_vm *v;
    const char *p;
    size_t line;
    Token t,next;
    const ParseScope *scope;
    Obj holder;
    int side;
} Parser;
enum { LITERAL, VARIABLE, STORE, SEND, RETURN, BODY, BLOCK, ARRAY };
struct Node {
    int op;
    size_t line,count;
    const char *name;
    Obj value;
    Node *next,*left,*args;
    Slot *vars;
};

typedef struct {
    Heap *pending, **index;
    size_t count;
} Trace;

static void mark_cell(Trace *trace,Heap *h) {
    if(h->cell.marked) return;
    h->cell.marked=1;
    h->cell.pending=trace->pending;
    trace->pending=h;
}
static void mark(Trace *trace,const void *base) {
    if(base) mark_cell(trace,(Heap *)base-1);
}
static int heap_order(const void *left,const void *right) {
    uintptr_t a=(uintptr_t)(*(Heap *const *)left+1);
    uintptr_t b=(uintptr_t)(*(Heap *const *)right+1);
    return (a>b)-(a<b);
}
/* Names and text can be static, separately allocated, or inside a value. */
static void mark_text(Trace *trace,const char *text) {
    if(!text) return;
    uintptr_t address=(uintptr_t)text;
    size_t low=0,high=trace->count;
    while(low<high) {
        size_t mid=low+(high-low)/2;
        Heap *h=trace->index[mid];
        uintptr_t base=(uintptr_t)(h+1);
        if(address<base) high=mid;
        else if(address-base>=h->cell.size) low=mid+1;
        else { mark_cell(trace,h); return; }
    }
}
static void mark_values(Trace *trace,const Obj *items,size_t count) {
    for(size_t i=0;i<count;i++) mark(trace,items[i]);
}
static void trace_cell(som_vm *v,Trace *trace,Heap *h) {
    void *base=h+1;
    switch(h->cell.kind) {
    case HEAP_BYTES: break;
    case HEAP_OBJECT: {
        Obj x=base;
        mark(trace,x->cls);
        mark(trace,x->fields);
        switch(x->kind) {
        case SOM_CLASS:
            mark_text(trace,x->u.type.name);
            mark(trace,x->u.type.parent);
            mark(trace,x->u.type.instance_class);
            mark(trace,x->u.type.layout);
            mark(trace,x->u.type.methods);
            mark(trace,x->u.type.builtins);
            break;
        case SOM_BLOCK:
            mark(trace,x->u.block.outer);
            mark(trace,x->u.block.node);
            break;
        case SOM_ARRAY:
            if(x->u.array.items!=(Obj *)(x+1)) mark(trace,x->u.array.items);
            mark_values(trace,x->u.array.items,x->u.array.n);
            break;
        case SOM_STRING: case SOM_SYMBOL: mark_text(trace,x->u.str); break;
        case SOM_INTEGER: if(x->wide_integer) mark(trace,x->u.big); break;
        case SOM_INSTANCE:
            if(x->cls==v->method_class||x->cls==v->primitive_class)
                mark(trace,x->u.invokable);
            if(x->cls==v->ir_hash_class) mark(trace,x->u.hash.pairs);
            break;
        default: break;
        }
        break;
    }
    case HEAP_SLOT: {
        Slot *s=base;
        mark_text(trace,s->name);
        mark(trace,s->value);
        mark(trace,s->next);
        break;
    }
    case HEAP_NODE: {
        Node *n=base;
        mark_text(trace,n->name);
        mark(trace,n->value);
        mark(trace,n->left);
        mark(trace,n->args);
        mark(trace,n->next);
        mark(trace,n->vars);
        break;
    }
    case HEAP_ENV: {
        Env *e=base;
        mark(trace,e->outer);
        mark(trace,e->home);
        mark(trace,e->self);
        mark(trace,e->owner);
        mark(trace,e->locals);
        break;
    }
    case HEAP_METHOD: {
        Method *m=base;
        mark_text(trace,m->name);
        mark(trace,m->body);
        mark(trace,m->reflection);
        mark(trace,m->holder);
        mark(trace,m->next);
        mark(trace,m->ir);
        break;
    }
    }
}
/* Only explicit fullGC sends collect. All execution paths that can reach a
 * guest send must register their live values before the send, never at malloc. */
static int full_gc(som_vm *v) {
    struct timespec start,end;
    int timed=timespec_get(&start,TIME_UTC)==TIME_UTC;
    Trace trace={.count=v->allocations};
    trace.index=malloc(trace.count*sizeof *trace.index);
    if(!trace.index) return 0;
    size_t i=0;
    for(Heap *h=v->heap;h;h=h->cell.next) {
        trace.index[i++]=h;
        if(h->cell.published) mark_cell(&trace,h);
    }
    qsort(trace.index,trace.count,sizeof *trace.index,heap_order);
    mark(&trace,v->globals);
    for(Slot *s=v->symbols;s;s=s->next) mark(&trace,s->value);
    mark_values(&trace,v->types,sizeof v->types/sizeof *v->types);
    mark_values(&trace,v->block_classes,sizeof v->block_classes/sizeof *v->block_classes);
    Obj builtins[]={v->nil,v->yes,v->no,v->system,v->root,
                    v->metaclass,v->method_class,v->primitive_class,v->ir_hash_class};
    mark_values(&trace,builtins,sizeof builtins/sizeof *builtins);
#ifdef SOM_JIT
    for(Method *m=v->compiled;m;m=m->linked) mark(&trace,m);
#endif
    for(Activation *a=v->activation;a;a=a->previous) {
        mark(&trace,a->env);
        mark(&trace,a->body);
    }
    for(CallFrame *f=v->calls;f;f=f->previous) {
        mark(&trace,f->receiver);
        mark(&trace,f->start);
        mark(&trace,f->method);
        mark_text(&trace,f->selector);
        mark_values(&trace,f->wide_args?f->wide_args:f->args,f->count);
    }
    for(ValueRoots *r=v->roots;r;r=r->previous) mark_values(&trace,r->items,r->count);
    for(SomIRFrame *f=v->ir_frame;f;f=f->previous) {
        mark_values(&trace,f->slots,f->live);
        mark(&trace,f->run->owned);
    }
    mark(&trace,v->returning);
    if(v->returning) mark(&trace,v->result);
    while(trace.pending) {
        Heap *h=trace.pending;
        trace.pending=h->cell.pending;
        h->cell.pending=NULL;
        trace_cell(v,&trace,h);
    }
    free(trace.index);
    size_t before=v->used;
    Heap **link=&v->heap;
    while(*link) {
        Heap *h=*link;
        if(!h->cell.marked) release(v,link);
        else { h->cell.marked=0; link=&h->cell.next; }
    }
    v->collections++;
    if(timed&&timespec_get(&end,TIME_UTC)==TIME_UTC) {
        double ms=difftime(end.tv_sec,start.tv_sec)*1e3+(end.tv_nsec-start.tv_nsec)/1e6;
        if(ms>0) v->collection_ms+=ms;
    }
    return v->used<before;
}

static int operator_char(char c) { return c&&strchr("~&|*/\\+=><,@%-",c)!=NULL; }
static Token lex(Parser *p) {
    som_vm *v=p->v;
    const char *s=p->p;
    for(;;) {
        while(isspace((unsigned char)*s)) if(*s++=='\n') p->line++;
        if(*s!='"') break;
        size_t line=p->line;
        s++;
        while(*s&&*s!='"') if(*s++=='\n') p->line++;
        if(!*s) {
            v->line=line;
            stop(v,"unterminated comment");
        }
        s++;
    }
    Token t={.line=p->line,.start=s};
    const char *start=s;
    if(isalpha((unsigned char)*s)||*s=='_') {
        while(isalnum((unsigned char)*s)||*s=='_') s++;
        t.kind=ID;
        if(*s==':'&&s[1]!='=') { t.kind=KEY; s++; }
    } else if(isdigit((unsigned char)*s)) {
        t.kind=NUM;
        while(isdigit((unsigned char)*s)) s++;
        if(*s=='.'&&isdigit((unsigned char)s[1])) {
            s++; while(isdigit((unsigned char)*s)) s++;
        }
    } else if(*s=='\'') {
        t.kind=STR; start=++s;
        while(*s) {
            if(*s=='\''&&s[1]!='\'') break;
            if((*s=='\\'||*s=='\'')&&s[1]) s++;
            if(*s++=='\n') p->line++;
        }
        if(!*s) {
            v->line=t.line;
            stop(v,"unterminated string");
        }
        char *d=t.text=copy(v,start,(size_t)(s-start));
        size_t line=t.line;
        while(start<s) {
            char c=*start++;
            if(c=='\'') start++; /* doubled quote */
            else if(c=='\n') line++;
            else if(c=='\\') {
                c=*start++;
                if(c=='n') c='\n';
                else if(c=='t') c='\t';
                else if(c=='r') c='\r';
                else if(c=='b') c='\b';
                else if(c=='f') c='\f';
                else if(c=='0') c='\0';
                else if(c!='\\'&&c!='\'') {
                    v->line=line;
                    stop(v,"unsupported escape");
                }
            }
            *d++=c;
        }
        *d=0; t.byte_length=(size_t)(d-t.text); p->p=s+1; return t;
    } else if(*s==':'&&s[1]=='=') { t.kind=ASSIGN; s+=2; }
    else if(*s=='-'&&!strncmp(s,"----",4)) {
        t.kind=SIDE; while(*s=='-') s++;
    }
    else if(operator_char(*s)) {
        t.kind=OP; while(operator_char(*s)) s++;
    } else if(*s) t.kind=(unsigned char)*s++;
    t.text=copy(v,start,(size_t)(s-start)); p->p=s; return t;
}
static void advance(Parser *p) {
    p->t=p->next; p->v->line=p->t.line; p->next=lex(p);
}
static int accept(Parser *p,int kind) {
    if(p->t.kind!=kind) return 0;
    advance(p); return 1;
}
static int isop(Parser *p,const char *s) { return p->t.kind==OP&&SAME(p->t.text,s); }
static char *need(Parser *p,int kind,const char *expected) {
    char *s=p->t.text;
    if(!accept(p,kind)) stop(p->v,"expected %s, got '%s'",expected,s);
    return s;
}
static Node *node(Parser *p,int op) {
    Node *n=alloc_cell(p->v,sizeof *n,HEAP_NODE);
    n->op=op; n->line=p->t.line; return n;
}
static void declare(Parser *p,Slot **vars,const char *expected) {
    const char *name=p->t.text;
    if(p->t.kind!=ID) stop(p->v,"expected %s, got '%s'",expected,name);
    if(find(*vars,name)||SAME(name,"self")||SAME(name,"super")) stop(p->v,"invalid declaration '%s'",name);
    Slot **tail=vars;
    while(*tail) tail=&(*tail)->next;
    bind(p->v,tail,name,p->v->nil);
    advance(p);
}
static void locals(Parser *p,Slot **vars) {
    if(!isop(p,"|")) return;
    advance(p);
    while(p->t.kind==ID) declare(p,vars,"variable");
    if(!isop(p,"|")) stop(p->v,"expected closing |");
    advance(p);
}
static Node *expression(Parser *);
static void sequence(Parser *p,Node *b,int end) {
    locals(p,&b->vars);
    ParseScope scope={p->scope,b->vars};
    p->scope=&scope;
    Node **tail=&b->left;
    while(p->t.kind!=end) {
        Node *n;
        if(p->t.kind=='^') {
            n=node(p,RETURN); advance(p); n->left=expression(p);
            accept(p,'.'); *tail=n; break;
        }
        n=expression(p); *tail=n; tail=&n->next;
        if(!accept(p,'.')) break;
    }
    need(p,end,end==']'?"']'":end==')'?"')'":"end of input");
    p->scope=scope.outer;
}
static Obj intern(som_vm *v,const char *s,size_t n) {
    Obj x=som_symbol_bytes(v,s,n);
    if(!x) stop(v,"%s",som_error(v));
    return x;
}
static Obj symbol(som_vm *v,const char *s) { return intern(v,s,strlen(s)); }
static void part(Parser *p,char *buf,size_t *len) {
    size_t n=strlen(p->t.text);
    if(n>255-*len) stop(p->v,"selector too long");
    memcpy(buf+*len,p->t.text,n+1); *len+=n; advance(p);
}
static Node *primary(Parser *p,int literal) {
    som_vm *v=p->v; Node *n=node(p,LITERAL);
    if(!literal&&accept(p,'(')) {
        n=expression(p); need(p,')',"')'");
        /* A parenthesized super is a value, not a super-send receiver. */
        if(n->op==VARIABLE&&SAME(n->name,"super")) n->name="self";
        return n;
    }
    if(!literal&&accept(p,'[')) {
        n->op=BLOCK;
        while(accept(p,':')) {
            if(++n->count>ARGS) stop(v,"too many parameters");
            declare(p,&n->vars,"block parameter");
        }
        if(n->count) {
            if(!isop(p,"|")) stop(v,"expected | after block parameters");
            advance(p);
        }
        sequence(p,n,']');
    } else if(!literal&&p->t.kind==ID) {
        n->op=VARIABLE; n->name=need(p,ID,"name");
    } else if(p->t.kind==STR) {
        n->value=make(v,SOM_STRING);
        n->value->byte_length=p->t.byte_length;
        n->value->u.str=need(p,STR,"string");
    } else if(accept(p,'#')) {
        if(accept(p,'(')) {
            n->op=ARRAY; Node **tail=&n->args;
            enter(v);
            while(!accept(p,')')) {
                Node *item=primary(p,1); *tail=item; tail=&item->next; n->count++;
            }
            v->depth--;
        } else if(p->t.kind==KEY) {
            char buf[256]; size_t len=0;
            do {
                const char *end=p->t.start+strlen(p->t.text);
                int adjacent=p->next.kind==KEY&&end==p->next.start;
                part(p,buf,&len);
                if(!adjacent) break;
            } while(p->t.kind==KEY);
            n->value=symbol(v,buf);
        } else {
            if(p->t.kind!=STR&&p->t.kind!=ID&&p->t.kind!=OP) stop(v,"expected symbol");
            n->value=p->t.kind==STR?intern(v,p->t.text,p->t.byte_length):symbol(v,p->t.text);
            advance(p);
        }
    } else {
        int neg=isop(p,"-"); if(neg) advance(p);
        char *s=need(p,NUM,"literal or expression");
        errno=0;
        if(strchr(s,'.')) {
            double d=strtod(s,NULL);
            if(errno||!isfinite(d)) stop(v,"invalid decimal");
            n->value=make(v,SOM_DOUBLE); n->value->u.d=neg?-d:d;
        } else {
            uintmax_t i=strtoumax(s,NULL,10);
            if(errno||i>(uintmax_t)INT64_MAX+(unsigned)neg) {
                if(!v->bigints) stop(v,"integer out of range");
                n->value=big_parse(v,s,strlen(s),neg);
            } else {
                n->value=make(v,SOM_INTEGER);
                n->value->u.i=i>(uintmax_t)INT64_MAX?INT64_MIN:neg?-(int64_t)i:(int64_t)i;
            }
        }
    }
    return n;
}
static Node *messages(Parser *p,int level) {
    Node *x=primary(p,0);
    while(p->t.kind==ID) {
        Node *m=node(p,SEND); m->left=x; m->name=need(p,ID,"selector"); x=m;
    }
    while(level>=2&&p->t.kind==OP) {
        Node *m=node(p,SEND); m->left=x; m->name=need(p,OP,"operator");
        m->args=messages(p,1); m->count=1; x=m;
    }
    if(level==3&&p->t.kind==KEY) {
        Node *m=node(p,SEND); m->left=x;
        char buf[256]; size_t len=0; Node **tail=&m->args;
        while(p->t.kind==KEY) {
            if(++m->count>ARGS) stop(p->v,"too many arguments");
            part(p,buf,&len);
            *tail=messages(p,2); tail=&(*tail)->next;
        }
        m->name=copy(p->v,buf,len); x=m;
    }
    return x;
}
static int writable(Parser *p,const char *name) {
    for(const ParseScope *scope=p->scope;scope;scope=scope->outer)
        if(find(scope->vars,name)) return 1;
    if(p->side) return find(p->holder->fields,name)!=NULL;
    for(Obj base=p->holder;base;base=base->u.type.parent)
        if(find(base->u.type.layout,name)) return 1;
    return 0;
}
static Node *expression(Parser *p) {
    enter(p->v); Node *x;
    if(p->t.kind==ID&&p->next.kind==ASSIGN) {
        if(p->holder&&!writable(p,p->t.text))
            stop(p->v,"undeclared variable %s",p->t.text);
        x=node(p,STORE); x->name=need(p,ID,"variable"); advance(p);
        x->left=expression(p);
    } else x=messages(p,3);
    p->v->depth--; return x;
}
static Method *method_in(Obj k,int side,const char *name) {
    for(Method *m=k->u.type.methods;m;m=m->next)
        if(m->side==side&&SAME(m->name,name)) return m;
    return NULL;
}

static Obj parse_class(Parser *);

static ClassLoad *begin_load(som_vm *v,size_t path_size) {
    if(path_size>SIZE_MAX-sizeof(ClassLoad)) stop(v,"class path is too long");
    ClassLoad *load=calloc(1,sizeof *load+path_size);
    if(!load) stop(v,"out of memory loading class");
    load->next=v->loading;
    v->loading=load;
    return load;
}

static void end_load(som_vm *v) {
    ClassLoad *load=v->loading;
    v->loading=load->next;
    v->source_bytes-=load->capacity;
    free(load->source);
    free(load);
}

static Obj parse_class_source(som_vm *v,ClassLoad *load,const char *source,const char *expected) {
    size_t caller_line=v->line;
    v->line=1;
    enter(v);
    Parser p={.v=v,.p=source,.line=1};
    p.next=lex(&p); advance(&p);
    if(p.t.kind==ID) {
        if(expected&&!SAME(p.t.text,expected))
            stop(v,"expected class %s, found %s",expected,p.t.text);
        load->name=p.t.text;
    }
    Obj result=parse_class(&p);
    v->depth--;
    v->line=caller_line;
    return result;
}

static const char *read_class_source(som_vm *v,ClassLoad *load,FILE *file) {
    const size_t max_source=4u*1024*1024;
    size_t limit=v->conf.heap_bytes-v->source_bytes;
    if(limit>max_source+1) limit=max_source+1;
    size_t size=0;
    for(;;) {
        if(size==load->capacity) {
            if(size==limit) return "class source exceeds the heap budget";
            size_t capacity=size?size*2:4096;
            if(capacity>limit) capacity=limit;
            char *source=realloc(load->source,capacity);
            if(!source) return "out of memory reading class source";
            load->source=source;
            v->source_bytes+=capacity-load->capacity;
            load->capacity=capacity;
        }
        size_t count=fread(load->source+size,1,load->capacity-size,file);
        if(ferror(file)) return "could not read class source";
        if(memchr(load->source+size,0,count)) return "binary class source";
        size+=count;
        if(size>max_source) return "class source is larger than 4 MiB";
        if(feof(file)) break;
    }
    load->source[size]=0;
    return NULL;
}

static Obj load_from_file(som_vm *v,ClassLoad *load,const char *expected) {
    FILE *file=fopen(load->path,"rb");
    if(!file) {
        int error=errno;
        if(expected&&(error==ENOENT||error==ENOTDIR)) return NULL;
        stop(v,"could not open class source: %s",strerror(error));
    }
    const char *error=read_class_source(v,load,file);
    if(fclose(file)&&!error) error="could not close class source";
    if(error) stop(v,"%s",error);
    return parse_class_source(v,load,load->source,expected);
}

static Obj resolve_class(som_vm *v,const char *name) {
    Obj global=som_global(v,name);
    if(global) return som_type(global)==SOM_CLASS?global:NULL;
    if(!name||(!isalpha((unsigned char)*name)&&*name!='_')) return NULL;
    const char *end=name+1;
    while(isalnum((unsigned char)*end)||*end=='_') end++;
    if(*end) return NULL;
    for(ClassLoad *load=v->loading;load;load=load->next)
        if(load->name&&SAME(load->name,name)) stop(v,"cyclic class loading for %s",name);
    size_t name_length=(size_t)(end-name);
    for(size_t i=0;i<v->classpath_count;i++) {
        tick(v);
        const char *dir=v->classpath[i];
        size_t length=strlen(dir);
        int separator=dir[length-1]!='/';
#ifdef _WIN32
        separator=separator&&dir[length-1]!='\\'&&!(length==2&&dir[1]==':');
#endif
        if(length>SIZE_MAX-name_length-sizeof ".som"-(size_t)separator)
            stop(v,"class path is too long");
        ClassLoad *load=begin_load(v,length+(size_t)separator+name_length+sizeof ".som");
        memcpy(load->path,dir,length);
        if(separator) load->path[length++]='/';
        memcpy(load->path+length,name,name_length);
        memcpy(load->path+length+name_length,".som",sizeof ".som");
        Obj result=load_from_file(v,load,name);
        end_load(v);
        if(result) return result;
    }
    return NULL;
}

static Obj parse_class(Parser *p) {
    som_vm *v=p->v;
    const char *name=need(p,ID,"class name");
    if(som_global(v,name)) stop(v,"duplicate global %s",name);
    if(!isop(p,"=")) stop(v,"expected '='");
    advance(p);
    Obj parent=v->types[SOM_INSTANCE];
    if(p->t.kind==ID) {
        size_t line=p->t.line;
        char *base=need(p,ID,"superclass");
        parent=NULL;
        if(!SAME(base,"nil")) {
            parent=resolve_class(v,base);
            if(!parent) {
                v->line=line;
                stop(v,"unknown superclass %s",base);
            }
        }
    }
    Obj k=klass(v,name,parent);
    p->holder=k;
    need(p,'(',"class body");
    if(parent) {
        Slot **tail=&k->fields;
        for(Slot *field=parent->fields;field;field=field->next) {
            bind(v,tail,field->name,v->nil);
            tail=&(*tail)->next;
        }
    }
    locals(p,&k->u.type.layout);
    for(Slot *field=k->u.type.layout;field;field=field->next)
        for(Obj base=parent;base;base=base->u.type.parent)
            if(find(base->u.type.layout,field->name)) stop(v,"duplicate inherited field %s",field->name);
    while(!accept(p,')')) {
        if(!p->side&&accept(p,SIDE)) { p->side=1; locals(p,&k->fields); continue; }
        Method *m=alloc_cell(v,sizeof *m,HEAP_METHOD);
        m->side=p->side; Node *b=m->body=node(p,BODY);
        if(p->t.kind==KEY) {
            char buf[256]; size_t len=0;
            while(p->t.kind==KEY) {
                if(++m->count>ARGS) stop(v,"too many parameters");
                part(p,buf,&len); declare(p,&b->vars,"parameter");
            }
            m->name=copy(v,buf,len);
        } else if(p->t.kind==OP) {
            m->name=need(p,OP,"operator"); m->count=1;
            declare(p,&b->vars,"parameter");
        } else m->name=need(p,ID,"selector");
        if(method_in(k,p->side,m->name)) stop(v,"duplicate method %s",m->name);
        if(!isop(p,"=")) stop(v,"expected '=' after method");
        advance(p);
        if(p->t.kind==ID&&SAME(p->t.text,"primitive")) { m->primitive=1; advance(p); }
        else { need(p,'(',"method body"); sequence(p,b,')'); }
        m->next=k->u.type.methods; k->u.type.methods=m;
    }
    need(p,0,"end of input");
    bind(v,&v->globals,name,k); return k;
}


/* Activation records are heap objects so closures retain mutable bindings.
 * Non-local return propagates to a live home in this execution epoch. */
static Obj dispatch(som_vm *,Obj,Obj,const char *,size_t,const Obj *);
static Obj start_application(som_vm *,Obj,Obj);
static Obj evaluate(som_vm *,Env *,Node *);
static Obj run_body(som_vm *v,Env *e,Node *b,size_t n,const Obj *args) {
    size_t i=0;
    for(Slot *s=b->vars;s;s=s->next) {
        bind(v,&e->locals,s->name,i<n?args[i]:v->nil); i++;
    }
    Activation frame={v->activation,e,b};
    v->activation=&frame;
    Obj last=v->nil;
    for(Node *x=b->left;x&&!v->returning;x=x->next) last=evaluate(v,e,x);
    v->activation=frame.previous;
    return last;
}
static Slot *lookup(Env *e,const char *name) {
    for(Env *f=e;f;f=f->outer) {
        Slot *s=find(f->locals,name);
        if(s) return s;
    }
    return find(e->self->fields,name);
}
static Obj eval_node(som_vm *v,Env *e,Node *x) {
    switch(x->op) {
    case LITERAL: return x->value;
    case VARIABLE: {
        if(SAME(x->name,"self")||SAME(x->name,"super")) return e->self;
        Slot *s=lookup(e,x->name);
        if(s) return s->value;
        Obj o=som_global(v,x->name);
        if(!o) {
            Obj name=symbol(v,x->name);
            return dispatch(v,e->self,NULL,"unknownGlobal:",1,&name);
        }
        return o;
    }
    case STORE: {
        Slot *s=lookup(e,x->name);
        if(!s) stop(v,"undeclared variable %s",x->name);
        Obj o=evaluate(v,e,x->left);
        if(!v->returning) s->value=o;
        return o;
    }
    case BLOCK: {
        Obj o=make(v,SOM_BLOCK);
        if(x->count<sizeof v->block_classes/sizeof *v->block_classes)
            o->cls=v->block_classes[x->count];
        o->u.block.outer=e;
        o->u.block.node=x;
        return o;
    }
    case ARRAY: {
        Obj a=som_array(v,x->count);
        if(!a) stop(v,"array allocation failed");
        ValueRoots roots={v->roots,&a,1};
        v->roots=&roots;
        size_t i=0;
        for(Node *item=x->args;item&&!v->returning;item=item->next)
            a->u.array.items[i++]=evaluate(v,e,item);
        v->roots=roots.previous;
        return a;
    }
    case RETURN: {
        Obj r=evaluate(v,e,x->left);
        if(!v->returning) {
            v->returning=e->home->live&&e->home->epoch==v->epoch?e->home:e;
            v->result=r;
        }
        return r;
    }
    case SEND: {
        Obj values[ARGS+1];
        values[0]=evaluate(v,e,x->left);
        if(v->returning) return v->nil;
        ValueRoots roots={v->roots,values,1};
        v->roots=&roots;
        for(Node *a=x->args;a;a=a->next) {
            Obj arg=evaluate(v,e,a);
            if(v->returning) { v->roots=roots.previous; return v->nil; }
            values[roots.count++]=arg;
        }
        Obj start=NULL;
        if(x->left->op==VARIABLE&&SAME(x->left->name,"super")) {
            if(!e->owner||!(start=e->owner->u.type.parent)) stop(v,"no superclass");
        }
        v->line=x->line;
        Obj result=dispatch(v,values[0],start,x->name,roots.count-1,values+1);
        v->roots=roots.previous;
        return result;
    }
    default: stop(v,"invalid expression");
    }
}
static Obj evaluate(som_vm *v,Env *e,Node *x) {
    v->line=x->line; enter(v);
    Obj r=eval_node(v,e,x);
    v->depth--; return r;
}
static Obj invoke(som_vm *v,Obj b,size_t n,const Obj *args) {
    if(b->kind!=SOM_BLOCK||b->u.block.node->count!=n) stop(v,"block arity mismatch");
    enter(v);
    Env *e=alloc_cell(v,sizeof *e,HEAP_ENV),*outer=b->u.block.outer;
    e->outer=outer; e->home=outer->home; e->self=outer->self;
    e->owner=outer->owner;
    ValueRoots roots={v->roots,&b,1};
    v->roots=&roots;
    Obj r=run_body(v,e,b->u.block.node,n,args);
    if(v->returning==e) {
        v->returning=NULL;
        Obj sender=v->activation?v->activation->env->self:v->root;
        r=dispatch(v,sender,NULL,"escapedBlock:",1,&b);
    }
    v->roots=roots.previous;
    v->depth--; return r;
}
static Obj force(som_vm *v,Obj x) { return dispatch(v,x,NULL,"value",0,NULL); }
static Obj integer(som_vm *v,int64_t i) { Obj o=make(v,SOM_INTEGER); o->u.i=i; return o; }
static Obj real(som_vm *v,double d) { Obj o=make(v,SOM_DOUBLE); o->u.d=d; return o; }
static Obj text(som_vm *v,const char *s) {
    Obj x=som_string(v,s);
    if(!x) stop(v,"%s",som_error(v));
    return x;
}
static int numeric(Obj o) { return o->kind==SOM_INTEGER||o->kind==SOM_DOUBLE; }
static int64_t number(som_vm *v,Obj o) {
    if(o->kind!=SOM_INTEGER) stop(v,"expected Integer");
    if(o->wide_integer) stop(v,"integer out of range");
    return o->u.i;
}
static const char *display(som_vm *v,Obj x) {
    char buf[64];
    switch(x->kind) {
    case SOM_NIL: return "nil";
    case SOM_BOOLEAN: return x==v->yes?"true":"false";
    case SOM_INTEGER:
        if(x->wide_integer) return big_decimal(v,x->u.big);
        snprintf(buf,sizeof buf,"%" PRId64,x->u.i);
        break;
    case SOM_DOUBLE: snprintf(buf,sizeof buf,"%.17g",x->u.d); break;
    case SOM_STRING: case SOM_SYMBOL: return x->u.str;
    case SOM_CLASS: return x->u.type.name;
    default: return som_class_name(x);
    }
    return copy(v,buf,strlen(buf));
}
static void write_text(som_vm *v,const char *s,size_t n,int diagnostic) {
    v->in_callback=1;
    int ok=diagnostic&&v->conf.write==output
        ? fwrite(s,1,n,stderr)==n : v->conf.write(v->conf.context,s,n);
    v->in_callback=0;
    if(!ok) stop(v,"write failed");
}
static void write_value(som_vm *v,Obj x,int diagnostic) {
    const char *str=display(v,x);
    write_text(v,str,som_get_string(x)?x->byte_length:strlen(str),diagnostic);
}

static Obj read_system_file(som_vm *v,const char *path) {
    const size_t limit=4u*1024*1024;
    FILE *file=fopen(path,"rb");
    if(!file) return v->nil;
    char *buf=malloc(limit+1);
    if(!buf) { fclose(file); stop(v,"file buffer allocation failed"); }
    size_t size=fread(buf,1,limit+1,file);
    int valid=!ferror(file)&&size<=limit;
    fclose(file);
    Obj result=valid?som_string_bytes(v,buf,size):v->nil;
    free(buf);
    if(!result) stop(v,"%s",som_error(v));
    return result;
}

static int64_t system_ticks(som_vm *v) {
    struct timespec now;
    if(timespec_get(&now,TIME_UTC)==TIME_UTC) {
        if(!v->clock_started) {
            v->started=now;
            v->clock_started=1;
        }
        double elapsed=difftime(now.tv_sec,v->started.tv_sec)*1e6+
            (now.tv_nsec-v->started.tv_nsec)/1000.0;
        if(elapsed>=0x1p63) v->last_ticks=INT64_MAX;
        else if(elapsed>(double)v->last_ticks) v->last_ticks=(int64_t)elapsed;
    }
    return v->last_ticks;
}

static Obj system_message(som_vm *v,Obj x,const char *s,size_t n,const Obj *a) {
#define SYS(selector,arity) (n==(arity)&&SAME(s,selector))
    if(SYS("global:",1)||SYS("hasGlobal:",1)||SYS("global:put:",2)) {
        const char *name=name_text(v,a[0]);
        Slot *slot=find(v->globals,name);
        if(n==2) {
            if(slot) slot->value=a[1];
            else bind(v,&v->globals,name,a[1]);
            return x;
        }
        if(SAME(s,"hasGlobal:")) return som_bool(v,slot!=NULL);
        return slot?slot->value:v->nil;
    }
    if(SYS("printString:",1)||SYS("printNewline",0)||
       SYS("errorPrint:",1)||SYS("errorPrintln:",1)||SYS("errorPrintln",0)) {
        int diagnostic=s[0]=='e';
        if(n) write_value(v,a[0],diagnostic);
        if(!n||SYS("errorPrintln:",1)) write_text(v,"\n",1,diagnostic);
        return x;
    }
    if(SYS("loadFile:",1)) {
        return read_system_file(v,name_text(v,a[0]));
    }
    if(SYS("load:",1)||SYS("resolve:",1)) {
        const char *name=name_text(v,a[0]);
        Obj value=SYS("resolve:",1)?som_global(v,name):NULL;
        if(!value) value=resolve_class(v,name);
        if(!value&&SYS("resolve:",1)) stop(v,"class %s not found",name);
        return value?value:v->nil;
    }
    if(SYS("initialize:",1)) {
        Obj args=a[0];
        if(som_type(args)!=SOM_ARRAY) stop(v,"expected an argument array");
        if(!som_length(args)) return v->nil;
        Obj name=som_at(args,1);
        Obj klass=dispatch(v,x,NULL,"resolve:",1,&name);
        return v->returning?v->nil:start_application(v,klass,args);
    }
    if(SYS("exit",0)||SYS("exit:",1)) {
        int64_t status=n?number(v,a[0]):0;
        if(status<INT_MIN||status>INT_MAX) stop(v,"exit status outside the host int range");
        v->exit_status=(int)status;
        v->exited=1;
        v->error[0]=0;
        longjmp(v->trap,1);
    }
    if(SYS("printStackTrace",0)) {
        for(const CallFrame *f=v->calls;f;f=f->previous) {
            char location[64];
            int len=snprintf(location,sizeof location," (line %zu)\n",f->line);
            const char *name=som_class_name(f->receiver);
            write_text(v,name,strlen(name),1);
            write_text(v,">>",2,1);
            write_text(v,f->selector,strlen(f->selector),1);
            write_text(v,location,(size_t)len,1);
        }
        return x;
    }
    if(SYS("time",0)) return integer(v,system_ticks(v)/1000);
    if(SYS("ticks",0)) return integer(v,system_ticks(v));
    if(SYS("totalCompilationTime",0)) return integer(v,0);
    if(SYS("fullGC",0)) return som_bool(v,full_gc(v));
    if(SYS("gcStats",0)) {
        Obj stats=som_array(v,3);
        if(!stats) stop(v,"array allocation failed");
        stats->u.array.items[0]=integer(v,(uintmax_t)v->collections>INT64_MAX?INT64_MAX:(int64_t)v->collections);
        stats->u.array.items[1]=integer(v,v->collection_ms>=0x1p63?INT64_MAX:(int64_t)v->collection_ms);
        stats->u.array.items[2]=integer(v,(uintmax_t)v->used>INT64_MAX?INT64_MAX:(int64_t)v->used);
        return stats;
    }
    return NULL;
#undef SYS
}

static double as_double(Obj x) {
    if(x->kind==SOM_DOUBLE) return x->u.d;
    return x->wide_integer?big_as_double(x):(double)x->u.i;
}
static int64_t double_to_integer(som_vm *v,double d) {
    if(!(d>=-0x1p63&&d<0x1p63)) stop(v,"integer out of range");
    return (int64_t)d;
}
static int multiplication_overflows(int64_t l,int64_t r) {
    return l>0?(r>0?l>INT64_MAX/r:r<INT64_MIN/l):
        l<0&&(r>0?l<INT64_MIN/r:r<0&&l<INT64_MAX/r);
}
static int64_t multiply(som_vm *v,int64_t l,int64_t r) {
    if(multiplication_overflows(l,r)) stop(v,"integer overflow");
    return l*r;
}
/* Compare mixed numbers without rounding the Integer to a Double. */
static double integer_order(int64_t i,double d) {
    if(isnan(d)) return NAN;
    if(d>=0x1p63) return -1;
    if(d< -0x1p63) return 1;
    int64_t whole=(int64_t)d;
    if(i!=whole) return i<whole?-1:1;
    return trunc(d)-d;
}
static double double_order(double l,double r) {
    if(isnan(l)||isnan(r)) return NAN;
    return (l>r)-(l<r);
}
static double wide_order(Obj x,double d) {
    if(isnan(d)) return NAN;
    if(isinf(d)) return d>0?-1:1;
    uint32_t limb[BIG_LIMBS];
    const BigInt *b=x->u.big;
    int order=big_compare((BigView){b->limb,b->size,b->negative},big_double_parts(d,limb));
    return order?order:trunc(d)-d;
}
static double numeric_order(Obj x,Obj y) {
    if(x->kind==SOM_INTEGER&&y->kind==SOM_INTEGER) {
        if(x->wide_integer||y->wide_integer) {
            uint32_t left[2],right[2];
            return big_compare(big_view(x,left),big_view(y,right));
        }
        return (x->u.i>y->u.i)-(x->u.i<y->u.i);
    }
    if(x->kind==SOM_INTEGER)
        return x->wide_integer?wide_order(x,y->u.d):integer_order(x->u.i,y->u.d);
    if(y->kind==SOM_INTEGER)
        return y->wide_integer?-wide_order(y,x->u.d):-integer_order(y->u.i,x->u.d);
    return double_order(x->u.d,y->u.d);
}
static Obj wide_arithmetic(som_vm *v,Obj x,const char *s,Obj y) {
    uint32_t left[2],right[2];
    BigView l=big_view(x,left),r=big_view(y,right);
    if(SAME(s,"-")) {
        if(r.size) r.negative=!r.negative;
        return big_sum(v,l,r);
    }
    if(SAME(s,"+")) return big_sum(v,l,r);
    if(SAME(s,"*")) return big_product(v,l,r);
    if(SAME(s,"/")||SAME(s,"%")||SAME(s,"rem:")) return big_division(v,l,r,s);
    if(SAME(s,"//")) {
        if(!r.size) stop(v,"division by zero");
        return real(v,big_floating_division(l,r));
    }
    if(SAME(s,"&")||SAME(s,"bitXor:")) return big_bitwise(v,l,r,SAME(s,"bitXor:"));
    if(SAME(s,"<<")||SAME(s,">>>")) {
        if(r.negative) stop(v,"invalid shift count");
        if(!r.size) return x;
        size_t shift=r.size>1||r.limb[0]>BIG_BITS?BIG_BITS+1:r.limb[0];
        if(SAME(s,">>>")&&!x->wide_integer)
            return integer(v,shift<64?(int64_t)((uint64_t)x->u.i>>shift):0);
        return big_shift(v,l,shift,SAME(s,">>>"));
    }
    return NULL;
}
static Obj arithmetic(som_vm *v,Obj x,const char *s,Obj y) {
    if(SAME(s,"<")) return som_bool(v,numeric_order(x,y)<0);
    if(SAME(s,">")) return som_bool(v,numeric_order(x,y)>0);
    if(SAME(s,"<=")) return som_bool(v,numeric_order(x,y)<=0);
    if(SAME(s,">=")) return som_bool(v,numeric_order(x,y)>=0);
    if(SAME(s,"=")) return som_bool(v,numeric_order(x,y)==0);
    if(SAME(s,"<>")||SAME(s,"~=")) return som_bool(v,numeric_order(x,y)!=0);
    if(SAME(s,"min:")) return numeric_order(x,y)>0?y:x;
    if(SAME(s,"max:")) return numeric_order(x,y)<0?y:x;
    if(x->kind==SOM_INTEGER&&y->kind==SOM_INTEGER) {
        if(x->wide_integer||y->wide_integer) return wide_arithmetic(v,x,s,y);
        int64_t l=x->u.i,r=y->u.i;
        if(SAME(s,"+")) {
            if(!((r>0&&l>INT64_MAX-r)||(r<0&&l<INT64_MIN-r))) return integer(v,l+r);
            if(v->bigints) return wide_arithmetic(v,x,s,y);
            stop(v,"integer overflow");
        }
        if(SAME(s,"-")) {
            if(!((r<0&&l>INT64_MAX+r)||(r>0&&l<INT64_MIN+r))) return integer(v,l-r);
            if(v->bigints) return wide_arithmetic(v,x,s,y);
            stop(v,"integer overflow");
        }
        if(SAME(s,"*")) {
            if(!multiplication_overflows(l,r)) return integer(v,l*r);
            if(v->bigints) return wide_arithmetic(v,x,s,y);
            stop(v,"integer overflow");
        }
        if(SAME(s,"/")||SAME(s,"%")||SAME(s,"rem:")) {
            if(!r) stop(v,"division by zero");
            if(l==INT64_MIN&&r==-1) {
                if(SAME(s,"/")) {
                    if(v->bigints) return wide_arithmetic(v,x,s,y);
                    stop(v,"integer overflow");
                }
                return integer(v,0);
            }
            if(SAME(s,"/")) return integer(v,l/r);
            int64_t rem=l%r;
            if(SAME(s,"%")&&rem&&((r<0)!=(rem<0))) rem+=r;
            return integer(v,rem);
        }
        if(SAME(s,"&")) return integer(v,l&r);
        if(SAME(s,"bitXor:")) return integer(v,l^r);
        if(SAME(s,"<<")||SAME(s,">>>")) {
            if(v->bigints) return wide_arithmetic(v,x,s,y);
            if(r<0||r>=64) stop(v,"invalid shift count");
            if(!r) return x;
            if(SAME(s,">>>")) return integer(v,(int64_t)((uint64_t)l>>r));
            if(r==63) {
                if(l==0) return x;
                if(l==-1) return integer(v,INT64_MIN);
                stop(v,"integer overflow");
            }
            return integer(v,multiply(v,l,INT64_C(1)<<r));
        }
    }
    double a=as_double(x),b=as_double(y);
    if(SAME(s,"+")) return real(v,a+b);
    if(SAME(s,"-")) return real(v,a-b);
    if(SAME(s,"*")) return real(v,a*b);
    if(SAME(s,"/")||SAME(s,"//")) {
        if(!b) stop(v,"division by zero");
        return real(v,a/b);
    }
    if(SAME(s,"%")||SAME(s,"rem:")) {
        if(!b) stop(v,"division by zero");
        return real(v,fmod(a,b));
    }
    return NULL;
}
static Obj numeric_random(som_vm *v,Obj x) {
    const uint32_t modulus=INT32_MAX;
    v->random_state=v->random_state*UINT32_C(1664525)+UINT32_C(1013904223);
    int64_t factor=(int64_t)(v->random_state>>1);
    int64_t residue;
    if(x->wide_integer) {
        const BigInt *b=x->u.big;
        uint32_t quotient[BIG_LIMBS];
        big_charge(v,b->size);
        residue=big_divide_word(quotient,b->limb,b->size,modulus);
        if(b->negative) residue=-residue;
    } else {
        residue=x->u.i%modulus;
    }
    return integer(v,(residue*factor)%modulus);
}
static Obj numeric_from_string(som_vm *v,Obj x,Obj y) {
    const char *s=som_get_string(y);
    if(!s) stop(v,"expected String");
    int double_class=x==v->types[SOM_DOUBLE];
    if(memchr(s,'\0',y->byte_length)) {
        if(double_class) return real(v,NAN);
        stop(v,"invalid Integer string");
    }
    char *end;
    if(double_class) {
        double d=strtod(s,&end);
        if(end==s) return real(v,NAN);
        while(isspace((unsigned char)*end)) end++;
        return real(v,*end?NAN:d);
    }
    errno=0;
    intmax_t i=strtoimax(s,&end,10);
    if(end==s) stop(v,"invalid Integer string");
    const char *end_digits=end;
    while(isspace((unsigned char)*end)) end++;
    if(*end) stop(v,"invalid Integer string");
    if(errno==ERANGE||i<INT64_MIN||i>INT64_MAX) {
        if(!v->bigints) stop(v,"integer out of range");
        while(isspace((unsigned char)*s)) s++;
        int negative=*s=='-';
        if(*s=='+'||*s=='-') s++;
        return big_parse(v,s,(size_t)(end_digits-s),negative);
    }
    return integer(v,(int64_t)i);
}
static Obj numeric_as_integer(som_vm *v,double d) {
    if(v->bigints&&isfinite(d)&&(d< -0x1p63||d>=0x1p63)) {
        uint32_t limb[BIG_LIMBS];
        BigView b=big_double_parts(d,limb);
        return big_finish(v,b.limb,b.size,b.negative);
    }
    return integer(v,double_to_integer(v,d));
}
static Obj numeric_sqrt(som_vm *v,Obj x) {
    double d=sqrt(as_double(x));
    if(x->kind==SOM_INTEGER&&!x->wide_integer&&x->u.i>=0) {
        uint64_t root=(uint64_t)d;
        if(root*root==(uint64_t)x->u.i) return integer(v,(int64_t)root);
        /* Rounding the operand to Double can put an exact root just below its integer. */
        root++;
        if(root*root==(uint64_t)x->u.i) return integer(v,(int64_t)root);
    }
    return real(v,d);
}
static Obj numeric_power(som_vm *v,Obj x,Obj exponent) {
    int64_t count=exponent->kind==SOM_INTEGER?number(v,exponent):double_to_integer(v,exponent->u.d);
    if(x->kind==SOM_INTEGER) {
        if(v->bigints) {
            Obj product=integer(v,1);
            while(count>0) {
                tick(v);
                if(count&1) product=arithmetic(v,product,"*",x);
                count/=2;
                if(count) x=arithmetic(v,x,"*",x);
            }
            return product;
        }
        int64_t product=1;
        for(int64_t i=0;i<count;i++) {
            tick(v);
            product=multiply(v,product,x->u.i);
        }
        return integer(v,product);
    }
    double product=1.0;
    for(int64_t i=0;i<count;i++) {
        tick(v);
        product*=x->u.d;
    }
    return real(v,product);
}
static Obj integer_range(som_vm *v,int64_t first,int64_t last) {
    uint64_t span=first<=last?(uint64_t)last-(uint64_t)first:0;
    if(span>=SIZE_MAX) stop(v,"array allocation failed");
    size_t length=first<=last?(size_t)span+1:0;
    Obj range=som_array(v,length);
    if(!range) stop(v,"array allocation failed");
    for(size_t i=0;i<length;i++) {
        tick(v);
        range->u.array.items[i]=integer(v,first);
        if(first!=last) first++;
    }
    return range;
}
static Obj numeric_iteration(som_vm *v,Obj x,Obj limit,int64_t step,int down,Obj block) {
    if(step<=0) stop(v,"iteration step must be positive");
    if(x->kind==SOM_INTEGER) {
        int64_t last=number(v,limit);
        for(int64_t i=number(v,x);!v->returning&&(down?i>=last:i<=last);) {
            Obj item=integer(v,i);
            invoke(v,block,1,&item);
            uint64_t distance=down?(uint64_t)i-(uint64_t)last:(uint64_t)last-(uint64_t)i;
            if((uint64_t)step>distance) break;
            if(down) i-=step;
            else i+=step;
        }
    } else {
        for(double i=x->u.d;!v->returning;) {
            double order=limit->kind==SOM_DOUBLE?double_order(i,limit->u.d):
                limit->wide_integer?-wide_order(limit,i):-integer_order(limit->u.i,i);
            if(!(down?order>=0:order<=0)) break;
            Obj item=real(v,i);
            invoke(v,block,1,&item);
            if(order==0||v->returning) break;
            double next=i+(down?-1.0:1.0);
            if(next==i) stop(v,"iteration does not advance");
            i=next;
        }
    }
    return x;
}
static Method *local_method(Obj holder,const char *selector) {
    /* Keep class-side declarations with their source class and use their
       metaclass as the lexical holder for lookup and reflection. */
    Obj owner=holder->u.type.instance_class;
    return method_in(owner?owner:holder,owner!=NULL,selector);
}
static Method *find_method(Obj *holder,const char *selector) {
    for(;*holder;*holder=(*holder)->u.type.parent) {
        Method *m=local_method(*holder,selector);
        if(m) return m;
    }
    return NULL;
}
static Obj start_application(som_vm *v,Obj klass,Obj args) {
    if(som_type(klass)!=SOM_CLASS||klass->vm!=v||som_type(args)!=SOM_ARRAY||args->vm!=v)
        stop(v,"run requires a class and argument array from this VM");
    ValueRoots roots={v->roots,&args,1};
    v->roots=&roots;
    Obj app=dispatch(v,klass,NULL,"new",0,NULL);
    v->roots=roots.previous;
    if(v->returning) return v->nil;
    Obj holder=app->cls;
    if(find_method(&holder,"run:")) return dispatch(v,app,NULL,"run:",1,&args);
    return dispatch(v,app,NULL,"run",0,NULL);
}
static Method *find_builtin(Obj holder,const char *selector) {
    for(;holder;holder=holder->u.type.parent)
        for(Method *m=holder->u.type.builtins;m;m=m->next)
            if(SAME(m->name,selector)) return m;
    return NULL;
}
static Obj array_or_stop(som_vm *v,size_t n) {
    Obj a=som_array(v,n);
    if(!a) stop(v,"array allocation failed");
    return a;
}
static Obj new_array_instance(som_vm *v,Obj k,size_t n) {
    Obj a=array_or_stop(v,n);
    a->cls=k;
    init_fields(v,a);
    return a;
}
static Obj allocate_instance(som_vm *v,Obj k) {
    if(inherits(k,v->types[SOM_ARRAY])) return new_array_instance(v,k,0);
    if(k==v->types[SOM_STRING]) return text(v,"");
    if(k->u.type.instance_class||inherits(k,v->types[SOM_CLASS])||inherits(k,v->system->cls)||
       inherits(k,v->method_class)||inherits(k,v->primitive_class))
        stop(v,"%s cannot be allocated with new",k->u.type.name);
    for(int i=SOM_NIL;i<SOM_CLASS;i++)
        if(inherits(k,v->types[i])) stop(v,"%s cannot be allocated with new",k->u.type.name);
    return instance(v,k);
}
static size_t slot_count(Slot *slots) {
    size_t n=0;
    for(;slots;slots=slots->next) n++;
    return n;
}
static Obj reflected_fields(som_vm *v,Obj k) {
    Obj owner=k->u.type.instance_class;
    if(owner) {
        Obj a=array_or_stop(v,slot_count(owner->fields));
        size_t i=0;
        for(Slot *s=owner->fields;s;s=s->next) a->u.array.items[i++]=symbol(v,s->name);
        return a;
    }
    size_t n=0;
    for(Obj base=k;base;base=base->u.type.parent) n+=slot_count(base->u.type.layout);
    Obj a=array_or_stop(v,n);
    for(Obj base=k;base;base=base->u.type.parent) {
        n-=slot_count(base->u.type.layout);
        size_t i=n;
        for(Slot *s=base->u.type.layout;s;s=s->next) a->u.array.items[i++]=symbol(v,s->name);
    }
    return a;
}
static Obj reflected_method(som_vm *v,Obj holder,Method *m) {
    if(!m->reflection) {
        Obj cls=m->primitive?v->primitive_class:v->method_class;
        Obj o=instance(v,cls);
        o->u.invokable=m;
        m->holder=holder;
        m->reflection=o;
    }
    return m->reflection;
}
static int visible_method(Obj holder,Method *m,int side) {
    /* A native binding can supersede an unbound source declaration. */
    return m->side==side&&(!m->primitive||m->fn||local_method(holder,m->name)==m);
}
static Obj reflected_methods(som_vm *v,Obj k,int selectors) {
    Obj owner=k->u.type.instance_class;
    Obj source=owner?owner:k;
    int side=owner!=NULL;
    size_t n=0;
    for(Method *m=source->u.type.methods;m;m=m->next)
        if(visible_method(k,m,side)) n++;
    for(Method *m=k->u.type.builtins;m;m=m->next)
        if(!local_method(k,m->name)) n++;
    Obj a=array_or_stop(v,n);
    for(Method *m=source->u.type.methods;m;m=m->next)
        if(visible_method(k,m,side))
            a->u.array.items[--n]=selectors?symbol(v,m->name):reflected_method(v,k,m);
    for(Method *m=k->u.type.builtins;m;m=m->next)
        if(!local_method(k,m->name))
            a->u.array.items[--n]=selectors?symbol(v,m->name):reflected_method(v,k,m);
    return a;
}
static Slot *indexed_field(som_vm *v,Obj x,Obj index) {
    int64_t i=number(v,index);
    Slot *s=x->fields;
    for(;i>1&&s;i--) s=s->next;
    if(i!=1||!s) stop(v,"instance variable index out of bounds");
    return s;
}
static size_t reflection_arguments(som_vm *v,Obj a) {
    if(a->kind!=SOM_ARRAY) stop(v,"expected Array of arguments");
    if(a->u.array.n>ARGS) stop(v,"too many arguments");
    return a->u.array.n;
}
static Obj object_comma(som_vm *v,Obj x,Obj y) {
    Obj vector=som_global(v,"Vector");
    if(!vector) vector=resolve_class(v,"Vector");
    if(!vector) stop(v,"Vector class not found");
    Obj result=dispatch(v,vector,NULL,"new",0,NULL);
    if(!v->returning) dispatch(v,result,NULL,"append:",1,&x);
    if(!v->returning) dispatch(v,result,NULL,"append:",1,&y);
    return result;
}
static Obj invoke_reflected(som_vm *,Obj,Method *,size_t,const Obj *);
static Obj array_fill(som_vm *v,Obj x,Obj value) {
    ValueRoots roots={v->roots,&x,1};
    v->roots=&roots;
    for(size_t i=0;i<som_length(x)&&!v->returning;i++) {
        Obj item=force(v,value);
        if(!v->returning) x->u.array.items[i]=item;
    }
    v->roots=roots.previous;
    return x;
}
static size_t array_index(som_vm *v,Obj x,int64_t index) {
    if(index<1||(uint64_t)index>som_length(x)) stop(v,"array index out of bounds");
    return (size_t)index-1;
}
static size_t array_slice(som_vm *v,Obj x,int64_t first,int64_t last) {
    if(first<1||last<first-1||(uint64_t)last>som_length(x))
        stop(v,"array range out of bounds");
    return (size_t)(last-(first-1));
}
static Obj array_replace(som_vm *v,Obj x,const Obj *a) {
    int64_t first=number(v,a[0]),last=number(v,a[1]),source=number(v,a[3]);
    if(last<first) return x;
    size_t count=array_slice(v,x,first,last);
    if(source<1||count-1>(uint64_t)(INT64_MAX-source))
        stop(v,"array replacement range out of bounds");
    Obj replacement=a[2];
    if(replacement->kind==SOM_ARRAY)
        array_slice(v,replacement,source,source+(int64_t)(count-1));
    for(size_t i=0;i<count&&!v->returning;i++) {
        Obj index=integer(v,source+(int64_t)i);
        Obj item=dispatch(v,replacement,NULL,"at:",1,&index);
        if(!v->returning) x->u.array.items[(size_t)first-1+i]=item;
    }
    return x;
}
static Obj array_search(som_vm *v,Obj x,Obj wanted,int reverse) {
    size_t length=som_length(x);
    for(size_t i=0;i<length&&!v->returning;i++) {
        size_t index=reverse?length-i-1:i;
        Obj match=dispatch(v,x->u.array.items[index],NULL,"=",1,&wanted);
        if(v->returning) break;
        if(match->kind!=SOM_BOOLEAN) stop(v,"expected Boolean");
        if(match==v->yes) return integer(v,(int64_t)index+1);
    }
    return v->nil;
}
static Obj array_select(som_vm *v,Obj x,Obj block,int reject) {
    Obj vector=som_global(v,"Vector");
    if(!vector) vector=resolve_class(v,"Vector");
    if(!vector) stop(v,"Vector class not found");
    Obj capacity=integer(v,(int64_t)som_length(x));
    Obj values[]={dispatch(v,vector,NULL,"new:",1,&capacity),NULL};
    ValueRoots roots={v->roots,values,2};
    v->roots=&roots;
    for(size_t i=0;i<som_length(x)&&!v->returning;i++) {
        values[1]=x->u.array.items[i];
        Obj predicate=dispatch(v,block,NULL,"value:",1,values+1);
        if(v->returning) break;
        if(!reject&&predicate->kind!=SOM_BOOLEAN) stop(v,"expected Boolean");
        if(predicate==(reject?v->no:v->yes)) dispatch(v,values[0],NULL,"append:",1,values+1);
    }
    v->roots=roots.previous;
    return values[0];
}
static Obj array_union(som_vm *v,Obj x,Obj other) {
    Obj set=som_global(v,"Set");
    if(!set) set=resolve_class(v,"Set");
    if(!set) stop(v,"Set class not found");
    Obj result=dispatch(v,set,NULL,"new",0,NULL);
    if(!v->returning) dispatch(v,result,NULL,"addAll:",1,&x);
    if(!v->returning) dispatch(v,result,NULL,"addAll:",1,&other);
    return result;
}
static Obj array_reduce(som_vm *v,Obj x,const char *selector,Obj initial,Obj block) {
    Obj result=initial;
    for(size_t i=0;i<som_length(x)&&!v->returning;i++) {
        Obj args[]={result,x->u.array.items[i]};
        result=block?dispatch(v,block,NULL,selector,2,args)
                    :dispatch(v,result,NULL,selector,1,args+1);
    }
    return result;
}
static Obj array_join(som_vm *v,Obj x,Obj joiner) {
    if(!som_length(x)) return v->nil;
    Obj result=x->u.array.items[0];
    for(size_t i=1;i<som_length(x)&&!v->returning;i++) {
        result=dispatch(v,result,NULL,"+",1,&joiner);
        if(!v->returning) result=dispatch(v,result,NULL,"+",1,x->u.array.items+i);
    }
    return result;
}
static const char *require_text(som_vm *v,Obj x) {
    const char *result=som_get_string(x);
    if(!result) stop(v,"expected String or Symbol");
    return result;
}
static Obj string_bytes(som_vm *v,const char *bytes,size_t length) {
    Obj result=som_string_bytes(v,bytes,length);
    if(!result) stop(v,"%s",som_error(v));
    return result;
}
static Obj string_concat(som_vm *v,Obj x,Obj y,int as_symbol) {
    const char *left=x->u.str,*right=require_text(v,y);
    size_t l=x->byte_length,r=y->byte_length;
    if(l>SIZE_MAX-r-1) stop(v,"string too large");
    char *bytes=alloc_vm(v,l+r+1);
    memcpy(bytes,left,l);
    memcpy(bytes+l,right,r+1);
    if(as_symbol) return intern(v,bytes,l+r);
    Obj result=make(v,SOM_STRING);
    result->u.str=bytes;
    result->byte_length=l+r;
    return result;
}
static size_t string_find(som_vm *v,const char *bytes,size_t length,
                          const char *needle,size_t needle_length,size_t start) {
    if(needle_length>length) return SIZE_MAX;
    for(size_t i=start;i<=length-needle_length;i++) {
        tick(v);
        if(!memcmp(bytes+i,needle,needle_length)) return i;
    }
    return SIZE_MAX;
}
enum TextProperty { TEXT_LETTERS, TEXT_DIGITS, TEXT_WHITESPACE };
static int text_has_property(som_vm *v,Obj x,enum TextProperty property) {
    size_t remaining=x->byte_length;
    if(!remaining) return 0;
    const utf8proc_uint8_t *bytes=(const utf8proc_uint8_t *)x->u.str;
    while(remaining) {
        tick(v);
        utf8proc_int32_t point;
        utf8proc_ssize_t width=utf8proc_iterate(bytes,remaining<4?(utf8proc_ssize_t)remaining:4,&point);
        if(width<1) return 0;
        utf8proc_category_t category=utf8proc_category(point);
        switch(property) {
        case TEXT_LETTERS:
            if(category<UTF8PROC_CATEGORY_LU||category>UTF8PROC_CATEGORY_LO) return 0;
            break;
        case TEXT_DIGITS:
            if(category!=UTF8PROC_CATEGORY_ND) return 0;
            break;
        case TEXT_WHITESPACE:
            /* Unicode White_Space includes separators, ASCII space controls and NEL. */
            if(category!=UTF8PROC_CATEGORY_ZS&&category!=UTF8PROC_CATEGORY_ZL&&
               category!=UTF8PROC_CATEGORY_ZP&&point!=0x85&&!(point>=9&&point<=13))
                return 0;
            break;
        }
        bytes+=width;
        remaining-=(size_t)width;
    }
    return 1;
}
static Obj string_split(som_vm *v,Obj x,Obj delimiter) {
    const char *bytes=x->u.str,*needle=require_text(v,delimiter);
    size_t length=x->byte_length,needle_length=delimiter->byte_length,count=1,start=0;
    if(!needle_length) stop(v,"empty split delimiter");
    size_t match=string_find(v,bytes,length,needle,needle_length,start);
    while(match!=SIZE_MAX) {
        count++;
        start=match+needle_length;
        match=string_find(v,bytes,length,needle,needle_length,start);
    }
    Obj result=array_or_stop(v,count);
    if(count==1&&needle_length>length) {
        result->u.array.items[0]=x;
        return result;
    }
    start=0;
    for(size_t i=0;i<count-1;i++) {
        match=string_find(v,bytes,length,needle,needle_length,start);
        result->u.array.items[i]=string_bytes(v,bytes+start,match-start);
        start=match+needle_length;
    }
    result->u.array.items[count-1]=string_bytes(v,bytes+start,length-start);
    return result;
}
static Obj builtin(som_vm *v,Obj x,Obj start,const char *s,size_t n,const Obj *a) {
#define IS(sel,arity) (n==(arity)&&SAME(s,sel))
    Obj y=n?a[0]:v->nil;
    if(IS("class",0)) return x->cls;
    if(IS("yourself",0)) return x;
    if(IS("isNil",0)) return som_bool(v,x==v->nil);
    if(IS("notNil",0)) return som_bool(v,x!=v->nil);
    if(IS("==",1))
        return som_bool(v,x==y||(x->kind==SOM_INTEGER&&y->kind==SOM_INTEGER&&numeric_order(x,y)==0));
    if(IS("asString",0)) {
        if(x->kind==SOM_STRING) return x;
        if(x->kind==SOM_SYMBOL) return string_bytes(v,x->u.str,x->byte_length);
        if(x->cls==v->method_class) {
            Method *m=x->u.invokable;
            const char *holder=m->holder->u.type.name;
            size_t hlen=strlen(holder),slen=strlen(m->name);
            Obj o=make(v,SOM_STRING);
            o->byte_length=hlen+2+slen;
            char *str=alloc_vm(v,o->byte_length+1);
            memcpy(str,holder,hlen);
            memcpy(str+hlen,">>",2);
            memcpy(str+hlen+2,m->name,slen+1);
            o->u.str=str;
            return o;
        }
        return text(v,display(v,x));
    }
    if(IS("unknownGlobal:",1)&&y->kind==SOM_SYMBOL) {
        const char *name=name_text(v,y);
        Obj global=som_global(v,name);
        if(!global) global=resolve_class(v,name);
        if(!global) stop(v,"unknown variable %s",name);
        return global;
    }
    if(IS("doesNotUnderstand:arguments:",2)&&y->kind==SOM_SYMBOL&&a[1]->kind==SOM_ARRAY)
        stop(v,"%s does not understand %s (%zu arguments)",som_class_name(x),name_text(v,y),som_length(a[1]));
    if(IS("respondsTo:",1)&&y->kind==SOM_SYMBOL) {
        Obj holder=x->cls;
        const char *selector=name_text(v,y);
        return som_bool(v,find_method(&holder,selector)!=NULL||find_builtin(x->cls,selector)!=NULL);
    }
    if(IS("objectSize",0)) {
        size_t nfields=x->kind==SOM_ARRAY?som_length(x):slot_count(x->fields);
        return integer(v,(int64_t)nfields);
    }
    if(IS("error:",1)) stop(v,"%s",display(v,y));
    if(IS("subclassResponsibility",0)) stop(v,"subclass must implement this method");
    if(IS("halt",0)) stop(v,"execution halted");
    if(IS("inspect",0)) {
        write_value(v,x,1);
        write_text(v,"\n",1,1);
        return x;
    }
    if(IS("instVarAt:",1)) return indexed_field(v,x,y)->value;
    if(IS("instVarAt:put:",2)) {
        indexed_field(v,x,y)->value=a[1];
        return x;
    }
    if(IS("instVarNamed:",1)&&y->kind==SOM_SYMBOL) {
        const char *name=name_text(v,y);
        Slot *s=find(x->fields,name);
        if(!s) stop(v,"unknown instance variable %s",name);
        return s->value;
    }
    if(IS("println",0)) {
        dispatch(v,x,NULL,"print",0,NULL);
        if(!v->returning) write_text(v,"\n",1,0);
        return x;
    }
    if(IS("print",0)) {
        if(x->kind==SOM_SYMBOL) write_text(v,"#",1,0);
        Obj str=som_get_string(x)?x:dispatch(v,x,NULL,"asString",0,NULL);
        if(!v->returning) write_value(v,str,0);
        return x;
    }
    if(x->kind==SOM_CLASS) {
        if(IS("name",0)) return symbol(v,x->u.type.name);
        if(IS("superclass",0)) return x->u.type.parent?x->u.type.parent:v->nil;
        if(IS("new",0)) return allocate_instance(v,x);
        if(IS("fields",0)) return reflected_fields(v,x);
        if(IS("methods",0)||IS("selectors",0)) return reflected_methods(v,x,IS("selectors",0));
        if(IS("hasMethod:",1)&&y->kind==SOM_SYMBOL) {
            const char *selector=name_text(v,y);
            Method *m=find_builtin(x,selector);
            return som_bool(v,local_method(x,selector)!=NULL||(m&&m->holder==x));
        }
        Obj array_class=v->types[SOM_ARRAY];
        if(inherits(x,array_class)&&inherits(start,array_class->cls)) {
            if(IS("new:",1)||IS("new:withAll:",2)) {
                int64_t len=number(v,y);
                if(len<0||(uint64_t)len>SIZE_MAX) stop(v,"invalid array length");
                Obj result=new_array_instance(v,x,(size_t)len);
                return n==2?array_fill(v,result,a[1]):result;
            }
            if(IS("with:",1)||IS("with:with:",2)||IS("with:with:with:",3)) {
                Obj result=new_array_instance(v,x,n);
                memcpy(result->u.array.items,a,n*sizeof *a);
                return result;
            }
        }
    }
    if(x->cls==v->method_class||x->cls==v->primitive_class) {
        Method *m=x->u.invokable;
        if(IS("signature",0)) return symbol(v,m->name);
        if(IS("holder",0)) return m->holder;
        if(IS("invokeOn:with:",2)) {
            if(!inherits(y->cls,m->holder)) stop(v,"receiver does not inherit from method holder");
            size_t count=reflection_arguments(v,a[1]);
            return invoke_reflected(v,y,m,count,a[1]->u.array.items);
        }
    }
    if(IS("ifNil:",1)) return x==v->nil?force(v,y):x;
    if(IS("ifNotNil:",1)) return x==v->nil?v->nil:force(v,y);
    if(IS("ifNil:ifNotNil:",2)) return force(v,a[x==v->nil?0:1]);
    if(IS("ifNotNil:ifNil:",2)) return force(v,a[x==v->nil?1:0]);
    if(x->kind==SOM_BOOLEAN) {
        int b=x==v->yes;
        if(IS("not",0)) return som_bool(v,!b);
        if(IS("ifTrue:",1)) return b?force(v,y):v->nil;
        if(IS("ifFalse:",1)) return b?v->nil:force(v,y);
        if(IS("ifTrue:ifFalse:",2)) return force(v,a[b?0:1]);
        if(IS("ifFalse:ifTrue:",2)) return force(v,a[b?1:0]);
        if(IS("and:",1)||IS("&&",1)) return b?force(v,y):x;
        if(IS("or:",1)||IS("||",1)) return b?x:force(v,y);
    }
    if(x->kind==SOM_BLOCK) {
        if(IS("value",0)||IS("value:",1)||IS("value:with:",2)||IS("value:with:with:",3))
            return invoke(v,x,n,a);
        if(IS("valueWithArguments:",1)) {
            if(y->kind!=SOM_ARRAY) stop(v,"expected Array of block arguments");
            return invoke(v,x,som_length(y),y->u.array.items);
        }
        int loop_true=IS("whileTrue:",1)||IS("whileTrue",0);
        if(loop_true||IS("whileFalse:",1)||IS("whileFalse",0)) {
            while(!v->returning) {
                Obj cond=invoke(v,x,0,NULL);
                if(v->returning) break;
                if(cond->kind!=SOM_BOOLEAN) stop(v,"expected Boolean");
                if((cond==v->yes)!=loop_true) break;
                if(n) force(v,y);
            }
            return v->nil;
        }
    }
    if(IS("value",0)) return x;
    if(IS("escapedBlock:",1)&&y->kind==SOM_BLOCK) stop(v,"escaped block cannot return");
    if(x==v->types[SOM_DOUBLE]&&IS("PositiveInfinity",0)) return real(v,INFINITY);
    if((x==v->types[SOM_INTEGER]||x==v->types[SOM_DOUBLE])&&IS("fromString:",1))
        return numeric_from_string(v,x,y);
    if(numeric(x)) {
        if(n==1&&numeric(y)) {
            Obj r=arithmetic(v,x,s,y);
            if(r) return r;
            if(IS("raisedTo:",1)) return numeric_power(v,x,y);
        }
        if(IS("between:and:",2)&&numeric(y)&&numeric(a[1]))
            return som_bool(v,numeric_order(x,y)>0&&numeric_order(x,a[1])<0);
        if(IS("sqrt",0)) return numeric_sqrt(v,x);
        if(IS("asDouble",0)) return x->kind==SOM_DOUBLE?x:real(v,as_double(x));
        if(IS("negative",0)) return som_bool(v,as_double(x)<0.0);
        if((IS("to:do:",2)||IS("downTo:do:",2))&&numeric(y))
            return numeric_iteration(v,x,y,1,IS("downTo:do:",2),a[1]);
        if(x->kind==SOM_DOUBLE) {
            double d=x->u.d;
            if(IS("asInteger",0)) return numeric_as_integer(v,d);
            if(IS("round",0)) return numeric_as_integer(v,round(d));
            if(IS("sin",0)) return real(v,sin(d));
            if(IS("cos",0)) return real(v,cos(d));
            if(IS("abs",0)) return real(v,fabs(d));
            if(IS("negated",0)) return real(v,-d);
        } else {
            if(IS("asInteger",0)||IS("hashcode",0)) return x;
            if(IS("atRandom",0)) return numeric_random(v,x);
            if(IS("abs",0)||IS("negated",0)) {
                if(x->wide_integer)
                    return IS("abs",0)&&!x->u.big->negative?x:big_negated(v,x);
                int64_t i=x->u.i;
                if(IS("abs",0)&&i>=0) return x;
                if(i==INT64_MIN&&v->bigints) return big_negated(v,x);
                if(i==INT64_MIN) stop(v,"integer overflow");
                return integer(v,-i);
            }
            if(IS("as32BitSignedValue",0)||IS("as32BitUnsignedValue",0)) {
                uint32_t low_bits;
                if(x->wide_integer) {
                    uint32_t carry=1;
                    const BigInt *b=x->u.big;
                    low_bits=big_twos_digit((BigView){b->limb,b->size,b->negative},0,&carry);
                } else low_bits=(uint32_t)x->u.i;
                int64_t low=low_bits;
                if(IS("as32BitSignedValue",0)&&low>INT32_MAX) low-=INT64_C(1)<<32;
                return integer(v,low);
            }
            if(IS("to:",1)) return integer_range(v,number(v,x),number(v,y));
            if(IS("to:by:do:",3)||IS("downTo:by:do:",3))
                return numeric_iteration(v,x,y,number(v,a[1]),IS("downTo:by:do:",3),a[2]);
            if(IS("timesRepeat:",1)) {
                int64_t i=number(v,x);
                for(int64_t j=0;j<i&&!v->returning;j++) invoke(v,y,0,NULL);
                return x;
            }
        }
    }
    if(x->kind==SOM_ARRAY) {
        size_t length=som_length(x);
        if(IS("length",0)||IS("size",0)) return integer(v,(int64_t)length);
        if(IS("at:",1)||IS("at:put:",2)) {
            size_t index=array_index(v,x,number(v,y));
            if(n==1) return x->u.array.items[index];
            x->u.array.items[index]=a[1];
            return x;
        }
        if(IS("first",0)||IS("last",0))
            return x->u.array.items[array_index(v,x,IS("first",0)?1:(int64_t)length)];
        if(IS("putAll:",1)) return array_fill(v,x,y);
        if(IS("do:",1)||IS("doIndexes:",1)||IS("collect:",1)||IS("from:to:do:",3)) {
            size_t first=0,count=length;
            Obj block=y;
            if(n==3) {
                int64_t start=number(v,y),end=number(v,a[1]);
                if(end<start) return x;
                count=array_slice(v,x,start,end);
                first=(size_t)start-1;
                block=a[2];
            }
            Obj target=IS("collect:",1)?array_or_stop(v,length):x;
            ValueRoots roots={v->roots,&target,1};
            v->roots=&roots;
            for(size_t i=first;i<first+count&&!v->returning;i++) {
                Obj item=IS("doIndexes:",1)?integer(v,(int64_t)i+1):x->u.array.items[i];
                Obj r=dispatch(v,block,NULL,"value:",1,&item);
                if(target!=x&&!v->returning) target->u.array.items[i]=r;
            }
            v->roots=roots.previous;
            return target;
        }
        if(IS("copy",0)||IS("copyFrom:",1)||IS("copyFrom:to:",2)) {
            int64_t start=n?number(v,y):1,end=n==2?number(v,a[1]):(int64_t)length;
            size_t count=array_slice(v,x,start,end);
            Obj result=array_or_stop(v,count);
            if(count) memcpy(result->u.array.items,x->u.array.items+((size_t)start-1),count*sizeof(Obj));
            return result;
        }
        if(IS("prependedWith:",1)||IS("extendedWith:",1)) {
            int prepend=IS("prependedWith:",1);
            Obj result=array_or_stop(v,length+1);
            memcpy(result->u.array.items+prepend,x->u.array.items,length*sizeof(Obj));
            result->u.array.items[prepend?0:length]=y;
            return result;
        }
        if(IS("replaceFrom:to:with:startingAt:",4)) return array_replace(v,x,a);
        if(IS("indexOf:",1)||IS("lastIndexOf:",1)||IS("contains:",1)) {
            Obj index=array_search(v,x,y,IS("lastIndexOf:",1));
            return IS("contains:",1)?som_bool(v,index!=v->nil):index;
        }
        if(IS("inject:into:",2)) return array_reduce(v,x,"value:with:",y,a[1]);
        if(IS("sum",0)||IS("average",0)) {
            Obj result=array_reduce(v,x,"+",integer(v,0),NULL);
            if(v->returning||IS("sum",0)) return result;
            Obj divisor=integer(v,(int64_t)length);
            return dispatch(v,result,NULL,"/",1,&divisor);
        }
        if(IS("join:",1)) return array_join(v,x,y);
        if(IS("select:",1)||IS("reject:",1)) return array_select(v,x,y,IS("reject:",1));
        if(IS("union:",1)) return array_union(v,x,y);
    }
    if(som_get_string(x)) {
        const char *str=x->u.str;
        size_t length=x->byte_length;
        if(IS("length",0)) return integer(v,(int64_t)length);
        if(IS("asSymbol",0)) return intern(v,str,length);
        if(IS("asInteger",0)) return dispatch(v,v->types[SOM_INTEGER],NULL,"fromString:",1,&x);
        if(IS("+",1)) {
            Obj right=dispatch(v,y,NULL,"asString",0,NULL);
            return v->returning?v->nil:string_concat(v,x,right,x->kind==SOM_SYMBOL);
        }
        if(IS("concatenate:",1)||IS(",",1))
            return string_concat(v,x,y,x->kind==SOM_SYMBOL&&IS("concatenate:",1));
        if(IS("=",1)||IS("<>",1)) {
            int equal=som_get_string(y)&&length==y->byte_length&&!memcmp(str,y->u.str,length);
            return som_bool(v,IS("=",1)?equal:!equal);
        }
        if(IS("~=",1)) return som_bool(v,x!=y);
        if(IS("hashcode",0)) {
            uint32_t hash=0;
            for(size_t i=0;i<length;i++) hash=31*hash+(unsigned char)str[i];
            return integer(v,hash);
        }
        if(IS("isWhiteSpace",0)) return som_bool(v,text_has_property(v,x,TEXT_WHITESPACE));
        if(IS("isLetters",0)) return som_bool(v,text_has_property(v,x,TEXT_LETTERS));
        if(IS("isDigits",0)) return som_bool(v,text_has_property(v,x,TEXT_DIGITS));
        if(IS("primSubstringFrom:to:",2)||IS("substringFrom:to:",2)||IS("charAt:",1)) {
            int64_t lo=number(v,y),hi=n==2?number(v,a[1]):lo;
            if(lo<1||hi<lo-1||(uint64_t)hi>length||(IS("substringFrom:to:",2)&&hi<lo))
                stop(v,"invalid substring bounds");
            return string_bytes(v,str+(size_t)(lo-1),(size_t)(hi-(lo-1)));
        }
        if(IS("beginsWith:",1)||IS("endsWith:",1)) {
            const char *affix=require_text(v,y);
            size_t width=y->byte_length;
            return som_bool(v,width<=length&&
                            !memcmp(str+(IS("endsWith:",1)?length-width:0),affix,width));
        }
        if(IS("indexOf:",1)||IS("indexOf:startingAt:",2)) {
            const char *needle=require_text(v,y);
            int64_t first=n==2?number(v,a[1]):1;
            if(first<1) stop(v,"invalid string search start");
            size_t index=SIZE_MAX;
            if((uint64_t)(first-1)<=length)
                index=string_find(v,str,length,needle,y->byte_length,(size_t)(first-1));
            return integer(v,index==SIZE_MAX?-1:(int64_t)index+1);
        }
        if(IS("split:",1)) return string_split(v,x,y);
    }
    if(IS("=",1)) return dispatch(v,x,NULL,"==",1,a);
    if(IS("<>",1)||IS("~=",1)) {
        Obj result=dispatch(v,x,NULL,IS("<>",1)?"=":"==",1,a);
        return v->returning?v->nil:dispatch(v,result,NULL,"not",0,NULL);
    }
    if(x==v->system) {
        Obj result=system_message(v,x,s,n,a);
        if(result) return result;
    }
    if(IS("perform:",1)||IS("perform:withArguments:",2)||
       IS("perform:inSuperclass:",2)||IS("perform:withArguments:inSuperclass:",3)) {
        if(y->kind!=SOM_SYMBOL) stop(v,"expected Symbol selector");
        Obj base=NULL,arguments=NULL;
        if(IS("perform:withArguments:",2)||n==3) arguments=a[1];
        if(IS("perform:inSuperclass:",2)||n==3) {
            base=a[n-1];
            if(base->kind!=SOM_CLASS||!inherits(x->cls,base))
                stop(v,"expected superclass of receiver");
        }
        size_t count=arguments?reflection_arguments(v,arguments):0;
        return dispatch(v,x,base,name_text(v,y),count,arguments?arguments->u.array.items:NULL);
    }
    if(IS(",",1)) return object_comma(v,x,y);
    if(IS("hashcode",0)) {
        if(!x->identity) x->identity=++v->next_identity;
        return integer(v,x->identity);
    }
    return NULL;
#undef IS
}

static void add_builtins(som_vm *v,Obj k,const char *const *names) {
    for(;*names;names++) {
        Method *m=alloc_cell(v,sizeof *m,HEAP_METHOD);
        m->name=*names; m->holder=k; m->builtin=1; m->primitive=1;
        for(const char *p=m->name;*p;p++) m->count+=*p==':';
        if(operator_char(*m->name)) m->count=1;
        m->next=k->u.type.builtins; k->u.type.builtins=m;
    }
}
static void bootstrap_protocol(som_vm *v) {
    static const char *const object[]={
        "class","objectSize","=","<>","==","~=","asString","isNil","notNil",
        ",","hashcode","value",
        "ifNil:","ifNotNil:","ifNil:ifNotNil:","ifNotNil:ifNil:",
        "print","println","inspect","halt","error:","subclassResponsibility",
        "doesNotUnderstand:arguments:","escapedBlock:","unknownGlobal:","respondsTo:",
        "perform:","perform:withArguments:","perform:inSuperclass:",
        "perform:withArguments:inSuperclass:","instVarAt:","instVarAt:put:","instVarNamed:",NULL
    };
    static const char *const object_methods[]={
        "=","<>","~=","isNil","notNil","asString",",","value",
        "ifNil:","ifNotNil:","ifNil:ifNotNil:","ifNotNil:ifNil:","print","println",
        "error:","subclassResponsibility","doesNotUnderstand:arguments:","escapedBlock:",
        "unknownGlobal:","respondsTo:",NULL
    };
    static const char *const class[]={"name","asString","new","superclass","fields","methods","selectors","hasMethod:",NULL};
    static const char *const method[]={"signature","holder","asString","invokeOn:with:",NULL};
    static const char *const primitive[]={"signature","holder","invokeOn:with:",NULL};
    static const char *const boolean[]={
        "not","ifTrue:","ifFalse:","ifTrue:ifFalse:","ifFalse:ifTrue:","and:","or:","&&","||",NULL
    };
    static const char *const block[]={
        "value","value:","value:with:","value:with:with:","valueWithArguments:",
        "whileTrue","whileTrue:","whileFalse","whileFalse:",NULL
    };
    static const char *const integer[]={
        "+","-","*","/","//","%","rem:","&","bitXor:","<<",">>>",
        "<",">","<=",">=","=","<>","~=","min:","max:","raisedTo:","between:and:",
        "sqrt","asDouble","asInteger","negative","abs","negated","hashcode","atRandom",
        "as32BitSignedValue","as32BitUnsignedValue","timesRepeat:","to:","to:do:",
        "downTo:do:","to:by:do:","downTo:by:do:",NULL
    };
    static const char *const double_[]={
        "+","-","*","/","//","%","rem:","<",">","<=",">=","=","<>","~=",
        "min:","max:","raisedTo:","between:and:","sqrt","asDouble","asInteger",
        "negative","abs","negated","round","sin","cos","to:do:","downTo:do:",NULL
    };
    static const char *const string[]={
        "length","asString","asSymbol","asInteger","concatenate:",",","+","=","<>","~=",
        "hashcode","isWhiteSpace","isLetters","isDigits","primSubstringFrom:to:",
        "substringFrom:to:","charAt:","beginsWith:","endsWith:","indexOf:",
        "indexOf:startingAt:","split:",NULL
    };
    static const char *const array[]={
        "length","size","at:","at:put:","first","last","putAll:","do:","doIndexes:",
        "collect:","from:to:do:","copy","copyFrom:","copyFrom:to:","prependedWith:",
        "extendedWith:","replaceFrom:to:with:startingAt:","indexOf:","lastIndexOf:",
        "contains:","inject:into:","sum","average","join:","select:","reject:","union:",NULL
    };
    static const char *const array_class[]={"new:","new:withAll:","with:","with:with:","with:with:with:",NULL};
    static const char *const integer_class[]={"fromString:",NULL};
    static const char *const double_class[]={"PositiveInfinity","fromString:",NULL};
    static const char *const system[]={
        "global:","hasGlobal:","global:put:","printString:","printNewline",
        "errorPrint:","errorPrintln:","errorPrintln","loadFile:","load:","resolve:","initialize:","exit","exit:",
        "printStackTrace","time","ticks","totalCompilationTime","fullGC","gcStats",NULL
    };
    add_builtins(v,v->types[SOM_INSTANCE],object);
    for(const char *const *name=object_methods;*name;name++)
        find_builtin(v->types[SOM_INSTANCE],*name)->primitive=0;
    add_builtins(v,v->types[SOM_CLASS],class);
    add_builtins(v,v->method_class,method);
    add_builtins(v,v->primitive_class,primitive);
    add_builtins(v,v->types[SOM_BOOLEAN],boolean);
    add_builtins(v,v->types[SOM_BLOCK],block);
    add_builtins(v,v->types[SOM_INTEGER],integer);
    add_builtins(v,v->types[SOM_DOUBLE],double_);
    add_builtins(v,v->types[SOM_STRING],string);
    add_builtins(v,v->types[SOM_ARRAY],array);
    add_builtins(v,v->types[SOM_ARRAY]->cls,array_class);
    add_builtins(v,v->types[SOM_INTEGER]->cls,integer_class);
    add_builtins(v,v->types[SOM_DOUBLE]->cls,double_class);
    add_builtins(v,v->system->cls,system);
}

#ifdef SOM_JIT
#include "tier.h"
#endif
#include "ir_vm_impl.h"

static Obj invoke_method(som_vm *v,Obj x,Obj holder,Method *m,size_t n,const Obj *args) {
    if(n!=m->count) stop(v,"wrong argument count for %s",m->name);
    Obj r;
    if(m->ir) {
        size_t *budget=v->ir_frame?v->ir_frame->run->budget:&v->fuel;
        SomIRRun run={&m->ir->module,m->ir->peak,budget,m->ir};
        r=som_ir_frame(v,&run,m->ir_function,x,n,args,NULL);
        if(!r) stop(v,"%s",som_error(v));
    } else if(m->builtin) r=builtin(v,x,holder,m->name,n,args);
    else if(m->primitive) {
        if(!m->fn) stop(v,"unbound primitive %s",m->name);
        v->in_callback=1;
        r=m->fn(v,x,n,args,m->ctx);
        v->in_callback=0;
#ifdef SOM_JIT
    } else if(v->threshold && (r=try_native(v,m,args))!=NULL) {
        /* Complete native result. */
#endif
    } else {
        Env *e=alloc_cell(v,sizeof *e,HEAP_ENV);
        e->home=e; e->live=1; e->epoch=v->epoch;
        e->owner=holder; e->self=x;
        run_body(v,e,m->body,n,args);
        e->live=0; r=x;
        if(v->returning==e) { v->returning=NULL; r=v->result; }
    }
    return r;
}
static Obj invoke_reflected(som_vm *v,Obj x,Method *m,size_t n,const Obj *args) {
    enter(v);
    CallFrame frame={.previous=v->calls,.receiver=x,.method=m,.selector=m->name,.line=v->line,.count=n};
    if(n) memcpy(frame.args,args,n*sizeof *args);
    v->calls=&frame;
    Obj r=invoke_method(v,x,m->holder,m,n,n?frame.args:NULL);
    v->calls=frame.previous;
    v->depth--;
    return r;
}
static Obj dispatch(som_vm *v,Obj x,Obj start,const char *s,size_t n,const Obj *args) {
    enter(v);
    CallFrame frame={.previous=v->calls,.receiver=x,.start=start,.selector=s,.line=v->line,.count=n};
    if(n>ARGS) frame.wide_args=args; /* Wide v1 IR sends already have rooted argument slots. */
    else if(n) args=memcpy(frame.args,args,n*sizeof *args);
    v->calls=&frame;
    Obj lookup_start=start?start:x->cls;
    Obj holder=lookup_start;
    Method *m=frame.method=find_method(&holder,s);
    Obj r=NULL;
    if(m) r=invoke_method(v,x,holder,m,n,args);
    else if(!(r=ir_builtin(v,x,s,n,args))) {
        Method *fallback=find_builtin(lookup_start,s);
        if(fallback&&n!=fallback->count) stop(v,"wrong argument count for %s",s);
        if(!start||start==x->cls||fallback) r=builtin(v,x,lookup_start,s,n,args);
        if(!r) {
            if(SAME(s,"doesNotUnderstand:arguments:"))
                stop(v,"%s does not understand %s (%zu arguments)",som_class_name(x),s,n);
            Obj payload=array_or_stop(v,n);
            if(n) memcpy(payload->u.array.items,args,n*sizeof *args);
            Obj failure[]={symbol(v,s),payload};
            r=dispatch(v,x,NULL,"doesNotUnderstand:arguments:",2,failure);
        }
    }
    if(!r||r->vm!=v) stop(v,"%s",*v->error?v->error:"invalid primitive result");
    v->calls=frame.previous;
    v->depth--; return r;
}
enum ExecuteMode { EVAL_SOURCE, LOAD_SOURCE, LOAD_NAME, LOAD_FILE, SEND_MESSAGE, RUN_CLASS, RUN_IR };

static Obj execute(som_vm *v,enum ExecuteMode mode,const void *input,Obj recv,size_t n,const Obj *a) {
    if(!v||v->busy) return NULL;
    const char *src=input;
    v->line=1; v->depth=0; v->fuel=v->conf.steps; v->epoch++;
    v->activation=NULL; v->returning=NULL; v->error[0]=0; v->exited=0; v->busy=1;
    if(setjmp(v->trap)) {
        if(v->loading&&*v->loading->path&&*v->error) {
            char error[sizeof v->error];
            memcpy(error,v->error,sizeof error);
            message(v,"%.100s: %.150s",v->loading->path,error);
        }
        while(v->loading) end_load(v);
        while(v->ir_frame) som_ir_pop(v);
        v->calls=NULL; v->roots=NULL; v->activation=NULL;
        v->returning=NULL; v->result=NULL; v->in_callback=0; v->busy=0;
        return NULL;
    }
    if(!src&&mode!=RUN_CLASS) stop(v,"null input");
    Obj r;
    switch(mode) {
    case RUN_IR: {
        const SomIRInvocation *invocation=input;
        r=som_ir_frame(v,invocation->run,invocation->function,recv,n,a,NULL);
        break;
    }
    case SEND_MESSAGE:
        if(!recv||recv->vm!=v||n>ARGS||(n&&!a)) stop(v,"invalid send");
        for(size_t i=0;i<n;i++) if(!a[i]||a[i]->vm!=v) stop(v,"invalid argument");
        r=dispatch(v,recv,NULL,src,n,a);
        break;
    case RUN_CLASS:
        r=start_application(v,recv,a[0]);
        break;
    case LOAD_NAME:
        r=resolve_class(v,src);
        if(!r) stop(v,"class %s not found",src);
        break;
    case LOAD_SOURCE:
        r=parse_class_source(v,begin_load(v,1),src,NULL);
        end_load(v);
        break;
    case LOAD_FILE: {
        size_t length=strlen(src)+1;
        ClassLoad *load=begin_load(v,length);
        memcpy(load->path,src,length);
        r=load_from_file(v,load,NULL);
        end_load(v);
        break;
    }
    case EVAL_SOURCE: {
        Parser p={.v=v,.p=src,.line=1};
        p.next=lex(&p); advance(&p);
        Node *body=node(&p,BODY);
        sequence(&p,body,0);
        Env *e=alloc_cell(v,sizeof *e,HEAP_ENV);
        e->self=v->root; e->home=e; e->live=1; e->epoch=v->epoch;
        r=run_body(v,e,body,0,NULL); e->live=0;
        if(v->returning==e) r=v->result;
        break;
    }
    default:
        stop(v,"invalid execution mode");
    }
    v->busy=0; v->returning=NULL; v->result=NULL; return publish(r);
}
Obj som_load(som_vm *v,const char *src) { return execute(v,LOAD_SOURCE,src,NULL,0,NULL); }
Obj som_load_class(som_vm *v,const char *name) { return execute(v,LOAD_NAME,name,NULL,0,NULL); }
Obj som_load_file(som_vm *v,const char *path) { return execute(v,LOAD_FILE,path,NULL,0,NULL); }
Obj som_eval(som_vm *v,const char *src) { return execute(v,EVAL_SOURCE,src,NULL,0,NULL); }
Obj som_send(som_vm *v,Obj x,const char *s,size_t n,const Obj *a) {
    return execute(v,SEND_MESSAGE,s,x,n,a);
}
Obj som_run(som_vm *v,Obj cls,Obj args) { return execute(v,RUN_CLASS,NULL,cls,1,&args); }
Obj som_ir_execute(som_vm *v,const SomIRInvocation *input,Obj self,size_t n,const Obj *args) {
    return execute(v,RUN_IR,input,self,n,args);
}

int som_set_classpath(som_vm *v,size_t count,const char *const *directories) {
    if(!v||v->busy) return 0;
    v->error[0]=0;
    if((count&&!directories)||count>SIZE_MAX/sizeof *directories) {
        message(v,"invalid classpath"); return 0;
    }
    size_t bytes=count*sizeof *directories;
    for(size_t i=0;i<count;i++) {
        if(!directories[i]) { message(v,"invalid class directory"); return 0; }
        size_t length=*directories[i]?strlen(directories[i]):1;
        if(length>=SIZE_MAX-bytes) { message(v,"classpath is too long"); return 0; }
        bytes+=length+1;
    }
    const char **path=count?malloc(bytes):NULL;
    if(count&&!path) { message(v,"out of memory setting classpath"); return 0; }
    if(count) {
        char *end=(char *)(path+count);
        for(size_t i=0;i<count;i++) {
            const char *dir=*directories[i]?directories[i]:".";
            size_t length=strlen(dir)+1;
            path[i]=memcpy(end,dir,length);
            end+=length;
        }
    }
    free(v->classpath);
    v->classpath=path;
    v->classpath_count=count;
    return 1;
}

static int binding_selector(const char *s,size_t arity) {
    if(operator_char(*s)) {
        if(!strncmp(s,"----",4)) return 0;
        do s++; while(operator_char(*s));
        return !*s&&arity==1;
    }
    const char *start=s;
    size_t count=0;
    do {
        if(!isalpha((unsigned char)*s)&&*s!='_') return 0;
        do s++; while(isalnum((unsigned char)*s)||*s=='_');
        if(!*s) return !count&&!arity;
        if(*s++!=':') return 0;
        count++;
    } while(*s);
    return count==arity&&s-start<256;
}

int som_install(som_vm *v,uint32_t version,const som_binding *spec,size_t n) {
    if(!v||v->busy) return 0;
    if(version!=SOM_ABI_VERSION||(!spec&&n)||n>4096) {
        message(v,"invalid SDK version or table"); return 0;
    }
    v->error[0]=0;
    if(!n) return 1;
    Obj *targets=malloc(n*sizeof *targets);
    if(!targets) { message(v,"out of memory validating native bindings"); return 0; }
    int ok=0;
    Heap *checkpoint=v->heap;
    Method *pending=NULL,**tail=&pending;
    for(size_t i=0;i<n;i++) {
        const som_binding *b=spec+i;
        Slot *global=b->class_name?find(v->globals,b->class_name):NULL;
        Obj k=targets[i]=global?global->value:NULL;
        if(som_type(k)!=SOM_CLASS||!b->selector||!*b->selector||
           !b->invoke||b->arity>ARGS||(b->class_side!=0&&b->class_side!=1)) {
            message(v,"invalid native binding at %zu",i); goto done;
        }
        Method *old=method_in(k,b->class_side,b->selector);
        if(old&&(!old->primitive||old->fn||old->count!=b->arity)) {
            message(v,"conflicting native binding %s",b->selector); goto done;
        }
        if(!old&&!binding_selector(b->selector,b->arity)) {
            message(v,"invalid native selector %s for %zu arguments",b->selector,b->arity);
            goto done;
        }
        for(size_t j=0;j<i;j++)
            if(targets[j]==k&&b->class_side==spec[j].class_side&&
               SAME(b->selector,spec[j].selector)) {
                message(v,"duplicate native binding"); goto done;
            }
        if(!old) {
            size_t length=strlen(b->selector)+1;
            if(length>SIZE_MAX-sizeof(Method)) {
                message(v,"native binding table too large"); goto done;
            }
            Method *m=reserve(v,sizeof *m+length,HEAP_METHOD);
            if(!m) { message(v,"heap budget exhausted"); goto done; }
            m->name=memcpy(m+1,b->selector,length);
            *tail=m;
            tail=&m->next;
        }
    }

    /* Commit only after validating the table and reserving every new method. */
    for(size_t i=0;i<n;i++) {
        const som_binding *b=spec+i;
        Obj k=targets[i];
        Method *m=method_in(k,b->class_side,b->selector);
        if(!m) {
            m=pending;
            pending=pending->next;
            m->side=b->class_side;
            m->count=b->arity;
            m->primitive=1;
            m->next=k->u.type.methods;
            k->u.type.methods=m;
        }
        m->fn=b->invoke;
        m->ctx=b->context;
    }
    ok=1;
 done:
    if(!ok) while(v->heap!=checkpoint) release(v,&v->heap);
    free(targets);
    return ok;
}
