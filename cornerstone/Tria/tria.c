#include "tria_embed.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum op { LIT, SET, ANY, REF, SEQ, ALT, MANY, SOME, OPT, NOT, PEEK, RULE };
struct tr_expr {
    enum op op;
    tr_grammar *owner;
    tr_expr *a, *b, *next;
    size_t pos;
    unsigned char bits[32];
    char text[];
};
struct tr_grammar {
    tr_expr *pool, *first;
    const char *src;
    size_t pos;
    int ready;
    tr_error err;
};

static void report(tr_error *e, const char *s, size_t p, const char *msg) {
    if (!e) return;
    e->offset=p;
    e->line=e->column=1;
    for (size_t i=0; s && i<p; i++) {
        if (s[i]=='\n') { e->line++; e->column=1; }
        else e->column++;
    }
    snprintf(e->message,sizeof e->message,"%s",msg);
}

tr_grammar *tr_new(void) { return calloc(1,sizeof(tr_grammar)); }
void tr_free(tr_grammar *g) {
    if (!g) return;
    while (g->pool) {
        tr_expr *x=g->pool;
        g->pool=x->next;
        free(x);
    }
    free(g);
}

static tr_expr *bad(tr_grammar *g, const char *msg) {
    if (g && !g->ready && !g->err.line) report(&g->err,g->src,g->pos,msg);
    return NULL;
}
static tr_expr *make(tr_grammar *g, enum op op, tr_expr *a, tr_expr *b, const char *s) {
    if (!g || g->ready || g->err.line) return NULL;
    if (!s || (op>=SEQ && (!a || a->owner!=g)) ||
        ((op==SEQ || op==ALT) && (!b || b->owner!=g)))
        return bad(g,"invalid expression or grammar ownership");
    tr_expr *x=calloc(1,sizeof *x+strlen(s)+1);
    if (!x) return bad(g,"out of memory");
    x->op=op; x->a=a; x->b=b; x->owner=g; x->pos=g->pos;
    strcpy(x->text,s);
    x->next=g->pool;
    return g->pool=x;
}
tr_expr *tr_lit(tr_grammar *g,const char *s) { return make(g,LIT,NULL,NULL,s); }
tr_expr *tr_ref(tr_grammar *g,const char *s) { return make(g,REF,NULL,NULL,s); }
tr_expr *tr_any(tr_grammar *g) { return make(g,ANY,NULL,NULL,"."); }
tr_expr *tr_seq(tr_grammar *g,tr_expr *a,tr_expr *b) { return make(g,SEQ,a,b,""); }
tr_expr *tr_alt(tr_grammar *g,tr_expr *a,tr_expr *b) { return make(g,ALT,a,b,""); }
#define UNARY(fn,kind) tr_expr *fn(tr_grammar *g,tr_expr *a) { return make(g,kind,a,NULL,""); }
UNARY(tr_many,MANY)
UNARY(tr_some,SOME)
UNARY(tr_opt,OPT)
UNARY(tr_not,NOT)
UNARY(tr_peek,PEEK)

