#ifdef SOM_JIT
#include "som_jit.h"
#endif
#include "som_sdk.h"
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

#define ARGS 32
#define SAME(a,b) (strcmp((a),(b))==0)
typedef som_value Obj;
typedef struct Node Node;
typedef struct Env Env;
typedef struct Method Method;
typedef struct Slot Slot;
struct Slot { const char *name; Obj value; Slot *next; };
struct Method {
#ifdef SOM_JIT
    size_t calls,cost; int tried; som_jit_code *native; Method *linked;
#endif
    const char *name;
    int side, primitive;
    size_t count;
    Node *body;
    som_primitive fn;
    void *ctx;
    Method *next;
};
struct som_object {
    som_vm *vm;
    som_kind kind;
    Obj cls;
    Slot *fields;
    union {
        int64_t i;
        double d;
        const char *str;
        struct { size_t n; Obj *items; } array;
        struct { Env *outer; Node *node; } block;
        struct { const char *name; Obj parent; Slot *layout; Method *methods; } type;
    } u;
};
struct Env {
    Env *outer, *home;
    Obj self, owner;
    Slot *locals;
    size_t epoch;
    int live, side;
};
typedef union Arena Arena;
union Arena { max_align_t align; struct { Arena *next; size_t used, cap; } chunk; };
struct som_vm {
#ifdef SOM_JIT
    size_t threshold; Method *compiled; som_jit_stats stats;
#endif
    som_config conf;
    Arena *heap;
    size_t used, fuel, depth, epoch, line;
    Slot *globals, *symbols;
    Obj types[SOM_INSTANCE+1], nil, yes, no, system, root;
    Env *returning;
    Obj result;
    char error[256];
    jmp_buf trap;
    int busy;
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
static void *reserve(som_vm *v,size_t n) {
    const size_t a=_Alignof(max_align_t);
    if(n>SIZE_MAX-a) return NULL;
    n=(n+a-1)/a*a;
    Arena *b=v->heap;
    if(!b || n>b->chunk.cap-b->chunk.used) {
        size_t left=v->conf.heap_bytes-v->used;
        if(left<sizeof *b || n>left-sizeof *b) return NULL;
        size_t cap=n>8192?n:8192;
        if(cap>left-sizeof *b) cap=left-sizeof *b;
        b=calloc(1,sizeof *b+cap);
        if(!b) return NULL;
        b->chunk.next=v->heap;
        b->chunk.cap=cap;
        v->heap=b;
        v->used+=sizeof *b+cap;
    }
    void *p=(char *)(b+1)+b->chunk.used;
    b->chunk.used+=n;
    return p;
}
static void *alloc_vm(som_vm *v,size_t n) {
    void *p=reserve(v,n);
    if(!p) stop(v,"heap budget exhausted");
    return p;
}
static char *copy(som_vm *v,const char *s,size_t n) {
    char *r=alloc_vm(v,n+1);
    memcpy(r,s,n);
    r[n]=0;
    return r;
}
static Obj make(som_vm *v,som_kind kind) {
    Obj x=alloc_vm(v,sizeof *x);
    x->vm=v; x->kind=kind; x->cls=v->types[kind];
    return x;
}
static Slot *find(Slot *s,const char *name) {
    while(s&&!SAME(s->name,name)) s=s->next;
    return s;
}
static void bind(som_vm *v,Slot **head,const char *name,Obj x) {
    Slot *s=alloc_vm(v,sizeof *s);
    s->name=name; s->value=x; s->next=*head; *head=s;
}
static Obj klass(som_vm *v,const char *name,Obj parent) {
    Obj k=make(v,SOM_CLASS);
    k->u.type.name=name; k->u.type.parent=parent;
    return k;
}
static Obj instance(som_vm *v,Obj k) {
    Obj x=make(v,SOM_INSTANCE);
    x->cls=k;
    for(;k;k=k->u.type.parent)
        for(Slot *s=k->u.type.layout;s;s=s->next) bind(v,&x->fields,s->name,v->nil);
    return x;
}
static int output(void *ctx,const char *s,size_t n) {
    (void)ctx;
    return fwrite(s,1,n,stdout)==n;
}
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
    while(v->heap) {
        Arena *b=v->heap;
        v->heap=b->chunk.next; free(b);
    }
    free(v);
}
static int bootstrap(som_vm *v) {
    if(setjmp(v->trap)) return 0;
    const char *names[]={"","Nil","Boolean","Integer","Double","String","Symbol","Array","Block","Class","Object"};
    Obj object=klass(v,"Object",NULL);
    v->types[SOM_INSTANCE]=object;
    for(int i=1;i<SOM_INSTANCE;i++) v->types[i]=klass(v,names[i],object);
    for(int i=1;i<=SOM_INSTANCE;i++) {
        v->types[i]->cls=v->types[SOM_CLASS];
        bind(v,&v->globals,names[i],v->types[i]);
    }
    v->nil=make(v,SOM_NIL);
    v->yes=make(v,SOM_BOOLEAN); v->yes->u.i=1;
    v->no=make(v,SOM_BOOLEAN);
    v->root=instance(v,object);
    Obj sys=klass(v,"System",object);
    v->system=instance(v,sys);
    bind(v,&v->globals,"System",sys);
    bind(v,&v->globals,"system",v->system);
    bind(v,&v->globals,"true",v->yes);
    bind(v,&v->globals,"false",v->no);
    bind(v,&v->globals,"nil",v->nil);
    return 1;
}
som_vm *som_create(const som_config *config) {
    som_config c=config?*config:som_defaults();
    if(c.version!=SOM_ABI_VERSION||!c.depth||c.depth>512||!c.steps||!c.write) return NULL;
    som_vm *v=calloc(1,sizeof *v);
    if(v) {
        v->conf=c;
        if(!bootstrap(v)) { som_destroy(v); return NULL; }
    }
    return v;
}
const char *som_error(const som_vm *v) { return v?v->error:"invalid VM"; }
size_t som_used(const som_vm *v) { return v?v->used:0; }
som_kind som_type(Obj x) { return x?x->kind:SOM_INVALID; }
Obj som_nil(som_vm *v) { return v?v->nil:NULL; }
Obj som_bool(som_vm *v,int b) { return v?(b?v->yes:v->no):NULL; }
Obj som_fail(som_vm *v,const char *s) { if(v) message(v,"%s",s?s:"primitive failed"); return NULL; }
static Obj external(som_vm *v,som_kind k) {
    if(!v) return NULL;
    Obj x=reserve(v,sizeof *x);
    if(!x) return som_fail(v,"heap budget exhausted");
    x->vm=v; x->kind=k; x->cls=v->types[k]; return x;
}
Obj som_int(som_vm *v,int64_t n) { Obj x=external(v,SOM_INTEGER); if(x) x->u.i=n; return x; }
Obj som_double(som_vm *v,double n) { Obj x=external(v,SOM_DOUBLE); if(x) x->u.d=n; return x; }
Obj som_string(som_vm *v,const char *s) {
    if(!v||!s) return NULL;
    Obj x=external(v,SOM_STRING);
    if(!x) return NULL;
    size_t n=strlen(s)+1;
    char *p=reserve(v,n);
    if(!p) return som_fail(v,"heap budget exhausted");
    x->u.str=memcpy(p,s,n); return x;
}
int som_get_int(Obj x,int64_t *n) { if(!n||som_type(x)!=SOM_INTEGER) return 0; *n=x->u.i; return 1; }
int som_get_double(Obj x,double *n) { if(!n||som_type(x)!=SOM_DOUBLE) return 0; *n=x->u.d; return 1; }
const char *som_get_string(Obj x) { return x&&(x->kind==SOM_STRING||x->kind==SOM_SYMBOL)?x->u.str:NULL; }
Obj som_array(som_vm *v,size_t n) {
    if(!v||n>SIZE_MAX/sizeof(Obj)) return som_fail(v,"invalid array length");
    Obj x=external(v,SOM_ARRAY);
    if(!x) return NULL;
    Obj *p=reserve(v,n*sizeof *p);
    if(!p) return som_fail(v,"heap budget exhausted");
    for(size_t i=0;i<n;i++) p[i]=v->nil;
    x->u.array.n=n; x->u.array.items=p; return x;
}
size_t som_length(Obj x) { return som_type(x)==SOM_ARRAY?x->u.array.n:0; }
Obj som_at(Obj x,size_t i) { return i&&i<=som_length(x)?x->u.array.items[i-1]:NULL; }
int som_put(Obj x,size_t i,Obj y) {
    if(!som_at(x,i)||!y||y->vm!=x->vm) return 0;
    x->u.array.items[i-1]=y; return 1;
}
Obj som_global(som_vm *v,const char *name) {
    Slot *s=v&&name?find(v->globals,name):NULL;
    return s?s->value:NULL;
}
const char *som_class_name(Obj x) { return x?x->cls->u.type.name:NULL; }
Obj som_field(Obj x,const char *name) {
    Slot *s=x&&name?find(x->fields,name):NULL;
    return s?s->value:NULL;
}
int som_set_field(Obj x,const char *name,Obj value) {
    Slot *s=x&&name?find(x->fields,name):NULL;
    if(!s||!value||value->vm!=x->vm) return 0;
    s->value=value; return 1;
}