static unsigned byte(const char **s) {
    unsigned c=(unsigned char)*(*s)++;
    if (c!='\\') return c;
    c=(unsigned char)**s;
    if (c) (*s)++;
    return c=='n'?'\n':c=='r'?'\r':c=='t'?'\t':c;
}
tr_expr *tr_set(tr_grammar *g,const char *s) {
    tr_expr *x=make(g,SET,NULL,NULL,s);
    if (!x) return NULL;
    int neg=*s=='^';
    s+=neg;
    if (!*s) return bad(g,"empty byte class");
    while (*s) {
        unsigned lo=byte(&s),hi=lo;
        if (*s=='-' && s[1]) { s++; hi=byte(&s); }
        if (!lo || hi<lo) return bad(g,"invalid byte range");
        for (unsigned i=lo;i<=hi;i++) x->bits[i/8]|=1u<<(i%8);
    }
    if (neg) for (int i=0;i<32;i++) x->bits[i]^=255;
    return x;
}
static tr_expr *find(const tr_grammar *g,const char *name) {
    for (tr_expr *x=g->pool;x;x=x->next)
        if (x->op==RULE && !strcmp(x->text,name)) return x;
    return NULL;
}
int tr_rule(tr_grammar *g,const char *name,tr_expr *body) {
    if (!g || g->ready) return 0;
    if (!name || !*name) {
        bad(g,"empty rule name");
        return 0;
    }
    if (find(g,name)) {
        char msg[160];
        snprintf(msg,sizeof msg,"duplicate rule %s",name);
        bad(g,msg);
        return 0;
    }
    tr_expr *x=make(g,RULE,body,NULL,name);
    if (!g->first) g->first=x;
    return x!=NULL;
}
int tr_finish(tr_grammar *g,tr_error *e) {
    if (!g) { report(e,NULL,0,"missing grammar"); return 0; }
    if (g->ready) return 1;
    if (!g->first) bad(g,"expected a rule");
    const tr_expr *missing=NULL;
    for (tr_expr *x=g->pool;x && !g->err.line;x=x->next) {
        if (x->op==REF && !(x->a=find(g,x->text)) &&
            (!missing || x->pos<=missing->pos))
            missing=x;
    }
    if (missing) {
        char msg[160];
        snprintf(msg,sizeof msg,"undefined rule %s",missing->text);
        report(&g->err,g->src,missing->pos,msg);
    }
    if (g->err.line) { if (e) *e=g->err; return 0; }
    g->src=NULL;
    return g->ready=1;
}

/* Grammar reader */
static char look(tr_grammar *g) {
    const char *s=g->src;
    while (s[g->pos]) {
        if (strchr(" \t\r\n",s[g->pos])) g->pos++;
        else if (s[g->pos]=='#') g->pos+=strcspn(s+g->pos,"\n");
        else break;
    }
    return s[g->pos];
}
static int eat(tr_grammar *g,char c) {
    if (look(g)!=c) return 0;
    g->pos++;
    return 1;
}
static int letter(char c) {
    return c=='_' || (c>='a' && c<='z') || (c>='A' && c<='Z');
}
static char *slice(tr_grammar *g,size_t start) {
    size_t n=g->pos-start;
    char *s=malloc(n+1);
    if (!s) { bad(g,"out of memory"); return NULL; }
    memcpy(s,g->src+start,n);
    s[n]=0;
    return s;
}
static char *ident(tr_grammar *g) {
    if (!letter(look(g))) { bad(g,"expected rule name"); return NULL; }
    size_t start=g->pos;
    char c;
    do { c=g->src[++g->pos]; } while (letter(c) || (c>='0' && c<='9'));
    return slice(g,start);
}
static tr_expr *choice(tr_grammar *,int);
static tr_expr *term(tr_grammar *g,int depth) {
    if (depth>128) return bad(g,"grammar nesting limit");
    char c=look(g);
    size_t start=g->pos;
    tr_expr *x=NULL;
    if (c=='!' || c=='&') {
        g->pos++;
        x=term(g,depth+1);
        return c=='!'?tr_not(g,x):tr_peek(g,x);
    }
    if (eat(g,'(')) {
        x=choice(g,depth+1);
        if (!eat(g,')')) return bad(g,"expected )");
    } else if (eat(g,'.')) x=tr_any(g);
    else if (c=='[' || c=='\'' || c=='"') {
        char stop=c=='['?']':c;
        size_t content=++g->pos;
        const char *s=g->src;
        while (s[g->pos] && s[g->pos]!=stop) {
            if (s[g->pos]=='\\' && s[g->pos+1]) g->pos++;
            g->pos++;
        }
        if (!s[g->pos]) {
            report(&g->err,s,start,c=='['?"unterminated byte class":"unterminated literal");
            return NULL;
        }
        char *raw=slice(g,content);
        if (!raw) return NULL;
        size_t end=g->pos+1;
        g->pos=start;
        if (c=='[') x=tr_set(g,raw);
        else {
            const char *p=raw;
            char *q=raw;
            while (*p) *q++=(char)byte(&p);
            *q=0;
            x=tr_lit(g,raw);
        }
        free(raw);
        g->pos=end;
    } else {
        if (!letter(c)) return bad(g,"expected a parsing expression");
        char *name=ident(g);
        if (!name) return NULL;
        x=tr_ref(g,name);
        if (x) x->pos=start;
        free(name);
    }
    if (eat(g,'*')) return tr_many(g,x);
    if (eat(g,'+')) return tr_some(g,x);
    if (eat(g,'?')) return tr_opt(g,x);
    return x;
}
static tr_expr *choice(tr_grammar *g,int depth) {
    tr_expr *all=NULL;
    do {
        tr_expr *seq=term(g,depth);
        while (seq) {
            char c=look(g);
            if (!c || strchr("|/);",c)) break;
            seq=tr_seq(g,seq,term(g,depth));
        }
        if (!seq) return NULL;
        all=all?tr_alt(g,all,seq):seq;
    } while (all && (eat(g,'|') || eat(g,'/')));
    return all;
}
tr_grammar *tr_compile(const char *src,tr_error *e) {
    if (!src) { report(e,NULL,0,"missing source"); return NULL; }
    tr_grammar *g=tr_new();
    if (!g) { report(e,NULL,0,"out of memory"); return NULL; }
    g->src=src;
    while (!g->err.line && look(g)) {
        size_t start=g->pos;
        char *name=ident(g);
        if (!name) break;
        if (!eat(g,'=')) {
            if (src[g->pos]=='<' && src[g->pos+1]=='-') g->pos+=2;
            else bad(g,"expected = or <-");
        }
        if (!g->err.line) {
            tr_expr *body=choice(g,0);
            if (!eat(g,';')) bad(g,"expected ;");
            else {
                size_t end=g->pos;
                g->pos=start;
                tr_rule(g,name,body);
                g->pos=end;
            }
        }
        free(name);
    }
    if (tr_finish(g,e)) return g;
    tr_free(g);
    return NULL;
}
tr_grammar *tr_file(const char *path,tr_error *e) {
    FILE *f=path?fopen(path,"rb"):NULL;
    if (!f) { report(e,NULL,0,"cannot open grammar"); return NULL; }
    char *s=NULL;
    size_t n=0,cap=0;
    tr_grammar *g=NULL;
    for (;;) {
        if (cap==n) {
            if (cap>((size_t)-1)/2) { report(e,NULL,0,"file too large"); break; }
            cap=cap?cap*2:4096;
            char *p=realloc(s,cap);
            if (!p) { report(e,NULL,0,"out of memory"); break; }
            s=p;
        }
        int c=fgetc(f);
        if (!c) { report(e,s,n,"NUL in grammar"); break; }
        if (c==EOF) {
            s[n]=0;
            if (ferror(f)) report(e,s,n,"read failed");
            else g=tr_compile(s,e);
            break;
        }
        s[n++]=(char)c;
    }
    fclose(f);
    free(s);
    return g;
}

/* Each failed expression restores both the input cursor and capture log. */
typedef struct frame {
    const tr_expr *rule;
    size_t pos;
    struct frame *prev;
} frame;
typedef struct {
    size_t pos, count;
    const tr_expr *items[6];
    int more;
} expectations;
typedef struct {
    const char *input, *fatal;
    const tr_expr *fatal_rule;
    size_t pos, capacity, fatal_pos, steps;
    unsigned lookahead;
    expectations expected;
    frame *active;
    tr_tree tree;
} parser;

static int stop(parser *p,const char *message,const tr_expr *rule) {
    p->fatal=message;
    p->fatal_pos=p->pos;
    p->fatal_rule=rule;
    return 0;
}

static void expect(expectations *e,size_t pos,const tr_expr *x) {
    if (pos<e->pos) return;
    if (pos>e->pos) {
        e->pos=pos;
        e->count=0;
        e->more=0;
    }
    const tr_expr *item=x->op==NOT?x->a:x;
    for (size_t i=0;i<e->count;i++) {
        const tr_expr *old=e->items[i];
        if (old->op!=x->op) continue;
        if (old->op==NOT) old=old->a;
        if (old==item || (item->op<=REF && old->op==item->op &&
                          !strcmp(old->text,item->text))) return;
    }
    if (e->count<sizeof e->items/sizeof e->items[0]) e->items[e->count++]=x;
    else e->more=1;
}