/* Recursive descent parser. A send's arguments form a linked list. */
enum { ID=256, KEY, OP, STR, NUM, ASSIGN, SIDE };
typedef struct { int kind; char *text; size_t line; const char *start; } Token;
typedef struct { som_vm *v; const char *p; size_t line; Token t,next; } Parser;
enum { LITERAL, VARIABLE, STORE, SEND, RETURN, BODY, BLOCK, ARRAY };
struct Node {
    int op;
    size_t line,count;
    const char *name;
    Obj value;
    Node *next,*left,*args;
    Slot *vars;
};
static int operator_char(char c) { return c&&strchr("~&|*/\\+=><,@%-",c)!=NULL; }
static Token lex(Parser *p) {
    som_vm *v=p->v;
    const char *s=p->p;
    for(;;) {
        while(isspace((unsigned char)*s)) if(*s++=='\n') p->line++;
        if(*s!='"') break;
        s++;
        while(*s&&*s!='"') if(*s++=='\n') p->line++;
        if(!*s) stop(v,"unterminated comment");
        s++;
    }
    Token t={0,NULL,p->line,s};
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
        while(*s&&*s!='\'') {
            if(*s=='\\'&&s[1]) s++;
            if(*s++=='\n') p->line++;
        }
        if(!*s) stop(v,"unterminated string");
        char *d=t.text=copy(v,start,(size_t)(s-start));
        while(start<s) {
            char c=*start++;
            if(c=='\\') {
                c=*start++;
                if(c=='n') c='\n';
                else if(c=='t') c='\t';
                else if(c=='r') c='\r';
                else if(c!='\\'&&c!='\'') stop(v,"unsupported escape");
            }
            *d++=c;
        }
        *d=0; p->p=s+1; return t;
    } else if(*s==':'&&s[1]=='=') { t.kind=ASSIGN; s+=2; }
    else if(operator_char(*s)) {
        t.kind=OP; while(operator_char(*s)) s++;
        if(s-start>=4&&!strncmp(start,"----",4)) t.kind=SIDE;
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
    Node *n=alloc_vm(p->v,sizeof *n);
    n->op=op; n->line=p->t.line; return n;
}
static void declare(Parser *p,Slot **vars,const char *name) {
    if(find(*vars,name)||SAME(name,"self")||SAME(name,"super")) stop(p->v,"invalid declaration '%s'",name);
    Slot **tail=vars;
    while(*tail) tail=&(*tail)->next;
    bind(p->v,tail,name,p->v->nil);
}
static void locals(Parser *p,Slot **vars) {
    if(!isop(p,"|")) return;
    advance(p);
    while(p->t.kind==ID) declare(p,vars,need(p,ID,"variable"));
    if(!isop(p,"|")) stop(p->v,"expected closing |");
    advance(p);
}
static Node *expression(Parser *);
static void sequence(Parser *p,Node *b,int end) {
    locals(p,&b->vars);
    Node **tail=&b->left;
    while(p->t.kind!=end) {
        Node *n;
        if(accept(p,'^')) {
            n=node(p,RETURN); n->left=expression(p);
            accept(p,'.'); *tail=n; break;
        }
        n=expression(p); *tail=n; tail=&n->next;
        if(!accept(p,'.')) break;
    }
    need(p,end,end==']'?"']'":end==')'?"')'":"end of input");
}
static Obj symbol(som_vm *v,const char *s) {
    Slot *slot=find(v->symbols,s);
    if(slot) return slot->value;
    Obj x=make(v,SOM_SYMBOL);
    x->u.str=copy(v,s,strlen(s));
    bind(v,&v->symbols,x->u.str,x); return x;
}
static void part(Parser *p,char *buf,size_t *len) {
    size_t n=strlen(p->t.text);
    if(n>255-*len) stop(p->v,"selector too long");
    memcpy(buf+*len,p->t.text,n+1); *len+=n; advance(p);
}
static Node *primary(Parser *p,int literal) {
    som_vm *v=p->v; Node *n=node(p,LITERAL);
    if(!literal&&accept(p,'(')) {
        n=expression(p); need(p,')',"')'"); return n;
    }
    if(!literal&&accept(p,'[')) {
        n->op=BLOCK;
        while(accept(p,':')) {
            if(++n->count>ARGS) stop(v,"too many parameters");
            declare(p,&n->vars,need(p,ID,"block parameter"));
        }
        if(n->count) {
            if(!isop(p,"|")) stop(v,"expected | after block parameters");
            advance(p);
        }
        sequence(p,n,']');
    } else if(!literal&&p->t.kind==ID) {
        n->op=VARIABLE; n->name=need(p,ID,"name");
    } else if(p->t.kind==STR) {
        n->value=make(v,SOM_STRING); n->value->u.str=need(p,STR,"string");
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
            n->value=symbol(v,p->t.text); advance(p);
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
            if(errno||i>(uintmax_t)INT64_MAX+(unsigned)neg) stop(v,"integer out of range");
            n->value=make(v,SOM_INTEGER);
            n->value->u.i=i>(uintmax_t)INT64_MAX?INT64_MIN:neg?-(int64_t)i:(int64_t)i;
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
static Node *expression(Parser *p) {
    enter(p->v); Node *x;
    if(p->t.kind==ID&&p->next.kind==ASSIGN) {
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
static Obj parse_class(Parser *p) {
    som_vm *v=p->v;
    const char *name=need(p,ID,"class name");
    if(som_global(v,name)) stop(v,"duplicate global %s",name);
    if(!isop(p,"=")) stop(v,"expected '='");
    advance(p);
    Obj parent=v->types[SOM_INSTANCE];
    if(p->t.kind==ID) {
        char *base=need(p,ID,"superclass");
        parent=som_global(v,base);
        if(som_type(parent)!=SOM_CLASS) stop(v,"unknown superclass %s",base);
    }
    Obj k=klass(v,name,parent);
    need(p,'(',"class body");
    int side=0;
    for(Slot *field=parent->fields;field;field=field->next)
        bind(v,&k->fields,field->name,v->nil);
    locals(p,&k->u.type.layout);
    for(Slot *field=k->u.type.layout;field;field=field->next)
        for(Obj base=parent;base;base=base->u.type.parent)
            if(find(base->u.type.layout,field->name)) stop(v,"duplicate inherited field %s",field->name);
    while(!accept(p,')')) {
        if(!side&&accept(p,SIDE)) { side=1; locals(p,&k->fields); continue; }
        Method *m=alloc_vm(v,sizeof *m);
        m->side=side; Node *b=m->body=node(p,BODY);
        if(p->t.kind==KEY) {
            char buf[256]; size_t len=0;
            while(p->t.kind==KEY) {
                if(++m->count>ARGS) stop(v,"too many parameters");
                part(p,buf,&len); declare(p,&b->vars,need(p,ID,"parameter"));
            }
            m->name=copy(v,buf,len);
        } else if(p->t.kind==OP) {
            m->name=need(p,OP,"operator"); m->count=1;
            declare(p,&b->vars,need(p,ID,"parameter"));
        } else m->name=need(p,ID,"selector");
        if(method_in(k,side,m->name)) stop(v,"duplicate method %s",m->name);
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
static Obj evaluate(som_vm *,Env *,Node *);
static Obj run_body(som_vm *v,Env *e,Node *b,size_t n,const Obj *args) {
    size_t i=0;
    for(Slot *s=b->vars;s;s=s->next) {
        bind(v,&e->locals,s->name,i<n?args[i]:v->nil); i++;
    }
    Obj last=v->nil;
    for(Node *x=b->left;x&&!v->returning;x=x->next) last=evaluate(v,e,x);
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
        if(!o) stop(v,"unknown variable %s",x->name);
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
        Obj o=make(v,SOM_BLOCK); o->u.block.outer=e; o->u.block.node=x; return o;
    }
    case ARRAY: {
        Obj a=som_array(v,x->count);
        if(!a) stop(v,"array allocation failed");
        size_t i=0;
        for(Node *item=x->args;item;item=item->next) a->u.array.items[i++]=evaluate(v,e,item);
        return a;
    }
    case RETURN: {
        Obj r=evaluate(v,e,x->left);
        if(!v->returning) {
            if(!e->home->live||e->home->epoch!=v->epoch) stop(v,"escaped block cannot return");
            v->returning=e->home; v->result=r;
        }
        return r;
    }
    case SEND: {
        Obj recv=evaluate(v,e,x->left),args[ARGS];
        if(v->returning) return v->nil;
        size_t i=0;
        for(Node *a=x->args;a;a=a->next) {
            args[i++]=evaluate(v,e,a);
            if(v->returning) return v->nil;
        }
        Obj start=NULL;
        if(x->left->op==VARIABLE&&SAME(x->left->name,"super")) {
            if(!e->owner||!(start=e->owner->u.type.parent)) stop(v,"no superclass");
        }
        v->line=x->line;
        return dispatch(v,recv,start,x->name,i,args);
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
    Env *e=alloc_vm(v,sizeof *e),*outer=b->u.block.outer;
    e->outer=outer; e->home=outer->home; e->self=outer->self;
    e->owner=outer->owner; e->side=outer->side;
    Obj r=run_body(v,e,b->u.block.node,n,args);
    v->depth--; return r;
}
static Obj force(som_vm *v,Obj x) { return x->kind==SOM_BLOCK?invoke(v,x,0,NULL):x; }
static Obj integer(som_vm *v,int64_t i) { Obj o=make(v,SOM_INTEGER); o->u.i=i; return o; }
static Obj real(som_vm *v,double d) { Obj o=make(v,SOM_DOUBLE); o->u.d=d; return o; }
static Obj text(som_vm *v,const char *s) {
    Obj x=make(v,SOM_STRING); x->u.str=copy(v,s,strlen(s)); return x;
}
static int numeric(Obj o) { return o->kind==SOM_INTEGER||o->kind==SOM_DOUBLE; }
static int64_t number(som_vm *v,Obj o) {
    if(o->kind!=SOM_INTEGER) stop(v,"expected Integer");
    return o->u.i;
}
static const char *display(som_vm *v,Obj x) {
    char buf[64];
    switch(x->kind) {
    case SOM_NIL: return "nil";
    case SOM_BOOLEAN: return x==v->yes?"true":"false";
    case SOM_INTEGER: snprintf(buf,sizeof buf,"%" PRId64,x->u.i); break;
    case SOM_DOUBLE: snprintf(buf,sizeof buf,"%.17g",x->u.d); break;
    case SOM_STRING: case SOM_SYMBOL: return x->u.str;
    case SOM_CLASS: return x->u.type.name;
    default: return som_class_name(x);
    }
    return copy(v,buf,strlen(buf));
}
static Obj arithmetic(som_vm *v,Obj x,const char *s,Obj y) {
    long double a=x->kind==SOM_INTEGER?(long double)x->u.i:x->u.d;
    long double b=y->kind==SOM_INTEGER?(long double)y->u.i:y->u.d;
    if(SAME(s,"<")) return som_bool(v,a<b);
    if(SAME(s,">")) return som_bool(v,a>b);
    if(SAME(s,"<=")) return som_bool(v,a<=b);
    if(SAME(s,">=")) return som_bool(v,a>=b);
    if(SAME(s,"=")) return som_bool(v,a==b);
    if(SAME(s,"<>")||SAME(s,"~=")) return som_bool(v,a!=b);
    if(x->kind==SOM_INTEGER&&y->kind==SOM_INTEGER&&!SAME(s,"//")) {
        int64_t l=x->u.i,r=y->u.i;
        if(SAME(s,"+")) {
            if((r>0&&l>INT64_MAX-r)||(r<0&&l<INT64_MIN-r)) stop(v,"integer overflow");
            return integer(v,l+r);
        }
        if(SAME(s,"-")) {
            if((r<0&&l>INT64_MAX+r)||(r>0&&l<INT64_MIN+r)) stop(v,"integer overflow");
            return integer(v,l-r);
        }
        if(SAME(s,"*")) {
            if(l>0?(r>0?l>INT64_MAX/r:r<INT64_MIN/l):
               l<0&&(r>0?l<INT64_MIN/r:r<0&&l<INT64_MAX/r)) stop(v,"integer overflow");
            return integer(v,l*r);
        }
        if(SAME(s,"/")||SAME(s,"%")||SAME(s,"rem:")) {
            if(!r) stop(v,"division by zero");
            if(l==INT64_MIN&&r==-1) {
                if(SAME(s,"/")) stop(v,"integer overflow");
                return integer(v,0);
            }
            if(SAME(s,"/")) return integer(v,l/r);
            int64_t rem=l%r;
            if(SAME(s,"%")&&rem&&((r<0)!=(rem<0))) rem+=r;
            return integer(v,rem);
        }
        if(SAME(s,"&")) return integer(v,l&r);
        if(SAME(s,"bitXor:")) return integer(v,l^r);
    }
    if(SAME(s,"+")) return real(v,(double)(a+b));
    if(SAME(s,"-")) return real(v,(double)(a-b));
    if(SAME(s,"*")) return real(v,(double)(a*b));
    if(SAME(s,"/")||SAME(s,"//")) {
        if(!b) stop(v,"division by zero");
        return real(v,(double)(a/b));
    }
    return NULL;
}
static Obj builtin(som_vm *v,Obj x,const char *s,size_t n,const Obj *a) {
#define IS(sel,arity) (n==(arity)&&SAME(s,sel))
    Obj y=n?a[0]:v->nil;
    if(IS("class",0)) return x->cls;
    if(IS("yourself",0)) return x;
    if(IS("isNil",0)) return som_bool(v,x==v->nil);
    if(IS("notNil",0)) return som_bool(v,x!=v->nil);
    if(IS("==",1)) return som_bool(v,x==y||(x->kind==SOM_INTEGER&&y->kind==SOM_INTEGER&&x->u.i==y->u.i));
    if(IS("asString",0)) return text(v,display(v,x));
    if(IS("print",0)||IS("println",0)||(x==v->system&&(IS("printString:",1)||IS("printNewline",0)))) {
        const char *str=IS("printNewline",0)?"":display(v,n?y:x);
        if(!v->conf.write(v->conf.context,str,strlen(str))||
          ((SAME(s,"println")||SAME(s,"printNewline"))&&!v->conf.write(v->conf.context,"\n",1))) stop(v,"write failed");
        return x;
    }
    if(x->kind==SOM_CLASS) {
        if(IS("name",0)) return symbol(v,x->u.type.name);
        if(IS("superclass",0)) return x->u.type.parent?x->u.type.parent:v->nil;
        if(IS("new",0)) return instance(v,x);
        if(x==v->types[SOM_ARRAY]&&IS("new:",1)) {
            int64_t len=number(v,y);
            if(len<0||(uint64_t)len>SIZE_MAX) stop(v,"invalid array length");
            return som_array(v,(size_t)len);
        }
    }
    if(x->kind==SOM_BOOLEAN) {
        int b=x==v->yes;
        if(IS("not",0)) return som_bool(v,!b);
        if(IS("ifTrue:",1)) return b?force(v,y):v->nil;
        if(IS("ifFalse:",1)) return b?v->nil:force(v,y);
        if(IS("ifTrue:ifFalse:",2)) return force(v,a[b?0:1]);
        if(IS("ifFalse:ifTrue:",2)) return force(v,a[b?1:0]);
        if(IS("and:",1)) return b?force(v,y):x;
        if(IS("or:",1)) return b?x:force(v,y);
    }
    if(x->kind==SOM_BLOCK) {
        if(IS("value",0)||IS("value:",1)||IS("value:with:",2)||IS("value:with:with:",3))
            return invoke(v,x,n,a);
        if(IS("whileTrue:",1)||IS("whileFalse:",1)) {
            while(!v->returning) {
                Obj cond=invoke(v,x,0,NULL);
                if(v->returning) break;
                if(cond->kind!=SOM_BOOLEAN) stop(v,"expected Boolean");
                if((cond==v->yes)!=SAME(s,"whileTrue:")) break;
                invoke(v,y,0,NULL);
            }
            return v->nil;
        }
    }
    if(numeric(x)) {
        if(n==1&&numeric(y)) {
            Obj r=arithmetic(v,x,s,y);
            if(r) return r;
        }
        if(IS("sqrt",0)) return real(v,sqrt(x->kind==SOM_INTEGER?(double)x->u.i:x->u.d));
        if(x->kind==SOM_INTEGER&&IS("timesRepeat:",1)) {
            for(int64_t i=0;i<x->u.i&&!v->returning;i++) invoke(v,y,0,NULL);
            return x;
        }
        if(x->kind==SOM_INTEGER&&IS("to:do:",2)) {
            int64_t last=number(v,y);
            for(int64_t i=x->u.i;i<=last&&!v->returning;i++) {
                Obj item=integer(v,i); invoke(v,a[1],1,&item);
                if(i==last) break;
            }
            return x;
        }
    }
    if(x->kind==SOM_ARRAY) {
        if(IS("length",0)||IS("size",0)) return integer(v,(int64_t)som_length(x));
        if(IS("at:",1)||IS("at:put:",2)) {
            int64_t i=number(v,y);
            if(i<1||(uint64_t)i>som_length(x)) stop(v,"array index out of bounds");
            if(n==2) { som_put(x,(size_t)i,a[1]); return x; }
            return som_at(x,(size_t)i);
        }
        if(IS("do:",1)||IS("collect:",1)) {
            Obj target=SAME(s,"collect:")?som_array(v,som_length(x)):x;
            if(!target) stop(v,"array allocation failed");
            for(size_t i=0;i<som_length(x)&&!v->returning;i++) {
                Obj item=x->u.array.items[i],r=invoke(v,y,1,&item);
                if(target!=x&&!v->returning) target->u.array.items[i]=r;
            }
            return target;
        }
    }
    if(som_get_string(x)) {
        const char *str=x->u.str;
        if(IS("length",0)) return integer(v,(int64_t)strlen(str));
        if(IS("asSymbol",0)) return symbol(v,str);
        if((IS("concatenate:",1)||IS(",",1))&&som_get_string(y)) {
            size_t l=strlen(str),r=strlen(y->u.str);
            if(l>SIZE_MAX-r-1) stop(v,"string too large");
            char *buf=alloc_vm(v,l+r+1);
            memcpy(buf,str,l); memcpy(buf+l,y->u.str,r+1);
            Obj o=make(v,SOM_STRING); o->u.str=buf; return o;
        }
        if(IS("primSubstringFrom:to:",2)||IS("substringFrom:to:",2)) {
            int64_t lo=number(v,y),hi=number(v,a[1]);
            if(lo<1||hi<lo-1||(uint64_t)hi>strlen(str)) stop(v,"invalid substring bounds");
            Obj o=make(v,SOM_STRING); o->u.str=copy(v,str+(lo-1),(size_t)(hi-lo+1)); return o;
        }
    }
    if(IS("=",1)||IS("<>",1)||IS("~=",1)) {
        int eq=x==y||(som_get_string(x)&&x->kind==y->kind&&SAME(x->u.str,y->u.str));
        return som_bool(v,SAME(s,"=")?eq:!eq);
    }
    if(x==v->system&&(IS("global:",1)||IS("hasGlobal:",1))&&som_get_string(y)) {
        Obj g=som_global(v,y->u.str);
        if(SAME(s,"hasGlobal:")) return som_bool(v,g!=NULL);
        return g?g:v->nil;
    }
    if(IS("perform:withArguments:",2)&&y->kind==SOM_SYMBOL&&a[1]->kind==SOM_ARRAY) {
        size_t count=som_length(a[1]);
        if(count>ARGS) stop(v,"too many arguments");
        return dispatch(v,x,NULL,y->u.str,count,a[1]->u.array.items);
    }
    if(IS("perform:",1)&&y->kind==SOM_SYMBOL) return dispatch(v,x,NULL,y->u.str,0,NULL);
    stop(v,"%s does not understand %s (%zu arguments)",som_class_name(x),s,n);
#undef IS
}


#ifdef SOM_JIT
#include "tier.h"
#endif
static Obj dispatch(som_vm *v,Obj x,Obj start,const char *s,size_t n,const Obj *args) {
    enter(v);
    int side=x->kind==SOM_CLASS;
    Obj k=start?start:side?x:x->cls;
    Method *m=NULL;
    for(;k;k=k->u.type.parent) if((m=method_in(k,side,s))) break;
    Obj r;
    if(!m) r=builtin(v,x,s,n,args);
    else {
        if(n!=m->count) stop(v,"wrong argument count for %s",s);
        if(m->primitive) {
            if(!m->fn) stop(v,"unbound primitive %s",s);
            r=m->fn(v,x,n,args,m->ctx);
#ifdef SOM_JIT
        } else if(v->threshold && (r=try_native(v,m,args))!=NULL) {
            /* Complete native result. */
#endif
        } else {
            Env *e=alloc_vm(v,sizeof *e);
            e->home=e; e->live=1; e->epoch=v->epoch;
            e->owner=k; e->self=x; e->side=side;
            run_body(v,e,m->body,n,args);
            e->live=0; r=x;
            if(v->returning==e) { v->returning=NULL; r=v->result; }
        }
    }
    if(!r||r->vm!=v) stop(v,"%s",*v->error?v->error:"invalid primitive result");
    v->depth--; return r;
}
static Obj execute(som_vm *v,int mode,const char *src,Obj recv,size_t n,const Obj *a) {
    if(!v||v->busy) return NULL;
    v->line=1; v->depth=0; v->fuel=v->conf.steps; v->epoch++;
    v->returning=NULL; v->error[0]=0; v->busy=1;
    if(setjmp(v->trap)) { v->busy=0; return NULL; }
    if(!src) stop(v,"null input");
    Obj r;
    if(mode==2) {
        if(!recv||recv->vm!=v||n>ARGS||(n&&!a)) stop(v,"invalid send");
        for(size_t i=0;i<n;i++) if(!a[i]||a[i]->vm!=v) stop(v,"invalid argument");
        r=dispatch(v,recv,NULL,src,n,a);
    } else {
        Parser p={.v=v,.p=src,.line=1};
        p.next=lex(&p); advance(&p);
        if(mode==1) r=parse_class(&p);
        else {
            Node *body=node(&p,BODY);
            sequence(&p,body,0);
            Env *e=alloc_vm(v,sizeof *e);
            e->self=v->root; e->home=e; e->live=1; e->epoch=v->epoch;
            r=run_body(v,e,body,0,NULL); e->live=0;
            if(v->returning==e) r=v->result;
        }
    }
    v->busy=0; v->returning=NULL; return r;
}
Obj som_load(som_vm *v,const char *src) { return execute(v,1,src,NULL,0,NULL); }
Obj som_eval(som_vm *v,const char *src) { return execute(v,0,src,NULL,0,NULL); }
Obj som_send(som_vm *v,Obj x,const char *s,size_t n,const Obj *a) { return execute(v,2,s,x,n,a); }

int som_install(som_vm *v,uint32_t version,const som_binding *spec,size_t n) {
    if(!v||v->busy) return 0;
    if(version!=SOM_ABI_VERSION||(!spec&&n)||n>4096) {
        message(v,"invalid SDK version or table"); return 0;
    }
    v->error[0]=0; v->line=0;
    if(setjmp(v->trap)) return 0;
    /* Stage the complete table before publishing any changes. */
    Method **pending=alloc_vm(v,(n+1)*sizeof *pending);
    for(size_t i=0;i<n;i++) {
        const som_binding *b=spec+i;
        Obj k=som_global(v,b->class_name);
        if(som_type(k)!=SOM_CLASS||!b->selector||!*b->selector||
           !b->invoke||b->arity>ARGS||(b->class_side!=0&&b->class_side!=1))
            stop(v,"invalid native binding at %zu",i);
        Method *old=method_in(k,b->class_side,b->selector);
        if(old&&(!old->primitive||old->fn||old->count!=b->arity))
            stop(v,"conflicting native binding %s",b->selector);
        for(size_t j=0;j<i;j++)
            if(SAME(b->class_name,spec[j].class_name)&&b->class_side==spec[j].class_side&&
               SAME(b->selector,spec[j].selector)) stop(v,"duplicate native binding");
        Method *m=pending[i]=alloc_vm(v,sizeof *m);
        m->name=copy(v,b->selector,strlen(b->selector)); m->side=b->class_side;
        m->count=b->arity; m->primitive=1; m->fn=b->invoke; m->ctx=b->context;
    }
    for(size_t i=0;i<n;i++) {
        Obj k=som_global(v,spec[i].class_name);
        pending[i]->next=k->u.type.methods; k->u.type.methods=pending[i];
    }
    return 1;
}