static int match(parser *p,const tr_expr *x,unsigned depth) {
    if (p->fatal) return 0;
    if (depth>512 || ++p->steps>10000000)
        return stop(p,"parser depth or work limit exceeded",NULL);
    size_t start=p->pos, mark=p->tree.count;
    unsigned c=(unsigned char)p->input[start];
    int ok=0;
    switch (x->op) {
    case RULE: {
        for (frame *f=p->active;f && f->pos==start;f=f->prev)
            if (f->rule==x) return stop(p,"left recursion",x);
        if (!p->lookahead) {
            if (mark==p->capacity) {
                size_t cap=mark?mark*2:16;
                tr_node *nodes=realloc(p->tree.nodes,cap*sizeof *nodes);
                if (!nodes) return stop(p,"out of memory",NULL);
                p->capacity=cap;
                p->tree.nodes=nodes;
            }
            p->tree.count++;
        }
        frame here={x,start,p->active};
        p->active=&here;
        ok=match(p,x->a,depth+1);
        p->active=here.prev;
        if (ok && !p->lookahead)
            p->tree.nodes[mark]=(tr_node){x->text,start,p->pos,p->tree.count};
        break;
    }
    case REF: return match(p,x->a,depth+1);
    case LIT: {
        const char *s=x->text;
        while (*s && *s==p->input[p->pos]) { s++; p->pos++; }
        ok=!*s;
        break;
    }
    case ANY: case SET:
        ok=c && (x->op==ANY || (x->bits[c/8]&(1u<<(c%8))));
        if (ok) p->pos++;
        break;
    case SEQ: ok=match(p,x->a,depth+1) && match(p,x->b,depth+1); break;
    case ALT: ok=match(p,x->a,depth+1) || match(p,x->b,depth+1); break;
    case OPT: match(p,x->a,depth+1); ok=1; break;
    case MANY: case SOME:
        ok=x->op==MANY;
        for (;;) {
            size_t before=p->pos;
            if (!match(p,x->a,depth+1)) break;
            if (p->pos==before) {
                ok=stop(p,"empty match in repetition",p->active->rule);
                break;
            }
            ok=1;
        }
        break;
    case NOT: case PEEK: {
        expectations expected=p->expected;
        p->lookahead++;
        ok=match(p,x->a,depth+1);
        p->lookahead--;
        if (ok || x->op==NOT) p->expected=expected;
        if (x->op==NOT) ok=!ok;
        p->pos=start;
        break;
    }
    }
    if (ok && !p->fatal) return 1;
    if (!p->fatal && (x->op<=ANY || x->op==NOT)) expect(&p->expected,p->pos,x);
    p->pos=start;
    p->tree.count=mark;
    return 0;
}

static void describe(const tr_expr *x,char *label,size_t size) {
    int neg=x->op==NOT;
    if (neg) x=x->a;
    if (x->op==ANY || x->op>REF) {
        snprintf(label,size,"%s",x->op==ANY?(neg?"end of input":"any byte"):
                 "input permitted by lookahead");
        return;
    }
    size_t n=0;
    if (neg) { memcpy(label,"not ",4); n=4; }
    label[n++]=x->op==SET?'[':'\'';
    const unsigned char *s=(const unsigned char *)x->text;
    while (*s) {
        unsigned c=*s++;
        char escaped[5]={(char)c,0};
        if (c=='\n') strcpy(escaped,"\\n");
        else if (c=='\r') strcpy(escaped,"\\r");
        else if (c=='\t') strcpy(escaped,"\\t");
        else if (c<32 || c>=127) snprintf(escaped,sizeof escaped,"\\x%02X",c);
        else if (x->op!=SET && (c=='\\' || c=='\'')) {
            escaped[0]='\\';
            escaped[1]=(char)c;
        }
        size_t length=strlen(escaped);
        if (n+length+5>size) { memcpy(label+n,"...",3); n+=3; break; }
        memcpy(label+n,escaped,length);
        n+=length;
    }
    label[n++]=x->op==SET?']':'\'';
    label[n]=0;
}

static void describe_expected(const expectations *e,char *msg,size_t size) {
    if (!e->count) return;
    if (e->count==1 && e->items[0]->op==NOT && e->items[0]->a->op>REF) {
        snprintf(msg,size,"unexpected input");
        return;
    }
    size_t n=sizeof "expected "-1;
    memcpy(msg,"expected ",n);
    for (size_t i=0;i<e->count;i++) {
        char label[48];
        describe(e->items[i],label,sizeof label);
        const char *separator=i?" or ":"";
        size_t length=strlen(separator)+strlen(label);
        if (n+length+sizeof " or ...">size) {
            snprintf(msg+n,size-n," or ...");
            return;
        }
        snprintf(msg+n,size-n,"%s%s",separator,label);
        n+=length;
    }
    if (e->more) snprintf(msg+n,size-n," or ...");
}

void tr_drop(tr_tree *t) {
    if (t) { free(t->nodes); *t=(tr_tree){0}; }
}
int tr_parse(const tr_grammar *g,const char *start,const char *input,tr_tree *out,tr_error *e) {
    if (out) *out=(tr_tree){0};
    if (!g || !g->ready || !input || !out) {
        report(e,NULL,0,"invalid argument or unfinished grammar");
        return 0;
    }
    const tr_expr *root=start?find(g,start):g->first;
    if (!root) { report(e,NULL,0,"unknown start rule"); return 0; }
    parser p={.input=input};
    int ok=match(&p,root,0);
    if (ok && !input[p.pos]) { *out=p.tree; return 1; }
    if (p.fatal) {
        char msg[160];
        if (p.fatal_rule)
            snprintf(msg,sizeof msg,"%s in rule %s",p.fatal,p.fatal_rule->text);
        else snprintf(msg,sizeof msg,"%s",p.fatal);
        report(e,input,p.fatal_pos,msg);
    } else {
        char msg[160]="expected end of input";
        if (!ok || p.expected.pos>p.pos)
            describe_expected(&p.expected,msg,sizeof msg);
        report(e,input,p.pos>p.expected.pos?p.pos:p.expected.pos,msg);
    }
    tr_drop(&p.tree);
    return 0;
}

struct tr_document {
    tr_tree tree;
    char *names;
    size_t length;
    char input[];
};

static int copy_names(tr_document *doc,tr_error *e) {
    size_t total=0;
    for (size_t i=0;i<doc->tree.count;i++) {
        size_t length=strlen(doc->tree.nodes[i].name)+1;
        if (length>SIZE_MAX-total) {
            report(e,NULL,0,"captured rule names too large");
            return 0;
        }
        total+=length;
    }

    doc->names=malloc(total);
    if (!doc->names) {
        report(e,NULL,0,"out of memory");
        return 0;
    }
    char *name=doc->names;
    for (size_t i=0;i<doc->tree.count;i++) {
        tr_node *node=&doc->tree.nodes[i];
        size_t length=strlen(node->name)+1;
        memcpy(name,node->name,length);
        node->name=name;
        name+=length;
    }
    return 1;
}

tr_document *tr_document_parse(const tr_grammar *g,const char *start,
                               const void *input,size_t length,tr_error *e) {
    if (!g || !g->ready || (!input && length)) {
        report(e,NULL,0,"invalid argument or unfinished grammar");
        return NULL;
    }
    if (length>SIZE_MAX-sizeof(tr_document)-1 || length>PTRDIFF_MAX) {
        report(e,NULL,0,"input too large");
        return NULL;
    }
    const char *nul=length?memchr(input,0,length):NULL;
    if (nul) {
        report(e,input,(size_t)(nul-(const char *)input),"NUL in input");
        return NULL;
    }

    tr_document *doc=malloc(sizeof *doc+length+1);
    if (!doc) {
        report(e,NULL,0,"out of memory");
        return NULL;
    }
    doc->names=NULL;
    doc->length=length;
    if (length) memcpy(doc->input,input,length);
    doc->input[length]=0;
    if (!tr_parse(g,start,doc->input,&doc->tree,e) || !copy_names(doc,e)) {
        tr_document_free(doc);
        return NULL;
    }
    return doc;
}

void tr_document_free(tr_document *doc) {
    if (doc) {
        tr_drop(&doc->tree);
        free(doc->names);
        free(doc);
    }
}

const tr_tree *tr_document_tree(const tr_document *doc) {
    return doc?&doc->tree:NULL;
}

const char *tr_document_input(const tr_document *doc,size_t *length) {
    if (length) *length=doc?doc->length:0;
    return doc?doc->input:NULL;
}
