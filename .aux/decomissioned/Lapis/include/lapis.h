/*
 * Lapis - embeddable Ruby bytecode compiler and interpreter (C11).
 * Define LAPIS_IMPLEMENTATION in exactly one C translation unit.
 * See README.md for supported Ruby syntax and embedding contracts.
 */
#ifndef LAPIS_H
#define LAPIS_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

/* BEGIN SOM IR */
#ifndef LIMESTONE_SOM_IR_H
#define LIMESTONE_SOM_IR_H
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#define SOM_IR_VERSION 1u
typedef enum {
    SOM_IR_NIL, SOM_IR_TRUE, SOM_IR_FALSE, SOM_IR_INT, SOM_IR_FLOAT, SOM_IR_STRING,
    SOM_IR_SYMBOL, SOM_IR_SELF, SOM_IR_LOAD, SOM_IR_STORE, SOM_IR_IVGET, SOM_IR_IVSET,
    SOM_IR_CONST, SOM_IR_POP, SOM_IR_DUP, SOM_IR_ARRAY, SOM_IR_HASH, SOM_IR_INDEX,
    SOM_IR_SETINDEX, SOM_IR_ADD, SOM_IR_SUB, SOM_IR_MUL, SOM_IR_DIV, SOM_IR_MOD, SOM_IR_POW,
    SOM_IR_NEG, SOM_IR_POS, SOM_IR_EQ, SOM_IR_NE, SOM_IR_LT, SOM_IR_LE, SOM_IR_GT, SOM_IR_GE,
    SOM_IR_NOT, SOM_IR_JUMP, SOM_IR_JFALSE, SOM_IR_JTRUE, SOM_IR_AND, SOM_IR_OR,
    SOM_IR_CALL, SOM_IR_DEFINE, SOM_IR_CLASS, SOM_IR_RETURN, SOM_IR_LOOP, SOM_IR_UNLOOP, SOM_IR_REWIND, SOM_IR_BLOCKCALL, SOM_IR_SHL
} som_ir_opcode;
typedef struct {
    som_ir_opcode op; size_t a,b,line,col;
    int64_t integer; double real;
} som_ir_insn;
typedef struct { char *p; size_t n; } som_ir_text;
typedef struct {
    size_t name,owner,arity,locals,entry,end,captured; int block;
} som_ir_func;
typedef struct { size_t name,parent; } som_ir_class;
typedef struct {
    som_ir_insn *code; size_t nc,cc;
    som_ir_text *texts; size_t nt,ct;
    som_ir_func *funcs; size_t nf,cf;
    som_ir_class *classes; size_t nk,ck;
} som_ir_module;
static inline const char *som_ir_name(som_ir_opcode op){
    static const char *const names[]={"NIL","TRUE","FALSE","INT","FLOAT","STRING","SYMBOL","SELF","LOAD","STORE","IVGET","IVSET","CONST","POP","DUP","ARRAY","HASH","INDEX","SETINDEX","ADD","SUB","MUL","DIV","MOD","POW","NEG","POS","EQ","NE","LT","LE","GT","GE","NOT","JUMP","JFALSE","JTRUE","AND","OR","CALL","DEFINE","CLASS","RETURN","LOOP","UNLOOP","REWIND","BLOCKCALL","SHL"};
    return (unsigned)op <= SOM_IR_SHL ? names[op] : "INVALID";
}
typedef struct {
    const char *error;
    size_t pc, peak, reachable;
} som_ir_report;

typedef struct {
    size_t frame, height, mark, next;
} som_ir_state;

/* Verify the shared v1 format, including opcodes used only by some runtimes.
   Each reachable PC has one incoming stack shape. Loop marks form a
   persistent linked stack indexed by the PC of the LOOP instruction. */
static inline som_ir_report som_ir_verify(const som_ir_module *m){
    som_ir_report r={NULL,0,0,0};
    som_ir_state *s=NULL;
    size_t head=SIZE_MAX;
#define SOM_IR_REQUIRE(test,msg) do { if(!(test)){r.error=msg;free(s);return r;} } while(0)
    SOM_IR_REQUIRE(m && m->code && m->nc && m->funcs && m->nf &&
        (!m->nt || m->texts) && (!m->nk || m->classes),"missing module table");
    SOM_IR_REQUIRE(m->nc<=SIZE_MAX/sizeof(*s),"oversized code");
    s=(som_ir_state *)calloc(m->nc,sizeof(*s));
    SOM_IR_REQUIRE(s,"IR allocation failed");
    for(size_t i=0;i<m->nt;i++)
        SOM_IR_REQUIRE(m->texts[i].p,"missing text");
    for(size_t i=0;i<m->nk;i++){
        const som_ir_class *k=m->classes+i;
        SOM_IR_REQUIRE(k->name<m->nt && (k->parent==SIZE_MAX || k->parent<m->nt),"bad class");
    }
    for(size_t i=0;i<m->nf;i++){
        const som_ir_func *f=m->funcs+i;
        SOM_IR_REQUIRE(f->entry<f->end && f->end<=m->nc &&
            f->captured<=f->locals && f->arity<=f->locals-f->captured &&
            (f->owner==SIZE_MAX || f->owner<m->nk) &&
            (!i || f->block || f->name<m->nt),"bad function");
        som_ir_state *v=s+f->entry;
        SOM_IR_REQUIRE(!v->frame,"duplicate entry");
        v->frame=i+1; v->mark=SIZE_MAX; v->next=head; head=f->entry;
    }
    while(head!=SIZE_MAX){
        size_t pc=head;
        r.pc=pc; r.reachable++;
        som_ir_state v=s[pc];
        head=v.next;
        const som_ir_func *f=m->funcs+v.frame-1;
        const som_ir_insn *x=m->code+pc;
        size_t a=x->a, pop=0, push=1, mark=v.mark;
        int branch=0, fall=1, keep=0;
        switch(x->op){
        case SOM_IR_NIL: case SOM_IR_TRUE: case SOM_IR_FALSE: case SOM_IR_SELF:
        case SOM_IR_INT: case SOM_IR_FLOAT: break;
        case SOM_IR_LOAD: case SOM_IR_STORE:
            SOM_IR_REQUIRE(a<f->locals,"bad local");
            pop=x->op==SOM_IR_STORE; break;
        case SOM_IR_STRING: case SOM_IR_SYMBOL: case SOM_IR_CONST:
        case SOM_IR_IVGET: case SOM_IR_IVSET: case SOM_IR_CALL: case SOM_IR_BLOCKCALL:
            SOM_IR_REQUIRE(a<m->nt,"bad symbol");
            if(x->op==SOM_IR_BLOCKCALL)
                SOM_IR_REQUIRE(x->integer>0 && (uint64_t)x->integer<m->nf &&
                    m->funcs[x->integer].block && m->funcs[x->integer].captured<=f->locals,"bad closure");
            if(x->op==SOM_IR_CALL || x->op==SOM_IR_BLOCKCALL){
                SOM_IR_REQUIRE(x->b<SIZE_MAX,"arity overflow");
                pop=x->b+1;
            }else pop=x->op==SOM_IR_IVSET;
            break;
        case SOM_IR_CLASS: SOM_IR_REQUIRE(a<m->nk,"bad class index"); break;
        case SOM_IR_DEFINE: SOM_IR_REQUIRE(a && a<m->nf && !m->funcs[a].block &&
            !m->funcs[a].captured,"bad method"); break;
        case SOM_IR_POP: pop=1; push=0; break;
        case SOM_IR_DUP: pop=1; push=2; break;
        case SOM_IR_ARRAY: pop=a; break;
        case SOM_IR_HASH: SOM_IR_REQUIRE(a<=SIZE_MAX/2,"hash overflow"); pop=a*2; break;
        case SOM_IR_SETINDEX: pop=3; break;
        case SOM_IR_NEG: case SOM_IR_POS: case SOM_IR_NOT: pop=1; break;
        case SOM_IR_INDEX: case SOM_IR_ADD: case SOM_IR_SUB: case SOM_IR_MUL:
        case SOM_IR_DIV: case SOM_IR_MOD: case SOM_IR_POW: case SOM_IR_EQ:
        case SOM_IR_NE: case SOM_IR_LT: case SOM_IR_LE: case SOM_IR_GT:
        case SOM_IR_GE: case SOM_IR_SHL: pop=2; break;
        case SOM_IR_JUMP: branch=1; fall=0; push=0; break;
        case SOM_IR_AND: case SOM_IR_OR: keep=1; branch=1; pop=1; push=0; break;
        case SOM_IR_JFALSE: case SOM_IR_JTRUE: branch=1; pop=1; push=0; break;
        case SOM_IR_RETURN:
            /* A return reads the top and exits the frame with all its marks. */
            SOM_IR_REQUIRE(v.height,"stack underflow");
            continue;
        case SOM_IR_LOOP: mark=pc; push=0; break;
        case SOM_IR_UNLOOP: case SOM_IR_REWIND:
            SOM_IR_REQUIRE(mark!=SIZE_MAX,"missing loop");
            v.height=s[mark].height;
            if(x->op==SOM_IR_UNLOOP)mark=s[mark].mark;
            push=0; break;
        default: SOM_IR_REQUIRE(0,"invalid opcode");
        }
        SOM_IR_REQUIRE(v.height>=pop,"stack underflow");
        size_t h=v.height-pop+push;
        SOM_IR_REQUIRE(mark==SIZE_MAX || h>=s[mark].height,"loop stack underflow");
        if(h>r.peak)r.peak=h;
        for(int edge=0;edge<2;edge++){
            if(edge?!branch:!fall)continue;
            size_t target=edge?a:pc+1, height=h+(edge && keep);
            SOM_IR_REQUIRE(target>=f->entry && target<f->end,"edge outside function");
            som_ir_state *to=s+target;
            if(to->frame){
                SOM_IR_REQUIRE(to->frame==v.frame && to->height==height && to->mark==mark,"inconsistent join");
            }else{
                to->frame=v.frame; to->height=height; to->mark=mark;
                to->next=head; head=target;
            }
        }
    }
#undef SOM_IR_REQUIRE
    free(s);
    return r;
}
#endif
/* END SOM IR */
typedef struct lapis_program lapis_program;
const som_ir_module *lapis_ir(const lapis_program *);
typedef struct lapis_vm lapis_vm;
typedef struct lapis_object lapis_object;

typedef enum {
    LAPIS_NIL, LAPIS_BOOL, LAPIS_INTEGER, LAPIS_FLOAT, LAPIS_STRING,
    LAPIS_SYMBOL, LAPIS_ARRAY, LAPIS_HASH, LAPIS_CLASS, LAPIS_INSTANCE
} lapis_type;

typedef struct {
    lapis_type type;
    union { int boolean; int64_t integer; double real; lapis_object *object; } as;
} lapis_value;

typedef enum {
    LAPIS_OK, LAPIS_SYNTAX, LAPIS_TYPE_ERROR, LAPIS_NAME_ERROR,
    LAPIS_ARGUMENT_ERROR, LAPIS_RANGE_ERROR, LAPIS_ZERO_DIVISION,
    LAPIS_LIMIT, LAPIS_MEMORY, LAPIS_IO_ERROR, LAPIS_RUNTIME
} lapis_status;

typedef struct {
    lapis_status status;
    size_t line, column;
    char message[192];
} lapis_error;

typedef struct {
    size_t steps, memory, stack, call_depth;
} lapis_limits;

/* The program owns compiled code, names and literals; source may be freed. */
lapis_status lapis_compile(const char *, size_t, lapis_program **, lapis_error *);
void lapis_program_free(lapis_program *);
int lapis_disassemble(const lapis_program *, FILE *);

lapis_limits lapis_default_limits(void);
lapis_vm *lapis_vm_new(const lapis_limits *);
void lapis_vm_free(lapis_vm *);
void lapis_vm_reset(lapis_vm *);
typedef int (*lapis_write_fn)(void *, const char *, size_t);
void lapis_vm_output(lapis_vm *, lapis_write_fn, void *);
typedef lapis_status (*lapis_native_fn)(lapis_vm *, lapis_value, size_t,
                                       const lapis_value *, lapis_value *, void *);
/* Native functions are available as top-level or implicit receiver calls. */
lapis_status lapis_vm_bind(lapis_vm *, const char *, size_t min_args,
                          size_t max_args, lapis_native_fn, void *);
lapis_status lapis_run(lapis_vm *, const lapis_program *, lapis_value *, lapis_error *);
lapis_status lapis_eval(lapis_vm *, const char *, size_t, lapis_value *, lapis_error *);

lapis_value lapis_nil(void);
lapis_value lapis_bool(int);
lapis_value lapis_integer(int64_t);
lapis_value lapis_float(double);
int lapis_truthy(lapis_value);
/* Heap values are VM-owned and valid through subsequent runs until reset/free.
 * Do not pass an object from a different VM or a reset VM. */
lapis_status lapis_string(lapis_vm *, const char *, size_t, lapis_value *);
lapis_status lapis_array(lapis_vm *, const lapis_value *, size_t, lapis_value *);
const char *lapis_string_data(lapis_value, size_t *);
size_t lapis_array_length(lapis_value);
lapis_value lapis_array_get(lapis_value, int64_t);
/* Writes Ruby-like inspection of a value. */
lapis_status lapis_inspect(lapis_vm *, lapis_value);

#ifdef __cplusplus
}
#endif
#endif

#if defined(LAPIS_IMPLEMENTATION) && !defined(LAPIS_IMPLEMENTED)
#define LAPIS_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <limits.h>
#include <inttypes.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LP_SOURCE_MAX (4u * 1024u * 1024u)
#define LP_CODE_MAX 1048576u
#define LP_SYMBOL_MAX 16384u
#define LP_LOCAL_MAX 256u
#define LP_PARSE_DEPTH 128u

typedef enum {
    LP_EOF, LP_NL, LP_BAD, LP_ID, LP_CONST, LP_IVAR, LP_INT, LP_REAL, LP_STR,
    LP_LP, LP_RP, LP_LB, LP_RB, LP_LC, LP_RC, LP_PIPE, LP_COMMA, LP_DOT, LP_COLON, LP_ARROW,
    LP_ASSIGN, LP_ADD_ASSIGN, LP_SUB_ASSIGN, LP_MUL_ASSIGN, LP_DIV_ASSIGN,
    LP_PLUS, LP_MINUS, LP_STAR, LP_SLASH, LP_MOD, LP_POW, LP_EQ, LP_NE, LP_LT,
    LP_LE, LP_GT, LP_GE, LP_SHL, LP_AND, LP_OR, LP_NOT, LP_KAND, LP_KOR, LP_KNOT,
    LP_IF, LP_ELSIF, LP_ELSE, LP_UNLESS, LP_WHILE, LP_UNTIL,
    LP_DEF, LP_CLASS, LP_END, LP_THEN, LP_DO, LP_RETURN, LP_BREAK, LP_NEXT,
    LP_TRUE, LP_FALSE, LP_NIL, LP_SELF
} lp_token_type;
typedef struct {
    lp_token_type type; const char *p; size_t n,line,col;
} lp_token;
typedef struct {
    const char *src; size_t len,pos,line,col;
} lp_lexer;


typedef struct lp_loop {
    struct lp_loop *outer; size_t start; size_t breaks[256],nb;
} lp_loop;
typedef struct {
    lp_lexer lex; lp_token t,next,prev;
    som_ir_module *p; lapis_error error;
    size_t names[LP_LOCAL_MAX],nlocals,function,owner,depth; int no_do_block;
    lp_loop *loop;
} lp_parser;
#define LP_NONE SIZE_MAX

static void lp_error_set(lapis_error *e,lapis_status s,size_t l,size_t c,const char *fmt,...){
    if(!e||e->status!=LAPIS_OK)return;
    e->status=s;e->line=l;e->column=c;
    va_list ap;va_start(ap,fmt);vsnprintf(e->message,sizeof e->message,fmt,ap);va_end(ap);
}
static int lp_id_start(unsigned char c){return isalpha(c)||c=='_';}
static int lp_id_continue(unsigned char c){return isalnum(c)||c=='_';}
static char lp_take(lp_lexer *l){
    char c=l->src[l->pos++];if(c=='\n'){l->line++;l->col=1;}else l->col++;return c;
}
static char lp_peek(const lp_lexer *l){return l->pos<l->len?l->src[l->pos]:0;}
static int lp_match_char(lp_lexer *l,char c){if(l->pos<l->len&&lp_peek(l)==c){lp_take(l);return 1;}return 0;}
static lp_token_type lp_keyword(const char *p,size_t n){
    static const struct {const char *s;lp_token_type t;} words[]={
        {"if",LP_IF},{"elsif",LP_ELSIF},{"else",LP_ELSE},{"unless",LP_UNLESS},
        {"while",LP_WHILE},{"until",LP_UNTIL},{"def",LP_DEF},{"class",LP_CLASS},
        {"end",LP_END},{"then",LP_THEN},{"do",LP_DO},{"return",LP_RETURN},
        {"break",LP_BREAK},{"next",LP_NEXT},{"true",LP_TRUE},{"false",LP_FALSE},
        {"nil",LP_NIL},{"self",LP_SELF},{"and",LP_KAND},{"or",LP_KOR},{"not",LP_KNOT}};
    for(size_t i=0;i<sizeof words/sizeof *words;i++)
        if(strlen(words[i].s)==n&&!memcmp(p,words[i].s,n))return words[i].t;
    return LP_ID;
}
static lp_token lp_lex(lp_lexer *l){
    while(l->pos<l->len){
        char c=lp_peek(l);
        if(c==' '||c=='\t'||c=='\r'||c=='\f'){lp_take(l);continue;}
        if(c=='#'){while(l->pos<l->len&&lp_peek(l)!='\n')lp_take(l);continue;}
        break;
    }
    lp_token t={LP_EOF,l->src+l->pos,0,l->line,l->col};
    if(l->pos==l->len)return t;
    unsigned char c=(unsigned char)lp_take(l);
    if(lp_id_start(c)||c=='@'){
        if(c=='@'&&!lp_id_start((unsigned char)lp_peek(l)))t.type=LP_BAD;
        else{
            while(lp_id_continue((unsigned char)lp_peek(l)))lp_take(l);
            if(c!='@'&&(lp_peek(l)=='?'||(lp_peek(l)=='!'&&!(l->pos+1<l->len&&l->src[l->pos+1]=='='))))lp_take(l);
            t.type=c=='@'?LP_IVAR:isupper(c)?LP_CONST:lp_keyword(t.p,(size_t)(l->src+l->pos-t.p));
        }
    }else if(isdigit(c)){
        t.type=LP_INT;
        while(isdigit((unsigned char)lp_peek(l))||lp_peek(l)=='_')lp_take(l);
        if(lp_peek(l)=='.'&&l->pos+1<l->len&&isdigit((unsigned char)l->src[l->pos+1])){
            t.type=LP_REAL;lp_take(l);while(isdigit((unsigned char)lp_peek(l))||lp_peek(l)=='_')lp_take(l);
        }
        if(lp_peek(l)=='e'||lp_peek(l)=='E'){
            t.type=LP_REAL;lp_take(l);if(lp_peek(l)=='-'||lp_peek(l)=='+')lp_take(l);
            if(!isdigit((unsigned char)lp_peek(l)))t.type=LP_BAD;
            while(isdigit((unsigned char)lp_peek(l))||lp_peek(l)=='_')lp_take(l);
        }
    }else if(c=='\''||c=='"'){
        t.type=LP_BAD;
        while(l->pos<l->len){char x=lp_take(l);if(x==(char)c){t.type=LP_STR;break;}
            if(x=='\\'&&l->pos<l->len)lp_take(l);}
    }else{
        switch(c){
        case '\n':case ';':t.type=LP_NL;break;
        case '(':t.type=LP_LP;break;case ')':t.type=LP_RP;break;
        case '[':t.type=LP_LB;break;case ']':t.type=LP_RB;break;
        case '{':t.type=LP_LC;break;case '}':t.type=LP_RC;break;
        case ',':t.type=LP_COMMA;break;case '.':t.type=LP_DOT;break;case ':':t.type=LP_COLON;break;
        case '=':t.type=lp_match_char(l,'=')?LP_EQ:lp_match_char(l,'>')?LP_ARROW:LP_ASSIGN;break;
        case '!':t.type=lp_match_char(l,'=')?LP_NE:LP_NOT;break;
        case '<':t.type=lp_match_char(l,'=')?LP_LE:lp_match_char(l,'<')?LP_SHL:LP_LT;break;
        case '>':t.type=lp_match_char(l,'=')?LP_GE:LP_GT;break;
        case '+':t.type=lp_match_char(l,'=')?LP_ADD_ASSIGN:LP_PLUS;break;
        case '-':t.type=lp_match_char(l,'=')?LP_SUB_ASSIGN:LP_MINUS;break;
        case '*':t.type=lp_match_char(l,'*')?LP_POW:lp_match_char(l,'=')?LP_MUL_ASSIGN:LP_STAR;break;
        case '/':t.type=lp_match_char(l,'=')?LP_DIV_ASSIGN:LP_SLASH;break;
        case '%':t.type=LP_MOD;break;
        case '&':t.type=lp_match_char(l,'&')?LP_AND:LP_BAD;break;
        case '|':t.type=lp_match_char(l,'|')?LP_OR:LP_PIPE;break;
        default:t.type=LP_BAD;break;
        }
    }
    t.n=(size_t)(l->src+l->pos-t.p);return t;
}
static void lp_fail(lp_parser *p,lapis_status s,const char *msg){
    lp_error_set(&p->error,s,p->t.line,p->t.col,"%s",msg);
}
static void lp_advance(lp_parser *p){p->prev=p->t;p->t=p->next;p->next=lp_lex(&p->lex);}
static int lp_accept(lp_parser *p,lp_token_type t){if(p->t.type!=t)return 0;lp_advance(p);return 1;}
static int lp_expect(lp_parser *p,lp_token_type t,const char *msg){if(lp_accept(p,t))return 1;lp_fail(p,LAPIS_SYNTAX,msg);return 0;}
static void lp_newlines(lp_parser *p){while(lp_accept(p,LP_NL)){}}
static int lp_reserve(void **ptr,size_t *cap,size_t count,size_t item,size_t limit){
    if(count>limit||count>SIZE_MAX/item)return 0;
    if(count<=*cap)return 1;
    size_t c=*cap?*cap:(limit<16?limit:16);
    while(c<count){if(c>limit/2){c=limit;break;}c*=2;}
    void *x=realloc(*ptr,c*item);if(!x)return 0;*ptr=x;*cap=c;return 1;
}
static size_t lp_text_add(lp_parser *p,const char *s,size_t n){
    for(size_t i=0;i<p->p->nt;i++)if(p->p->texts[i].n==n&&!memcmp(p->p->texts[i].p,s,n))return i;
    if(!lp_reserve((void **)&p->p->texts,&p->p->ct,p->p->nt+1,sizeof(som_ir_text),LP_SYMBOL_MAX)){lp_fail(p,LAPIS_LIMIT,"literal/name table exhausted");return 0;}
    char *x=(char *)malloc(n+1);if(!x){lp_fail(p,LAPIS_MEMORY,"out of memory");return 0;}memcpy(x,s,n);x[n]=0;
    size_t i=p->p->nt++;p->p->texts[i].p=x;p->p->texts[i].n=n;return i;
}
static size_t lp_name(lp_parser *p,lp_token t){return lp_text_add(p,t.p,t.n);}
static size_t lp_emit(lp_parser *p,som_ir_opcode op,size_t a,size_t b){
    if(p->error.status!=LAPIS_OK)return 0;
    if(!lp_reserve((void **)&p->p->code,&p->p->cc,p->p->nc+1,sizeof(som_ir_insn),LP_CODE_MAX)){lp_fail(p,LAPIS_LIMIT,"instruction table exhausted");return 0;}
    size_t i=p->p->nc++;som_ir_insn *in=p->p->code+i;
    memset(in,0,sizeof *in);in->op=op;in->a=a;in->b=b;in->line=p->prev.line?p->prev.line:p->t.line;in->col=p->prev.line?p->prev.col:p->t.col;return i;
}
static void lp_patch(lp_parser *p,size_t i,size_t target){if(p->error.status==LAPIS_OK&&i<p->p->nc)p->p->code[i].a=target;}
static size_t lp_local(lp_parser *p,size_t name,int add){
    for(size_t i=p->nlocals;i>0;i--)if(p->names[i-1]==name)return i-1;
    if(!add)return LP_NONE;
    if(p->nlocals==LP_LOCAL_MAX){lp_fail(p,LAPIS_LIMIT,"too many locals");return 0;}
    p->names[p->nlocals]=name;return p->nlocals++;
}
static int lp_enter(lp_parser *p){if(p->depth==LP_PARSE_DEPTH){lp_fail(p,LAPIS_LIMIT,"syntax nesting limit");return 0;}p->depth++;return 1;}
static int lp_expr(lp_parser *,unsigned);
static int lp_sequence(lp_parser *);
static int lp_condition(lp_parser *,int);
static int lp_loop_expr(lp_parser *,int);
static int lp_command_start(lp_token_type);
static int lp_attach_block(lp_parser *p,size_t call){
    int brace=p->t.type==LP_LC;
    if(!brace&&(p->t.type!=LP_DO||p->no_do_block))return 1;
    lp_advance(p);
    if(!lp_enter(p))return 0;
    if(!lp_reserve((void **)&p->p->funcs,&p->p->cf,p->p->nf+1,sizeof(som_ir_func),LP_SYMBOL_MAX)){lp_fail(p,LAPIS_MEMORY,"block table exhausted");p->depth--;return 0;}
    size_t f=p->p->nf++,old_f=p->function,old_n=p->nlocals,old_names[LP_LOCAL_MAX];
    memcpy(old_names,p->names,sizeof old_names);
    lp_loop *old_loop=p->loop;p->loop=NULL;p->function=f;
    som_ir_func *b=p->p->funcs+f;memset(b,0,sizeof *b);b->block=1;b->captured=old_n;b->owner=p->owner;
    lp_newlines(p);
    if(lp_accept(p,LP_PIPE)){
        if(p->t.type!=LP_PIPE)do{
            if(p->t.type!=LP_ID||p->nlocals==LP_LOCAL_MAX){lp_fail(p,LAPIS_SYNTAX,"invalid block parameter");break;}
            size_t name=lp_name(p,p->t);lp_advance(p);
            for(size_t i=old_n;i<p->nlocals;i++)if(p->names[i]==name){lp_fail(p,LAPIS_SYNTAX,"duplicate block parameter");break;}
            p->names[p->nlocals++]=name;
        }while(lp_accept(p,LP_COMMA));
        lp_expect(p,LP_PIPE,"expected '|' after block parameters");
    }
    b->arity=p->nlocals-old_n;
    size_t skip=lp_emit(p,SOM_IR_JUMP,0,0);b->entry=p->p->nc;
    lp_sequence(p);lp_expect(p,brace?LP_RC:LP_END,brace?"expected '}' after block":"expected 'end' after block");
    lp_emit(p,SOM_IR_RETURN,0,0);b=p->p->funcs+f;b->locals=p->nlocals;b->end=p->p->nc;
    p->nlocals=old_n;memcpy(p->names,old_names,sizeof old_names);p->function=old_f;p->loop=old_loop;p->depth--;
    lp_patch(p,skip,p->p->nc);
    if(p->error.status!=LAPIS_OK)return 0;
    p->p->code[call].op=SOM_IR_BLOCKCALL;p->p->code[call].integer=(int64_t)f;return 1;
}
static size_t lp_call_args(lp_parser *p){
    size_t n=0;lp_newlines(p);
    if(lp_accept(p,LP_RP))return 0;
    do{
        lp_newlines(p);if(!lp_expr(p,1))return n;n++;lp_newlines(p);
        if(n>255){lp_fail(p,LAPIS_LIMIT,"too many arguments");return n;}
        if(p->t.type==LP_RP)break;
    }while(lp_accept(p,LP_COMMA)&&p->t.type!=LP_RP);
    lp_expect(p,LP_RP,"expected ')'");return n;
}
static size_t lp_string_literal(lp_parser *p,lp_token t){
    char *s=(char *)malloc(t.n?t.n:1);if(!s){lp_fail(p,LAPIS_MEMORY,"out of memory");return 0;}
    size_t n=0;char quote=t.p[0];
    for(size_t i=1;i+1<t.n;i++){
        char c=t.p[i];
        if(quote=='"'&&c=='#'&&i+1<t.n-1&&t.p[i+1]=='{'){lp_fail(p,LAPIS_SYNTAX,"string interpolation is not supported");break;}
        if(c=='\\'&&i+1<t.n-1){
            char x=t.p[++i];
            if(quote=='\''&&x!='\''&&x!='\\'){s[n++]='\\';c=x;}
            else if(quote=='"'){switch(x){case 'n':c='\n';break;case 'r':c='\r';break;case 't':c='\t';break;case '0':c=0;break;default:c=x;break;}}
            else c=x;
        }
        s[n++]=c;
    }
    size_t id=lp_text_add(p,s,n);free(s);return id;
}
static int lp_primary(lp_parser *p){
    lp_token t=p->t;size_t id,i,n=0;lp_advance(p);
    switch(t.type){
    case LP_NIL:lp_emit(p,SOM_IR_NIL,0,0);break;
    case LP_TRUE:lp_emit(p,SOM_IR_TRUE,0,0);break;
    case LP_FALSE:lp_emit(p,SOM_IR_FALSE,0,0);break;
    case LP_SELF:lp_emit(p,SOM_IR_SELF,0,0);break;
    case LP_INT:case LP_REAL:{
        char s[128];size_t k=0;
        for(size_t j=0;j<t.n;j++)if(t.p[j]!='_'){if(k==sizeof s-1){lp_fail(p,LAPIS_RANGE_ERROR,"numeric literal too long");return 0;}s[k++]=t.p[j];}
        s[k]=0;errno=0;char *end=NULL;
        if(t.type==LP_INT){intmax_t v=strtoimax(s,&end,10);if(errno||*end||v<INT64_MIN||v>INT64_MAX){lp_fail(p,LAPIS_RANGE_ERROR,"integer literal out of range");return 0;}i=lp_emit(p,SOM_IR_INT,0,0);if(p->error.status==LAPIS_OK)p->p->code[i].integer=(int64_t)v;}
        else{double v=strtod(s,&end);if(errno||*end||!isfinite(v)){lp_fail(p,LAPIS_RANGE_ERROR,"float literal out of range");return 0;}i=lp_emit(p,SOM_IR_FLOAT,0,0);if(p->error.status==LAPIS_OK)p->p->code[i].real=v;}
        break;}
    case LP_STR:id=lp_string_literal(p,t);lp_emit(p,SOM_IR_STRING,id,0);break;
    case LP_COLON:
        if(p->t.type!=LP_ID&&p->t.type!=LP_CONST&&p->t.type!=LP_STR){lp_fail(p,LAPIS_SYNTAX,"expected symbol name");return 0;}
        id=p->t.type==LP_STR?lp_string_literal(p,p->t):lp_name(p,p->t);lp_advance(p);lp_emit(p,SOM_IR_SYMBOL,id,0);break;
    case LP_IVAR:lp_emit(p,SOM_IR_IVGET,lp_name(p,t),0);break;
    case LP_CONST:lp_emit(p,SOM_IR_CONST,lp_name(p,t),0);break;
    case LP_ID:
        id=lp_name(p,t);i=lp_local(p,id,0);
        if(lp_accept(p,LP_LP)){lp_emit(p,SOM_IR_SELF,0,0);n=lp_call_args(p);if(!lp_attach_block(p,lp_emit(p,SOM_IR_CALL,id,n)))return 0;}
        else if(i!=LP_NONE)lp_emit(p,SOM_IR_LOAD,i,0);
        else if((lp_command_start(p->t.type)||p->t.type==LP_LB)&&t.p+t.n<p->t.p&&p->t.type!=LP_LC){
            lp_emit(p,SOM_IR_SELF,0,0);size_t argc=0;
            do{lp_newlines(p);if(!lp_expr(p,3))return 0;argc++;
                if(argc>255){lp_fail(p,LAPIS_LIMIT,"too many arguments");return 0;}}while(lp_accept(p,LP_COMMA));
            if(!lp_attach_block(p,lp_emit(p,SOM_IR_CALL,id,argc)))return 0;
        }
        else{lp_emit(p,SOM_IR_SELF,0,0);if(!lp_attach_block(p,lp_emit(p,SOM_IR_CALL,id,0)))return 0;}
        break;
    case LP_LP:lp_newlines(p);if(!lp_expr(p,1))return 0;lp_newlines(p);lp_expect(p,LP_RP,"expected ')'");break;
    case LP_LB:
        lp_newlines(p);while(p->t.type!=LP_RB&&p->error.status==LAPIS_OK){
            if(!lp_expr(p,1))return 0;
            n++;lp_newlines(p);if(!lp_accept(p,LP_COMMA))break;lp_newlines(p);}
        lp_expect(p,LP_RB,"expected ']'");lp_emit(p,SOM_IR_ARRAY,n,0);break;
    case LP_LC:
        lp_newlines(p);while(p->t.type!=LP_RC&&p->error.status==LAPIS_OK){
            if(p->t.type==LP_ID&&p->next.type==LP_COLON){id=lp_name(p,p->t);lp_advance(p);lp_advance(p);lp_emit(p,SOM_IR_SYMBOL,id,0);}
            else{if(!lp_expr(p,1)||!lp_expect(p,LP_ARROW,"expected '=>' in hash"))return 0;}
            lp_newlines(p);if(!lp_expr(p,1))return 0;n++;lp_newlines(p);if(!lp_accept(p,LP_COMMA))break;lp_newlines(p);}
        lp_expect(p,LP_RC,"expected '}'");lp_emit(p,SOM_IR_HASH,n,0);break;
    case LP_IF:case LP_UNLESS:return lp_condition(p,t.type==LP_UNLESS);
    case LP_WHILE:case LP_UNTIL:return lp_loop_expr(p,t.type==LP_UNTIL);
    default:lp_error_set(&p->error,LAPIS_SYNTAX,t.line,t.col,"expected expression");return 0;
    }
    while(p->error.status==LAPIS_OK){
        if(lp_accept(p,LP_DOT)){
            if(p->t.type!=LP_ID&&p->t.type!=LP_CONST){lp_fail(p,LAPIS_SYNTAX,"expected method name");return 0;}
            id=lp_name(p,p->t);lp_advance(p);n=lp_accept(p,LP_LP)?lp_call_args(p):0;if(!lp_attach_block(p,lp_emit(p,SOM_IR_CALL,id,n)))return 0;
        }else if(lp_accept(p,LP_LB)){
            lp_newlines(p);if(!lp_expr(p,1))return 0;lp_newlines(p);lp_expect(p,LP_RB,"expected ']'");lp_emit(p,SOM_IR_INDEX,0,0);
        }else break;
    }
    return p->error.status==LAPIS_OK;
}
static unsigned lp_prec(lp_token_type t){
    switch(t){case LP_KOR:return 1;case LP_KAND:return 2;
    case LP_ASSIGN:case LP_ADD_ASSIGN:case LP_SUB_ASSIGN:case LP_MUL_ASSIGN:case LP_DIV_ASSIGN:return 3;
    case LP_OR:return 4;case LP_AND:return 5;
    case LP_EQ:case LP_NE:return 6;case LP_LT:case LP_LE:case LP_GT:case LP_GE:return 7;
    case LP_SHL:return 8;case LP_PLUS:case LP_MINUS:return 9;case LP_STAR:case LP_SLASH:case LP_MOD:return 10;case LP_POW:return 12;default:return 0;}
}
static som_ir_opcode lp_binop(lp_token_type t){
    switch(t){
    case LP_PLUS:case LP_ADD_ASSIGN:return SOM_IR_ADD;case LP_MINUS:case LP_SUB_ASSIGN:return SOM_IR_SUB;
    case LP_STAR:case LP_MUL_ASSIGN:return SOM_IR_MUL;case LP_SLASH:case LP_DIV_ASSIGN:return SOM_IR_DIV;
    case LP_SHL:return SOM_IR_SHL;case LP_MOD:return SOM_IR_MOD;case LP_POW:return SOM_IR_POW;case LP_EQ:return SOM_IR_EQ;case LP_NE:return SOM_IR_NE;
    case LP_LT:return SOM_IR_LT;case LP_LE:return SOM_IR_LE;case LP_GT:return SOM_IR_GT;case LP_GE:return SOM_IR_GE;default:return SOM_IR_NIL;}
}
static int lp_expr_inner(lp_parser *p,unsigned min){
    lp_token_type t=p->t.type;size_t start=p->p->nc;
    if((t==LP_ID||t==LP_IVAR)&&lp_prec(p->next.type)==3&&min<=3){
        size_t id=lp_name(p,p->t),loc=t==LP_ID?lp_local(p,id,1):id;
        lp_advance(p);lp_token_type op=p->t.type;lp_advance(p);
        if(op!=LP_ASSIGN)lp_emit(p,t==LP_ID?SOM_IR_LOAD:SOM_IR_IVGET,loc,0);
        lp_newlines(p);if(!lp_expr(p,3))return 0;
        if(op!=LP_ASSIGN)lp_emit(p,lp_binop(op),0,0);
        lp_emit(p,t==LP_ID?SOM_IR_STORE:SOM_IR_IVSET,loc,0);
    }else if(t==LP_MINUS||t==LP_PLUS||t==LP_NOT||t==LP_KNOT){
        lp_advance(p);if(!lp_expr(p,t==LP_KNOT?3:t==LP_NOT?13:11))return 0;
        lp_emit(p,t==LP_MINUS?SOM_IR_NEG:t==LP_PLUS?SOM_IR_POS:SOM_IR_NOT,0,0);
    }else if(!lp_primary(p))return 0;
    while(p->error.status==LAPIS_OK){
        t=p->t.type;unsigned prec=lp_prec(t);
        if(!prec||prec<min)break;
        lp_advance(p);lp_newlines(p);
        if(prec==3){
            if(t!=LP_ASSIGN||p->p->nc<=start||p->p->code[p->p->nc-1].op!=SOM_IR_INDEX){lp_fail(p,LAPIS_SYNTAX,"invalid assignment target");return 0;}
            p->p->nc--;if(!lp_expr(p,3))return 0;lp_emit(p,SOM_IR_SETINDEX,0,0);continue;
        }
        if(t==LP_AND||t==LP_KAND||t==LP_OR||t==LP_KOR){
            size_t j=lp_emit(p,t==LP_AND||t==LP_KAND?SOM_IR_AND:SOM_IR_OR,0,0);
            if(!lp_expr(p,prec+1))return 0;
            lp_patch(p,j,p->p->nc);
        }else{
            if(!lp_expr(p,prec+(t!=LP_POW)))return 0;
            lp_emit(p,lp_binop(t),0,0);
        }
    }return p->error.status==LAPIS_OK;
}
static int lp_expr(lp_parser *p,unsigned min){
    if(!lp_enter(p))return 0;
    int ok=lp_expr_inner(p,min);p->depth--;return ok;
}
static int lp_separator(lp_parser *p,lp_token_type keyword){
    if(lp_accept(p,keyword)){lp_newlines(p);return 1;}
    if(p->t.type==LP_NL){lp_newlines(p);return 1;}
    lp_fail(p,LAPIS_SYNTAX,"expected newline or control delimiter");return 0;
}
static int lp_condition(lp_parser *p,int invert){
    size_t ends[256],n=0;
    for(;;){
        if(!lp_expr(p,1)||!lp_separator(p,LP_THEN))return 0;
        size_t jf=lp_emit(p,invert?SOM_IR_JTRUE:SOM_IR_JFALSE,0,0);
        if(!lp_sequence(p))return 0;
        if(n==256){lp_fail(p,LAPIS_LIMIT,"too many elsif branches");return 0;}
        ends[n++]=lp_emit(p,SOM_IR_JUMP,0,0);lp_patch(p,jf,p->p->nc);
        if(lp_accept(p,LP_ELSIF)){if(invert){lp_fail(p,LAPIS_SYNTAX,"elsif after unless");return 0;}continue;}
        break;
    }
    if(lp_accept(p,LP_ELSE)){lp_newlines(p);if(!lp_sequence(p))return 0;}
    else lp_emit(p,SOM_IR_NIL,0,0);
    if(!lp_expect(p,LP_END,"expected 'end' after conditional"))return 0;
    for(size_t i=0;i<n;i++)lp_patch(p,ends[i],p->p->nc);
    return 1;
}
static int lp_loop_expr(lp_parser *p,int invert){
    lp_loop loop;memset(&loop,0,sizeof loop);loop.outer=p->loop;lp_emit(p,SOM_IR_LOOP,0,0);loop.start=p->p->nc;p->loop=&loop;
    /* Loop is a statement-expression; break/next are bare transfers only. */
    int old_no_do=p->no_do_block;p->no_do_block=1;int ok=lp_expr(p,1);p->no_do_block=old_no_do;ok=ok&&lp_separator(p,LP_DO);size_t j=lp_emit(p,invert?SOM_IR_JTRUE:SOM_IR_JFALSE,0,0);
    if(ok)ok=lp_sequence(p)&&lp_expect(p,LP_END,"expected 'end' after loop");
    if(ok){lp_emit(p,SOM_IR_POP,0,0);lp_emit(p,SOM_IR_JUMP,loop.start,0);lp_patch(p,j,p->p->nc);
        for(size_t i=0;i<loop.nb;i++)lp_patch(p,loop.breaks[i],p->p->nc);
        lp_emit(p,SOM_IR_UNLOOP,0,0);lp_emit(p,SOM_IR_NIL,0,0);}
    p->loop=loop.outer;return ok;
}
static int lp_define(lp_parser *p){
    if(p->function!=0){lp_fail(p,LAPIS_SYNTAX,"nested method definitions are unsupported");return 0;}
    if(p->t.type!=LP_ID){lp_fail(p,LAPIS_SYNTAX,"expected method name");return 0;}
    size_t name=lp_name(p,p->t);lp_advance(p);
    if(!lp_reserve((void **)&p->p->funcs,&p->p->cf,p->p->nf+1,sizeof(som_ir_func),LP_SYMBOL_MAX)){lp_fail(p,LAPIS_MEMORY,"method table exhausted");return 0;}
    size_t f=p->p->nf++,old_n=p->nlocals,old_names[LP_LOCAL_MAX];memcpy(old_names,p->names,sizeof old_names);
    lp_loop *old_loop=p->loop;p->loop=NULL;p->nlocals=0;p->function=f;
    som_ir_func *func=&p->p->funcs[f];memset(func,0,sizeof *func);func->name=name;func->owner=p->owner;
    int parens=lp_accept(p,LP_LP);
    if(parens)lp_newlines(p);
    if((parens&&p->t.type!=LP_RP)||(!parens&&p->t.type==LP_ID)){
        do{
            if(p->t.type!=LP_ID){lp_fail(p,LAPIS_SYNTAX,"expected parameter name");break;}
            size_t x=lp_name(p,p->t);lp_advance(p);
            if(lp_local(p,x,0)!=LP_NONE){lp_fail(p,LAPIS_SYNTAX,"duplicate parameter");break;}
            lp_local(p,x,1);if(parens)lp_newlines(p);
        }while(lp_accept(p,LP_COMMA));
    }
    func->arity=p->nlocals;
    if(parens)lp_expect(p,LP_RP,"expected ')' after parameters");
    size_t skip=lp_emit(p,SOM_IR_JUMP,0,0);func->entry=p->p->nc;
    if(lp_accept(p,LP_ASSIGN)){lp_expr(p,1);}
    else if(lp_expect(p,LP_NL,"expected newline after method declaration")){lp_sequence(p);lp_expect(p,LP_END,"expected 'end' after method");}
    lp_emit(p,SOM_IR_RETURN,0,0);func=&p->p->funcs[f];func->locals=p->nlocals;func->end=p->p->nc;
    p->nlocals=old_n;memcpy(p->names,old_names,sizeof old_names);p->function=0;p->loop=old_loop;
    lp_patch(p,skip,p->p->nc);lp_emit(p,SOM_IR_DEFINE,f,0);return p->error.status==LAPIS_OK;
}
static int lp_class_def(lp_parser *p){
    if(p->function||p->owner!=LP_NONE||p->t.type!=LP_CONST){lp_fail(p,LAPIS_SYNTAX,"expected top-level class name");return 0;}
    size_t name=lp_name(p,p->t),parent=LP_NONE;lp_advance(p);
    if(lp_accept(p,LP_LT)){if(p->t.type!=LP_CONST){lp_fail(p,LAPIS_SYNTAX,"expected superclass name");return 0;}parent=lp_name(p,p->t);lp_advance(p);}
    if(!lp_reserve((void **)&p->p->classes,&p->p->ck,p->p->nk+1,sizeof(som_ir_class),LP_SYMBOL_MAX)){lp_fail(p,LAPIS_MEMORY,"class table exhausted");return 0;}
    size_t k=p->p->nk++;p->p->classes[k].name=name;p->p->classes[k].parent=parent;
    if(!lp_expect(p,LP_NL,"expected newline after class name"))return 0;
    lp_emit(p,SOM_IR_CLASS,k,0);lp_emit(p,SOM_IR_POP,0,0);p->owner=k;
    lp_newlines(p);
    while(lp_accept(p,LP_DEF)&&p->error.status==LAPIS_OK){
        if(!lp_define(p))break;
        lp_emit(p,SOM_IR_POP,0,0);lp_newlines(p);
    }
    p->owner=LP_NONE;
    if(!lp_expect(p,LP_END,"class bodies currently accept method declarations only"))return 0;
    lp_emit(p,SOM_IR_CONST,name,0);return 1;
}
static int lp_end_stmt(lp_token_type t){return t==LP_EOF||t==LP_NL||t==LP_END||t==LP_ELSE||t==LP_ELSIF||t==LP_RC;}
static int lp_command_start(lp_token_type t){return t==LP_ID||t==LP_CONST||t==LP_IVAR||t==LP_INT||t==LP_REAL||t==LP_STR||t==LP_COLON||t==LP_LC||t==LP_TRUE||t==LP_FALSE||t==LP_NIL||t==LP_SELF;}
static int lp_statement(lp_parser *p){
    if(lp_accept(p,LP_DEF))return lp_define(p);
    if(lp_accept(p,LP_CLASS))return lp_class_def(p);
    if(lp_accept(p,LP_RETURN)){
        if(!p->function||p->p->funcs[p->function].block){lp_fail(p,LAPIS_SYNTAX,"return outside method or inside block");return 0;}
        if(lp_end_stmt(p->t.type)||p->t.type==LP_IF||p->t.type==LP_UNLESS)lp_emit(p,SOM_IR_NIL,0,0);
        else if(!lp_expr(p,1))return 0;
        lp_emit(p,SOM_IR_RETURN,0,0);return 1;
    }
    if(p->t.type==LP_BREAK||p->t.type==LP_NEXT){
        lp_token_type t=p->t.type;lp_advance(p);
        if(!p->loop||(!lp_end_stmt(p->t.type)&&p->t.type!=LP_IF&&p->t.type!=LP_UNLESS)){lp_fail(p,LAPIS_SYNTAX,"only bare break/next inside a loop are supported");return 0;}
        if(t==LP_NEXT){lp_emit(p,SOM_IR_REWIND,0,0);lp_emit(p,SOM_IR_JUMP,p->loop->start,0);}
        else{if(p->loop->nb==256){lp_fail(p,LAPIS_LIMIT,"too many break sites");return 0;}p->loop->breaks[p->loop->nb++]=lp_emit(p,SOM_IR_JUMP,0,0);}
        lp_emit(p,SOM_IR_NIL,0,0);return 1;
    }
    return lp_expr(p,1);
}
/* A postfix conditional evaluates its predicate before the body, even though
 * a single-pass compiler emitted the body first. */
static int lp_statement_mod(lp_parser *p){
    size_t entry=lp_emit(p,SOM_IR_JUMP,0,0),body=p->p->nc;
    if(!lp_statement(p))return 0;
    if(p->t.type!=LP_IF&&p->t.type!=LP_UNLESS){lp_patch(p,entry,body);return 1;}
    lp_token_type when=p->t.type;lp_advance(p);
    size_t finish=lp_emit(p,SOM_IR_JUMP,0,0);lp_patch(p,entry,p->p->nc);
    if(!lp_expr(p,1))return 0;
    lp_emit(p,when==LP_IF?SOM_IR_JTRUE:SOM_IR_JFALSE,body,0);
    lp_emit(p,SOM_IR_NIL,0,0);lp_patch(p,finish,p->p->nc);return 1;
}
static int lp_sequence(lp_parser *p){
    if(!lp_enter(p))return 0;
    lp_newlines(p);int any=0;
    while(p->error.status==LAPIS_OK&&!lp_end_stmt(p->t.type)){
        if(any)lp_emit(p,SOM_IR_POP,0,0);
        if(!lp_statement_mod(p))break;
        any=1;
        if(!lp_end_stmt(p->t.type)){lp_fail(p,LAPIS_SYNTAX,"expected statement separator");break;}
        lp_newlines(p);
    }
    if(!any)lp_emit(p,SOM_IR_NIL,0,0);
    p->depth--;return p->error.status==LAPIS_OK;
}
struct lapis_program { som_ir_module ir; };
const som_ir_module *lapis_ir(const lapis_program *prog){return prog?&prog->ir:NULL;}
void lapis_program_free(lapis_program *prog){
    som_ir_module *p=prog?&prog->ir:NULL;
    if(!p)return;
    for(size_t i=0;i<p->nt;i++)free(p->texts[i].p);
    free(p->texts);free(p->code);free(p->funcs);free(p->classes);free(prog);
}
lapis_status lapis_compile(const char *s,size_t n,lapis_program **out,lapis_error *e){
    lapis_program *program=NULL;lp_parser p;memset(&p,0,sizeof p);p.owner=LP_NONE;
    if(!out||(!s&&n)||n>LP_SOURCE_MAX||(n&&memchr(s,0,n))){
        lp_error_set(&p.error,n>LP_SOURCE_MAX?LAPIS_LIMIT:LAPIS_ARGUMENT_ERROR,0,0,"invalid source");goto failed;}
    program=(lapis_program *)calloc(1,sizeof *program);p.p=program?&program->ir:NULL;
    if(!p.p||!lp_reserve((void **)&p.p->funcs,&p.p->cf,1,sizeof(som_ir_func),LP_SYMBOL_MAX)){lp_error_set(&p.error,LAPIS_MEMORY,0,0,"out of memory");goto failed;}
    memset(p.p->funcs,0,sizeof(som_ir_func));p.p->nf=1;p.p->funcs[0].owner=LP_NONE;
    p.lex.src=s?s:"";p.lex.len=n;p.lex.line=1;p.lex.col=1;
    p.t=lp_lex(&p.lex);p.next=lp_lex(&p.lex);
    if(!lp_sequence(&p)||!lp_expect(&p,LP_EOF,"unexpected token"))goto failed;
    lp_emit(&p,SOM_IR_RETURN,0,0);p.p->funcs[0].locals=p.nlocals;p.p->funcs[0].end=p.p->nc;
    if(p.error.status!=LAPIS_OK)goto failed;
    som_ir_report check=som_ir_verify(p.p);
    if(check.error){
        const som_ir_insn *at=p.p->code+(check.pc<p.p->nc?check.pc:0);
        lp_error_set(&p.error,LAPIS_RUNTIME,at->line,at->col,check.error);
        goto failed;
    }
    *out=program;if(e)*e=p.error;return LAPIS_OK;
failed:
    lapis_program_free(program);if(e)*e=p.error;return p.error.status;
}

/* VM storage. Each allocation belongs to the VM's bounded heap, reclaimed
 * together by reset/free. Native callbacks run inside the same limits. */
typedef union lp_block lp_block;
union lp_block { struct { lp_block *next; } h; max_align_t alignment; };
typedef struct { lapis_value key,value; } lp_pair;
struct lapis_object {
    lapis_type type;
    union {
        struct { char *bytes; size_t length; } text;
        struct { lapis_value *items; size_t length,capacity; } array;
        struct { lp_pair *items; size_t length,capacity; } hash;
        struct { char *name; lapis_object *parent; } klass;
        struct { lapis_object *klass; lp_pair *fields; size_t length,capacity; } instance;
    } u;
};
typedef struct { char *name; size_t min,max; lapis_native_fn fn; void *ctx; } lp_native;
typedef struct { size_t name,function; lapis_object *owner; } lp_method;
typedef struct { size_t name; lapis_object *object; } lp_constant;
struct lapis_vm {
    lapis_limits limit;
    lp_block *heap; size_t bytes,steps,depth;
    lapis_value *stack; size_t sp;
    lp_native *natives; size_t nn,cn;
    lp_method *methods; size_t nm,cm;
    lp_constant *constants; size_t nk,ck;
    lapis_object **owners;
    const som_ir_module *p;
    const som_ir_insn *current;
    lapis_error error;
    lapis_write_fn output; void *output_ctx;
    int running;
};
static lapis_status lp_vm_error(lapis_vm *vm,lapis_status s,const char *fmt,...){
    if(vm->error.status==LAPIS_OK){
        vm->error.status=s;
        if(vm->current){vm->error.line=vm->current->line;vm->error.column=vm->current->col;}
        va_list ap;va_start(ap,fmt);vsnprintf(vm->error.message,sizeof vm->error.message,fmt,ap);va_end(ap);
    }return s;
}
lapis_value lapis_nil(void){lapis_value v;memset(&v,0,sizeof v);v.type=LAPIS_NIL;return v;}
lapis_value lapis_bool(int x){lapis_value v=lapis_nil();v.type=LAPIS_BOOL;v.as.boolean=!!x;return v;}
lapis_value lapis_integer(int64_t x){lapis_value v=lapis_nil();v.type=LAPIS_INTEGER;v.as.integer=x;return v;}
lapis_value lapis_float(double x){lapis_value v=lapis_nil();v.type=LAPIS_FLOAT;v.as.real=x;return v;}
int lapis_truthy(lapis_value v){return v.type!=LAPIS_NIL&&(v.type!=LAPIS_BOOL||v.as.boolean);}
static lapis_value lp_objval(lapis_object *x){lapis_value v=lapis_nil();v.type=x->type;v.as.object=x;return v;}
lapis_limits lapis_default_limits(void){lapis_limits l={1000000,16u*1024u*1024u,4096,128};return l;}
static void *lp_heap(lapis_vm *vm,size_t n){
    if(n>SIZE_MAX-sizeof(lp_block)||n+sizeof(lp_block)>vm->limit.memory-vm->bytes){
        lp_vm_error(vm,LAPIS_LIMIT,"heap budget exhausted");return NULL;}
    lp_block *b=(lp_block *)calloc(1,sizeof *b+n);
    if(!b){lp_vm_error(vm,LAPIS_MEMORY,"out of memory");return NULL;}
    b->h.next=vm->heap;vm->heap=b;vm->bytes+=sizeof *b+n;return b+1;
}
static lapis_object *lp_object(lapis_vm *vm,lapis_type type){lapis_object *o=(lapis_object *)lp_heap(vm,sizeof *o);if(o)o->type=type;return o;}
static char *lp_copy(lapis_vm *vm,const char *s,size_t n){
    if(n==SIZE_MAX)return NULL;
    char *p=(char *)lp_heap(vm,n+1);
    if(p){if(n)memcpy(p,s,n);p[n]=0;}return p;
}
static lapis_status lp_text_value(lapis_vm *vm,lapis_type type,const char *s,size_t n,lapis_value *out){
    if(!vm||!out||(!s&&n))return LAPIS_ARGUMENT_ERROR;
    lapis_object *o=lp_object(vm,type);if(!o)return vm->error.status;
    o->u.text.bytes=lp_copy(vm,s,n);if(!o->u.text.bytes)return lp_vm_error(vm,LAPIS_LIMIT,"string too large");
    o->u.text.length=n;*out=lp_objval(o);return LAPIS_OK;
}
lapis_status lapis_string(lapis_vm *vm,const char *s,size_t n,lapis_value *out){return lp_text_value(vm,LAPIS_STRING,s,n,out);}
const char *lapis_string_data(lapis_value v,size_t *n){
    if(v.type!=LAPIS_STRING&&v.type!=LAPIS_SYMBOL)return NULL;
    if(n)*n=v.as.object->u.text.length;
    return v.as.object->u.text.bytes;
}
lapis_status lapis_array(lapis_vm *vm,const lapis_value *items,size_t n,lapis_value *out){
    if(!vm||!out||(!items&&n)||n>SIZE_MAX/sizeof(lapis_value))return LAPIS_ARGUMENT_ERROR;
    lapis_object *o=lp_object(vm,LAPIS_ARRAY);if(!o)return vm->error.status;
    if(n){o->u.array.items=(lapis_value *)lp_heap(vm,n*sizeof(lapis_value));if(!o->u.array.items)return vm->error.status;memcpy(o->u.array.items,items,n*sizeof(lapis_value));}
    o->u.array.length=o->u.array.capacity=n;*out=lp_objval(o);return LAPIS_OK;
}
size_t lapis_array_length(lapis_value v){return v.type==LAPIS_ARRAY?v.as.object->u.array.length:0;}
static int lp_index(size_t n,int64_t idx,size_t *out){
    if(idx<0){uint64_t magnitude=(uint64_t)(-(idx+1))+1;if(magnitude>n)return 0;*out=n-(size_t)magnitude;}
    else{if((uint64_t)idx>SIZE_MAX)return 0;*out=(size_t)idx;}return 1;
}
lapis_value lapis_array_get(lapis_value v,int64_t i){
    size_t index;if(v.type!=LAPIS_ARRAY||!lp_index(v.as.object->u.array.length,i,&index)||index>=v.as.object->u.array.length)return lapis_nil();
    return v.as.object->u.array.items[index];
}
static int lp_default_write(void *ctx,const char *p,size_t n){FILE *f=ctx?(FILE *)ctx:stdout;return !n||fwrite(p,1,n,f)==n;}
lapis_vm *lapis_vm_new(const lapis_limits *l){
    lapis_limits lim=l?*l:lapis_default_limits();
    if(!lim.steps||!lim.memory||!lim.stack||lim.stack>1048576||!lim.call_depth||lim.call_depth>512)return NULL;
    lapis_vm *vm=(lapis_vm *)calloc(1,sizeof *vm);if(!vm)return NULL;
    vm->limit=lim;vm->stack=(lapis_value *)calloc(lim.stack,sizeof(lapis_value));
    if(!vm->stack){free(vm);return NULL;}
    vm->output=lp_default_write;return vm;
}
void lapis_vm_reset(lapis_vm *vm){
    if(!vm||vm->running)return;
    while(vm->heap){lp_block *b=vm->heap;vm->heap=b->h.next;free(b);}
    vm->bytes=vm->steps=vm->depth=vm->sp=0;memset(&vm->error,0,sizeof vm->error);
}
void lapis_vm_free(lapis_vm *vm){
    if(!vm||vm->running)return;
    lapis_vm_reset(vm);
    for(size_t i=0;i<vm->nn;i++)free(vm->natives[i].name);
    free(vm->natives);free(vm->stack);free(vm->methods);free(vm->constants);free(vm->owners);free(vm);
}
void lapis_vm_output(lapis_vm *vm,lapis_write_fn write,void *ctx){if(vm&&!vm->running){vm->output=write?write:lp_default_write;vm->output_ctx=ctx;}}
lapis_status lapis_vm_bind(lapis_vm *vm,const char *name,size_t min,size_t max,lapis_native_fn fn,void *ctx){
    if(!vm||vm->running||!name||!*name||!fn||min>max||max>255)return LAPIS_ARGUMENT_ERROR;
    for(size_t i=0;i<vm->nn;i++)if(!strcmp(vm->natives[i].name,name)){
        vm->natives[i].min=min;vm->natives[i].max=max;vm->natives[i].fn=fn;vm->natives[i].ctx=ctx;return LAPIS_OK;}
    if(!lp_reserve((void **)&vm->natives,&vm->cn,vm->nn+1,sizeof(lp_native),LP_SYMBOL_MAX))return LAPIS_MEMORY;
    size_t n=strlen(name);char *s=(char *)malloc(n+1);if(!s)return LAPIS_MEMORY;memcpy(s,name,n+1);
    lp_native *b=vm->natives+vm->nn++;b->name=s;b->min=min;b->max=max;b->fn=fn;b->ctx=ctx;return LAPIS_OK;
}
static int lp_emit_text(lapis_vm *vm,const char *s,size_t n){
    if(!vm->output(vm->output_ctx,s,n)){lp_vm_error(vm,LAPIS_IO_ERROR,"output callback failed");return 0;}return 1;
}
static const char *lp_type_name(lapis_value v){
    static const char *names[]={"NilClass","Boolean","Integer","Float","String","Symbol","Array","Hash","Class","Object"};
    if(v.type==LAPIS_BOOL)return v.as.boolean?"TrueClass":"FalseClass";
    if(v.type==LAPIS_INSTANCE)return v.as.object->u.instance.klass->u.klass.name;
    return (unsigned)v.type<sizeof names/sizeof *names?names[v.type]:"Unknown";
}
static int lp_equal_rec(lapis_value a,lapis_value b,unsigned depth,size_t *budget);
static int lp_key_equal(lapis_value a,lapis_value b){
    if(a.type!=b.type)return 0;
    if(a.type==LAPIS_ARRAY||a.type==LAPIS_HASH)return a.as.object==b.as.object;
    size_t budget=2;return lp_equal_rec(a,b,0,&budget);
}
static int lp_equal_rec(lapis_value a,lapis_value b,unsigned depth,size_t *budget){
    if(!*budget)return 0;
    (*budget)--;
    if(a.type!=b.type){
        if(a.type==LAPIS_INTEGER&&b.type==LAPIS_FLOAT)return (long double)a.as.integer==(long double)b.as.real;
        if(b.type==LAPIS_INTEGER&&a.type==LAPIS_FLOAT)return (long double)b.as.integer==(long double)a.as.real;
        return 0;
    }
    switch(a.type){
    case LAPIS_NIL:return 1;case LAPIS_BOOL:return a.as.boolean==b.as.boolean;
    case LAPIS_INTEGER:return a.as.integer==b.as.integer;case LAPIS_FLOAT:return a.as.real==b.as.real;
    case LAPIS_STRING:case LAPIS_SYMBOL:return a.as.object->u.text.length==b.as.object->u.text.length&&!memcmp(a.as.object->u.text.bytes,b.as.object->u.text.bytes,a.as.object->u.text.length);
    case LAPIS_ARRAY:
        if(a.as.object==b.as.object)return 1;
        if(depth>=32||a.as.object->u.array.length!=b.as.object->u.array.length)return 0;
        for(size_t i=0;i<a.as.object->u.array.length;i++)if(!lp_equal_rec(a.as.object->u.array.items[i],b.as.object->u.array.items[i],depth+1,budget))return 0;
        return 1;
    case LAPIS_HASH:
        if(a.as.object==b.as.object)return 1;
        if(depth>=32||a.as.object->u.hash.length!=b.as.object->u.hash.length)return 0;
        for(size_t i=0;i<a.as.object->u.hash.length;i++){
            lp_pair *x=a.as.object->u.hash.items+i;size_t j=0;
            while(j<b.as.object->u.hash.length&&!lp_key_equal(x->key,b.as.object->u.hash.items[j].key))j++;
            if(j==b.as.object->u.hash.length||!lp_equal_rec(x->value,b.as.object->u.hash.items[j].value,depth+1,budget))return 0;
        }return 1;
    default:return a.as.object==b.as.object;
    }
}
static int lp_print(lapis_vm *vm,lapis_value v,int inspect,unsigned depth){
    char num[64];int n=0;lapis_object *o;
    if(vm->steps>=vm->limit.steps){lp_vm_error(vm,LAPIS_LIMIT,"inspection budget exhausted");return 0;}vm->steps++;
    if(depth>32)return lp_emit_text(vm,"...",3);
    switch(v.type){
    case LAPIS_NIL:return !inspect||lp_emit_text(vm,"nil",3);
    case LAPIS_BOOL:return v.as.boolean?lp_emit_text(vm,"true",4):lp_emit_text(vm,"false",5);
    case LAPIS_INTEGER:n=snprintf(num,sizeof num,"%" PRId64,v.as.integer);break;
    case LAPIS_FLOAT:
        if(isnan(v.as.real))return lp_emit_text(vm,"NaN",3);
        if(isinf(v.as.real))return v.as.real<0?lp_emit_text(vm,"-Infinity",9):lp_emit_text(vm,"Infinity",8);
        n=snprintf(num,sizeof num,"%.15g",v.as.real);if(n>0&&n<(int)sizeof num&&!strpbrk(num,".eE")){num[n++]='.';num[n++]='0';num[n]=0;}break;
    case LAPIS_STRING:case LAPIS_SYMBOL:
        o=v.as.object;
        if(!inspect)return lp_emit_text(vm,o->u.text.bytes,o->u.text.length);
        if(v.type==LAPIS_SYMBOL&&!lp_emit_text(vm,":",1))return 0;
        if(v.type==LAPIS_STRING&&!lp_emit_text(vm,"\"",1))return 0;
        for(size_t i=0;i<o->u.text.length;i++){
            char c=o->u.text.bytes[i];const char *escape=c=='\n'?"\\n":c=='\t'?"\\t":c=='\r'?"\\r":c=='\\'?"\\\\":c=='"'?"\\\"":c==0?"\\0":NULL;
            if(escape){if(!lp_emit_text(vm,escape,2))return 0;}
            else if(!lp_emit_text(vm,&c,1))return 0;
        }
        return v.type==LAPIS_SYMBOL||lp_emit_text(vm,"\"",1);
    case LAPIS_ARRAY:
        o=v.as.object;if(!lp_emit_text(vm,"[",1))return 0;
        for(size_t i=0;i<o->u.array.length;i++){if(i&&!lp_emit_text(vm,", ",2))return 0;if(!lp_print(vm,o->u.array.items[i],1,depth+1))return 0;}
        return lp_emit_text(vm,"]",1);
    case LAPIS_HASH:
        o=v.as.object;if(!lp_emit_text(vm,"{",1))return 0;
        for(size_t i=0;i<o->u.hash.length;i++){if(i&&!lp_emit_text(vm,", ",2))return 0;if(!lp_print(vm,o->u.hash.items[i].key,1,depth+1)||!lp_emit_text(vm,"=>",2)||!lp_print(vm,o->u.hash.items[i].value,1,depth+1))return 0;}
        return lp_emit_text(vm,"}",1);
    case LAPIS_CLASS:return lp_emit_text(vm,v.as.object->u.klass.name,strlen(v.as.object->u.klass.name));
    case LAPIS_INSTANCE:return lp_emit_text(vm,"#<",2)&&lp_emit_text(vm,lp_type_name(v),strlen(lp_type_name(v)))&&lp_emit_text(vm,">",1);
    }
    return n>=0&&(size_t)n<sizeof num&&lp_emit_text(vm,num,(size_t)n);
}
lapis_status lapis_inspect(lapis_vm *vm,lapis_value v){if(!vm)return LAPIS_ARGUMENT_ERROR;if(!vm->running){vm->steps=0;memset(&vm->error,0,sizeof vm->error);}return lp_print(vm,v,1,0)?LAPIS_OK:vm->error.status;}
typedef struct {char *p;size_t n,c,limit;} lp_capture;
static int lp_capture_write(void *ctx,const char *p,size_t n){
    lp_capture *b=(lp_capture *)ctx;if(n>b->limit-b->n||!lp_reserve((void **)&b->p,&b->c,b->n+n+1,1,b->limit+1))return 0;
    memcpy(b->p+b->n,p,n);b->n+=n;b->p[b->n]=0;return 1;
}
static int lp_to_string(lapis_vm *vm,lapis_value v,int inspect,lapis_value *out){
    if(!inspect&&v.type==LAPIS_STRING){*out=v;return 1;}
    lp_capture cap={NULL,0,0,vm->limit.memory-vm->bytes};if(cap.limit==SIZE_MAX)cap.limit--;
    lapis_write_fn old=vm->output;void *ctx=vm->output_ctx;vm->output=lp_capture_write;vm->output_ctx=&cap;
    int ok=lp_print(vm,v,inspect,0);vm->output=old;vm->output_ctx=ctx;
    if(ok)ok=lapis_string(vm,cap.p,cap.n,out)==LAPIS_OK;
    free(cap.p);return ok;
}
static int lp_grow_array(lapis_vm *vm,lapis_object *o,size_t n){
    if(n<=o->u.array.capacity)return 1;
    size_t c=o->u.array.capacity?o->u.array.capacity:4;
    while(c<n){if(c>SIZE_MAX/2){c=n;break;}c*=2;}
    if(c>SIZE_MAX/sizeof(lapis_value)){lp_vm_error(vm,LAPIS_LIMIT,"array too large");return 0;}
    lapis_value *items=(lapis_value *)lp_heap(vm,c*sizeof *items);if(!items)return 0;
    if(o->u.array.length)memcpy(items,o->u.array.items,o->u.array.length*sizeof *items);
    o->u.array.items=items;o->u.array.capacity=c;return 1;
}
static int lp_pairs_set(lapis_vm *vm,lp_pair **p,size_t *n,size_t *cap,lapis_value key,lapis_value val){
    for(size_t i=0;i<*n;i++)if(lp_key_equal((*p)[i].key,key)){(*p)[i].value=val;return 1;}
    if(*n==*cap){size_t c=*cap?*cap*2:4;if(c<*cap||c>SIZE_MAX/sizeof(lp_pair)){lp_vm_error(vm,LAPIS_LIMIT,"table too large");return 0;}
        lp_pair *x=(lp_pair *)lp_heap(vm,c*sizeof *x);if(!x)return 0;if(*n)memcpy(x,*p,*n*sizeof *x);*p=x;*cap=c;}
    (*p)[*n].key=key;(*p)[*n].value=val;(*n)++;return 1;
}
static lapis_value lp_pairs_get(lp_pair *p,size_t n,lapis_value key){for(size_t i=0;i<n;i++)if(lp_key_equal(p[i].key,key))return p[i].value;return lapis_nil();}
static int lp_index_get(lapis_vm *vm,lapis_value obj,lapis_value key,lapis_value *out){
    if(obj.type==LAPIS_HASH){*out=lp_pairs_get(obj.as.object->u.hash.items,obj.as.object->u.hash.length,key);return 1;}
    if((obj.type!=LAPIS_ARRAY&&obj.type!=LAPIS_STRING)||key.type!=LAPIS_INTEGER){lp_vm_error(vm,LAPIS_TYPE_ERROR,"unsupported index operation");return 0;}
    if(obj.type==LAPIS_ARRAY){*out=lapis_array_get(obj,key.as.integer);return 1;}
    size_t i,n=obj.as.object->u.text.length;
    if(!lp_index(n,key.as.integer,&i)||i>=n){*out=lapis_nil();return 1;}
    return lapis_string(vm,obj.as.object->u.text.bytes+i,1,out)==LAPIS_OK;
}
static int lp_index_set(lapis_vm *vm,lapis_value obj,lapis_value key,lapis_value val){
    lapis_object *o;
    if(obj.type==LAPIS_HASH){o=obj.as.object;return lp_pairs_set(vm,&o->u.hash.items,&o->u.hash.length,&o->u.hash.capacity,key,val);}
    if(obj.type!=LAPIS_ARRAY||key.type!=LAPIS_INTEGER){lp_vm_error(vm,LAPIS_TYPE_ERROR,"unsupported indexed assignment");return 0;}
    o=obj.as.object;size_t i;
    if(!lp_index(o->u.array.length,key.as.integer,&i)||i==SIZE_MAX){lp_vm_error(vm,LAPIS_RANGE_ERROR,"invalid array index");return 0;}
    if(!lp_grow_array(vm,o,i+1))return 0;
    while(o->u.array.length<=i)o->u.array.items[o->u.array.length++]=lapis_nil();
    o->u.array.items[i]=val;return 1;
}
static int lp_numeric(lapis_value v){return v.type==LAPIS_INTEGER||v.type==LAPIS_FLOAT;}
static double lp_double(lapis_value v){return v.type==LAPIS_INTEGER?(double)v.as.integer:v.as.real;}
static int lp_add_i(int64_t a,int64_t b,int64_t *r){
    if((b>0&&a>INT64_MAX-b)||(b<0&&a<INT64_MIN-b))return 0;
    *r=a+b;return 1;
}
static int lp_sub_i(int64_t a,int64_t b,int64_t *r){
    if((b<0&&a>INT64_MAX+b)||(b>0&&a<INT64_MIN+b))return 0;
    *r=a-b;return 1;
}
static int lp_mul_i(int64_t a,int64_t b,int64_t *r){
    if(!a||!b){*r=0;return 1;}
    if((a==-1&&b==INT64_MIN)||(b==-1&&a==INT64_MIN))return 0;
    if(a>0){if((b>0&&a>INT64_MAX/b)||(b<0&&b<INT64_MIN/a))return 0;}
    else if((b>0&&a<INT64_MIN/b)||(b<0&&a<INT64_MAX/b))return 0;
    *r=a*b;return 1;
}
static int lp_pow_i(int64_t a,uint64_t b,int64_t *r){
    int64_t v=1;while(b){if((b&1)&&!lp_mul_i(v,a,&v))return 0;b>>=1;if(b&&!lp_mul_i(a,a,&a))return 0;}*r=v;return 1;
}
static int lp_binary(lapis_vm *vm,som_ir_opcode op,lapis_value a,lapis_value b,lapis_value *out){
    if(op==SOM_IR_SHL){
        if(a.type==LAPIS_ARRAY){
            lapis_object *o=a.as.object;size_t n=o->u.array.length;
            if(n==SIZE_MAX||!lp_grow_array(vm,o,n+1))return 0;
            o->u.array.items[o->u.array.length++]=b;*out=a;return 1;
        }
        if(a.type==LAPIS_STRING&&b.type==LAPIS_STRING){
            lapis_object *o=a.as.object;lapis_value result;
            if(!lp_binary(vm,SOM_IR_ADD,a,b,&result))return 0;
            o->u.text=result.as.object->u.text;*out=a;return 1;
        }
        if(a.type==LAPIS_INTEGER&&b.type==LAPIS_INTEGER&&b.as.integer>=0&&b.as.integer<64){
            int64_t n=a.as.integer;for(int64_t i=0;i<b.as.integer;i++)if(!lp_mul_i(n,2,&n)){lp_vm_error(vm,LAPIS_RANGE_ERROR,"integer overflow");return 0;}*out=lapis_integer(n);return 1;
        }
        lp_vm_error(vm,LAPIS_TYPE_ERROR,"unsupported left shift");return 0;
    }
    if(op==SOM_IR_EQ||op==SOM_IR_NE){
        size_t budget=vm->limit.steps-vm->steps,initial=budget;int equal=lp_equal_rec(a,b,0,&budget);
        vm->steps+=initial-budget;if(!budget){lp_vm_error(vm,LAPIS_LIMIT,"comparison budget exhausted");return 0;}
        *out=lapis_bool(equal==(op==SOM_IR_EQ));return 1;
    }
    if(a.type==LAPIS_STRING&&b.type==LAPIS_STRING){
        lapis_object *x=a.as.object,*y=b.as.object;
        size_t n=x->u.text.length,m=y->u.text.length;
        if(op==SOM_IR_ADD){if(n>SIZE_MAX-m||n+m==SIZE_MAX){lp_vm_error(vm,LAPIS_LIMIT,"string too large");return 0;}
            lapis_object *o=lp_object(vm,LAPIS_STRING);if(!o)return 0;
            char *p=(char *)lp_heap(vm,n+m+1);if(!p)return 0;
            memcpy(p,x->u.text.bytes,n);memcpy(p+n,y->u.text.bytes,m);o->u.text.bytes=p;o->u.text.length=n+m;*out=lp_objval(o);return 1;}
        int c=memcmp(x->u.text.bytes,y->u.text.bytes,n<m?n:m);if(!c)c=(n>m)-(n<m);
        if(op>=SOM_IR_LT&&op<=SOM_IR_GE){*out=lapis_bool(op==SOM_IR_LT?c<0:op==SOM_IR_LE?c<=0:op==SOM_IR_GT?c>0:c>=0);return 1;}
    }
    if(a.type==LAPIS_ARRAY&&b.type==LAPIS_ARRAY&&op==SOM_IR_ADD){
        size_t n=a.as.object->u.array.length,m=b.as.object->u.array.length;
        if(n>SIZE_MAX-m){lp_vm_error(vm,LAPIS_LIMIT,"array too large");return 0;}
        if(lapis_array(vm,NULL,0,out)!=LAPIS_OK||!lp_grow_array(vm,out->as.object,n+m))return 0;
        lapis_object *o=out->as.object;if(n)memcpy(o->u.array.items,a.as.object->u.array.items,n*sizeof(lapis_value));if(m)memcpy(o->u.array.items+n,b.as.object->u.array.items,m*sizeof(lapis_value));o->u.array.length=n+m;return 1;
    }
    if(!lp_numeric(a)||!lp_numeric(b)){lp_vm_error(vm,LAPIS_TYPE_ERROR,"unsupported operands: %s and %s",lp_type_name(a),lp_type_name(b));return 0;}
    if(op>=SOM_IR_LT&&op<=SOM_IR_GE){
        long double x=a.type==LAPIS_INTEGER?(long double)a.as.integer:a.as.real,y=b.type==LAPIS_INTEGER?(long double)b.as.integer:b.as.real;
        *out=lapis_bool(op==SOM_IR_LT?x<y:op==SOM_IR_LE?x<=y:op==SOM_IR_GT?x>y:x>=y);return 1;
    }
    if(a.type==LAPIS_INTEGER&&b.type==LAPIS_INTEGER&&(op!=SOM_IR_POW||b.as.integer>=0)){
        int64_t x=a.as.integer,y=b.as.integer,z=0;int ok=1;
        switch(op){case SOM_IR_ADD:ok=lp_add_i(x,y,&z);break;case SOM_IR_SUB:ok=lp_sub_i(x,y,&z);break;
        case SOM_IR_MUL:ok=lp_mul_i(x,y,&z);break;case SOM_IR_POW:ok=lp_pow_i(x,(uint64_t)y,&z);break;
        case SOM_IR_DIV:case SOM_IR_MOD:
            if(!y){lp_vm_error(vm,LAPIS_ZERO_DIVISION,"divided by zero");return 0;}
            if(x==INT64_MIN&&y==-1){if(op==SOM_IR_MOD)z=0;else ok=0;}
            else{int64_t q=x/y,r=x%y;if(r&&((r<0)!=(y<0))){q--;r+=y;}z=op==SOM_IR_DIV?q:r;}break;
        default:ok=0;break;}
        if(!ok){lp_vm_error(vm,LAPIS_RANGE_ERROR,"integer overflow");return 0;}*out=lapis_integer(z);return 1;
    }
    double x=lp_double(a),y=lp_double(b),z;
    switch(op){case SOM_IR_ADD:z=x+y;break;case SOM_IR_SUB:z=x-y;break;case SOM_IR_MUL:z=x*y;break;case SOM_IR_DIV:z=x/y;break;
    case SOM_IR_MOD:if(y==0){lp_vm_error(vm,LAPIS_ZERO_DIVISION,"divided by zero");return 0;}z=fmod(x,y);if(z&&((z<0)!=(y<0)))z+=y;break;
    case SOM_IR_POW:z=pow(x,y);break;default:lp_vm_error(vm,LAPIS_RUNTIME,"invalid arithmetic opcode");return 0;}
    *out=lapis_float(z);return 1;
}
static const char *lp_name_at(lapis_vm *vm,size_t name){return vm->p->texts[name].p;}
static lapis_object *lp_constant_get(lapis_vm *vm,size_t name){
    for(size_t i=vm->nk;i>0;i--)if(vm->constants[i-1].name==name)return vm->constants[i-1].object;
    return NULL;
}
static size_t lp_find_method(lapis_vm *vm,lapis_object *owner,size_t name){
    for(lapis_object *k=owner;k;k=k->u.klass.parent)
        for(size_t i=vm->nm;i>0;i--)if(vm->methods[i-1].name==name&&vm->methods[i-1].owner==k)return vm->methods[i-1].function;
    if(!owner)for(size_t i=vm->nm;i>0;i--)if(vm->methods[i-1].name==name&&!vm->methods[i-1].owner)return vm->methods[i-1].function;
    return LP_NONE;
}
static int lp_execute_frame(lapis_vm *,size_t,lapis_value,const lapis_value *,size_t,lapis_value *,lapis_value *);
static int lp_execute(lapis_vm *vm,size_t index,lapis_value self,const lapis_value *args,size_t argc,lapis_value *out){
    return lp_execute_frame(vm,index,self,args,argc,out,NULL);
}
static int lp_arity(lapis_vm *vm,const char *name,size_t n,size_t min,size_t max){
    if(n>=min&&n<=max)return 1;
    lp_vm_error(vm,LAPIS_ARGUMENT_ERROR,"wrong number of arguments for %s (got %zu, expected %zu..%zu)",name,n,min,max);return 0;
}
static int lp_puts(lapis_vm *vm,lapis_value v,unsigned depth){
    if(depth>32)return lp_emit_text(vm,"[...]\n",6);
    if(v.type==LAPIS_ARRAY){lapis_object *o=v.as.object;for(size_t i=0;i<o->u.array.length;i++)if(!lp_puts(vm,o->u.array.items[i],depth+1))return 0;return 1;}
    if(!lp_print(vm,v,0,0))return 0;
    if(v.type==LAPIS_STRING){lapis_object *o=v.as.object;if(o->u.text.length&&o->u.text.bytes[o->u.text.length-1]=='\n')return 1;}
    return lp_emit_text(vm,"\n",1);
}
static int lp_dispatch(lapis_vm *vm,lapis_value recv,size_t name,const lapis_value *args,size_t n,lapis_value *out){
    const char *s=lp_name_at(vm,name);
    lapis_object *owner=recv.type==LAPIS_INSTANCE?recv.as.object->u.instance.klass:NULL;
    size_t f=lp_find_method(vm,owner,name);
    if((owner||recv.type==LAPIS_NIL)&&f!=LP_NONE)return lp_execute(vm,f,recv,args,n,out);
    if(recv.type==LAPIS_CLASS&&!strcmp(s,"new")){
        lapis_object *o=lp_object(vm,LAPIS_INSTANCE);if(!o)return 0;o->u.instance.klass=recv.as.object;lapis_value instance=lp_objval(o);
        size_t init=LP_NONE;
        for(lapis_object *k=recv.as.object;k&&init==LP_NONE;k=k->u.klass.parent)
            for(size_t i=vm->nm;i>0;i--)if(vm->methods[i-1].owner==k&&!strcmp(lp_name_at(vm,vm->methods[i-1].name),"initialize")){init=vm->methods[i-1].function;break;}
        if(init!=LP_NONE){lapis_value ignored;if(!lp_execute(vm,init,instance,args,n,&ignored))return 0;}
        else if(!lp_arity(vm,s,n,0,0))return 0;
        *out=instance;return 1;
    }
    if(recv.type==LAPIS_NIL||recv.type==LAPIS_INSTANCE){
        for(size_t i=0;i<vm->nn;i++)if(!strcmp(vm->natives[i].name,s)){
            lp_native *b=vm->natives+i;if(!lp_arity(vm,s,n,b->min,b->max))return 0;
            lapis_status status=b->fn(vm,recv,n,args,out,b->ctx);
            if(status!=LAPIS_OK){lp_vm_error(vm,status,"native function %s failed",s);return 0;}return vm->error.status==LAPIS_OK;
        }
        if(!strcmp(s,"puts")||!strcmp(s,"print")||!strcmp(s,"p")){
            if(!strcmp(s,"puts")){if(!n&&!lp_emit_text(vm,"\n",1))return 0;for(size_t i=0;i<n;i++)if(!lp_puts(vm,args[i],0))return 0;*out=lapis_nil();}
            else if(!strcmp(s,"print")){for(size_t i=0;i<n;i++)if(!lp_print(vm,args[i],0,0))return 0;*out=lapis_nil();}
            else{for(size_t i=0;i<n;i++)if(!lp_print(vm,args[i],1,0)||!lp_emit_text(vm,"\n",1))return 0;if(n>1)return lapis_array(vm,args,n,out)==LAPIS_OK;*out=n?args[0]:lapis_nil();}
            return 1;}
        if(!strcmp(s,"raise")){if(!lp_arity(vm,s,n,0,1))return 0;lapis_value str;if(n&&lp_to_string(vm,args[0],0,&str))lp_vm_error(vm,LAPIS_RUNTIME,"%s",str.as.object->u.text.bytes);else lp_vm_error(vm,LAPIS_RUNTIME,"RuntimeError");return 0;}
    }
    if(!strcmp(s,"nil?")){if(!lp_arity(vm,s,n,0,0))return 0;*out=lapis_bool(recv.type==LAPIS_NIL);return 1;}
    if(!strcmp(s,"to_s")||!strcmp(s,"inspect")){
        if(!lp_arity(vm,s,n,0,0))return 0;
        return lp_to_string(vm,recv,!strcmp(s,"inspect"),out);
    }
    if(!strcmp(s,"class_name")){
        if(!lp_arity(vm,s,n,0,0))return 0;
        const char *t=lp_type_name(recv);return lapis_string(vm,t,strlen(t),out)==LAPIS_OK;
    }
    if(!strcmp(s,"to_i")){
        if(!lp_arity(vm,s,n,0,0))return 0;
        if(recv.type==LAPIS_INTEGER){*out=recv;return 1;}
        if(recv.type==LAPIS_NIL){*out=lapis_integer(0);return 1;}
        if(recv.type==LAPIS_FLOAT){if(!isfinite(recv.as.real)||recv.as.real< -0x1p63||recv.as.real>=0x1p63){lp_vm_error(vm,LAPIS_RANGE_ERROR,"float out of integer range");return 0;}*out=lapis_integer((int64_t)recv.as.real);return 1;}
        if(recv.type==LAPIS_STRING){errno=0;intmax_t v=strtoimax(recv.as.object->u.text.bytes,NULL,10);if(errno||v<INT64_MIN||v>INT64_MAX){lp_vm_error(vm,LAPIS_RANGE_ERROR,"string integer out of range");return 0;}*out=lapis_integer((int64_t)v);return 1;}
    }
    if(!strcmp(s,"to_f")){
        if(!lp_arity(vm,s,n,0,0))return 0;
        if(lp_numeric(recv)){*out=lapis_float(lp_double(recv));return 1;}
        if(recv.type==LAPIS_NIL){*out=lapis_float(0);return 1;}
        if(recv.type==LAPIS_STRING){*out=lapis_float(strtod(recv.as.object->u.text.bytes,NULL));return 1;}
    }
    if(recv.type==LAPIS_STRING||recv.type==LAPIS_SYMBOL){
        lapis_object *o=recv.as.object;size_t len=o->u.text.length;
        if(!strcmp(s,"length")||!strcmp(s,"size")||!strcmp(s,"bytesize")||!strcmp(s,"empty?")){
            if(!lp_arity(vm,s,n,0,0))return 0;
            *out=!strcmp(s,"empty?")?lapis_bool(!len):lapis_integer((int64_t)len);return 1;}
        if(!strcmp(s,"upcase")||!strcmp(s,"downcase")){
            if(!lp_arity(vm,s,n,0,0)||lapis_string(vm,o->u.text.bytes,len,out)!=LAPIS_OK)return 0;
            char *x=out->as.object->u.text.bytes;for(size_t i=0;i<len;i++)x[i]=(char)(!strcmp(s,"upcase")?toupper((unsigned char)x[i]):tolower((unsigned char)x[i]));return 1;}
    }
    if(recv.type==LAPIS_ARRAY){
        lapis_object *o=recv.as.object;size_t len=o->u.array.length;
        if(!strcmp(s,"length")||!strcmp(s,"size")||!strcmp(s,"empty?")){
            if(!lp_arity(vm,s,n,0,0))return 0;
            *out=!strcmp(s,"empty?")?lapis_bool(!len):lapis_integer((int64_t)len);return 1;}
        if(!strcmp(s,"push")||!strcmp(s,"append")){
            if(n>SIZE_MAX-len||!lp_grow_array(vm,o,len+n))return 0;
            if(n)memcpy(o->u.array.items+len,args,n*sizeof *args);
            o->u.array.length+=n;*out=recv;return 1;}
        if(!strcmp(s,"pop")||!strcmp(s,"first")||!strcmp(s,"last")){
            if(!lp_arity(vm,s,n,0,0))return 0;
            *out=len?o->u.array.items[!strcmp(s,"first")?0:len-1]:lapis_nil();if(len&&!strcmp(s,"pop"))o->u.array.length--;return 1;}
        if(!strcmp(s,"include?")){
            if(!lp_arity(vm,s,n,1,1))return 0;
            int found=0;size_t budget=vm->limit.steps-vm->steps,initial=budget;
            for(size_t i=0;i<len&&budget;i++)if(lp_equal_rec(o->u.array.items[i],args[0],0,&budget)){found=1;break;}
            vm->steps+=initial-budget;if(!budget){lp_vm_error(vm,LAPIS_LIMIT,"comparison budget exhausted");return 0;}
            *out=lapis_bool(found);return 1;}
        if(!strcmp(s,"reverse")){
            if(!lp_arity(vm,s,n,0,0)||lapis_array(vm,o->u.array.items,len,out)!=LAPIS_OK)return 0;
            lapis_value *p=out->as.object->u.array.items;for(size_t i=0;i<len/2;i++){lapis_value tmp=p[i];p[i]=p[len-i-1];p[len-i-1]=tmp;}return 1;}
    }
    if(recv.type==LAPIS_HASH){
        lapis_object *o=recv.as.object;size_t len=o->u.hash.length;
        if(!strcmp(s,"length")||!strcmp(s,"size")||!strcmp(s,"empty?")){
            if(!lp_arity(vm,s,n,0,0))return 0;
            *out=!strcmp(s,"empty?")?lapis_bool(!len):lapis_integer((int64_t)len);return 1;}
        if(!strcmp(s,"keys")||!strcmp(s,"values")){
            if(!lp_arity(vm,s,n,0,0)||lapis_array(vm,NULL,0,out)!=LAPIS_OK||!lp_grow_array(vm,out->as.object,len))return 0;
            for(size_t i=0;i<len;i++)out->as.object->u.array.items[i]=!strcmp(s,"keys")?o->u.hash.items[i].key:o->u.hash.items[i].value;
            out->as.object->u.array.length=len;return 1;}
        if(!strcmp(s,"key?")||!strcmp(s,"has_key?")){
            if(!lp_arity(vm,s,n,1,1))return 0;
            int found=0;for(size_t i=0;i<len;i++)if(lp_key_equal(o->u.hash.items[i].key,args[0])){found=1;break;}*out=lapis_bool(found);return 1;}
    }
    if(recv.type==LAPIS_INTEGER&&(!strcmp(s,"even?")||!strcmp(s,"odd?"))){
        if(!lp_arity(vm,s,n,0,0))return 0;
        *out=lapis_bool((recv.as.integer%2!=0)==(!strcmp(s,"odd?")));return 1;}
    lp_vm_error(vm,LAPIS_NAME_ERROR,"undefined method '%s' for %s",s,lp_type_name(recv));return 0;
}
static int lp_push(lapis_vm *vm,lapis_value v){
    if(vm->sp>=vm->limit.stack){lp_vm_error(vm,LAPIS_LIMIT,"operand stack exhausted");return 0;}vm->stack[vm->sp++]=v;return 1;
}
static int lp_need(lapis_vm *vm,size_t base,size_t count){
    if(vm->sp<base||vm->sp-base<count){lp_vm_error(vm,LAPIS_RUNTIME,"bytecode stack underflow");return 0;}return 1;
}
/* Synchronous lexical blocks for built-in iterators. */
static int lp_block_dispatch(lapis_vm *vm,lapis_value recv,size_t name,const lapis_value *args,size_t n,size_t block,lapis_value self,lapis_value *locals,lapis_value *out){
    const char *s=lp_name_at(vm,name);
    if(recv.type==LAPIS_INTEGER&&!strcmp(s,"times")){
        if(!lp_arity(vm,s,n,0,0))return 0;
        for(int64_t i=0;i<recv.as.integer;i++){lapis_value arg=lapis_integer(i),v;if(!lp_execute_frame(vm,block,self,&arg,1,&v,locals))return 0;}
        *out=recv;return 1;
    }
    if(recv.type==LAPIS_ARRAY){
        int each=!strcmp(s,"each"),map=!strcmp(s,"map")||!strcmp(s,"collect"),select=!strcmp(s,"select"),reduce=!strcmp(s,"reduce")||!strcmp(s,"inject");
        if(each||map||select||reduce){
            if(!lp_arity(vm,s,n,0,reduce?1:0))return 0;
            lapis_object *o=recv.as.object;size_t len=o->u.array.length;
            lapis_value result=recv,acc=n?args[0]:lapis_nil();size_t i=0;
            if(map||select){if(lapis_array(vm,NULL,0,&result)!=LAPIS_OK)return 0;}
            if(reduce&&!n&&len){acc=o->u.array.items[0];i=1;}
            for(;i<len&&i<o->u.array.length;i++){
                lapis_value arg[2],v;arg[0]=reduce?acc:o->u.array.items[i];arg[1]=o->u.array.items[i];
                if(!lp_execute_frame(vm,block,self,arg,reduce?2:1,&v,locals))return 0;
                if(reduce)acc=v;
                else if(map||(select&&lapis_truthy(v))){lapis_object *r=result.as.object;size_t j=r->u.array.length;
                    if(j==SIZE_MAX||!lp_grow_array(vm,r,j+1))return 0;
                    r->u.array.items[r->u.array.length++]=map?v:arg[0];}
            }
            *out=reduce?acc:result;return 1;
        }
    }
    if(recv.type==LAPIS_HASH&&!strcmp(s,"each")){
        if(!lp_arity(vm,s,n,0,0))return 0;
        lapis_object *o=recv.as.object;size_t len=o->u.hash.length;
        for(size_t i=0;i<len;i++){lapis_value arg[2]={o->u.hash.items[i].key,o->u.hash.items[i].value},v;if(!lp_execute_frame(vm,block,self,arg,2,&v,locals))return 0;}
        *out=recv;return 1;
    }
    lp_vm_error(vm,LAPIS_NAME_ERROR,"method '%s' does not support a block",s);return 0;
}
static int lp_execute_frame(lapis_vm *vm,size_t index,lapis_value self,const lapis_value *args,size_t argc,lapis_value *out,lapis_value *capture){
    const som_ir_func *f=vm->p->funcs+index;
    if(!f->block&&argc!=f->arity){lp_vm_error(vm,LAPIS_ARGUMENT_ERROR,"wrong number of method arguments (got %zu, expected %zu)",argc,f->arity);return 0;}
    if(vm->depth>=vm->limit.call_depth){lp_vm_error(vm,LAPIS_LIMIT,"call depth exhausted");return 0;}
    vm->depth++;
    lapis_value local[LP_LOCAL_MAX];for(size_t i=0;i<f->locals;i++)local[i]=lapis_nil();
    if(f->captured&&capture)memcpy(local,capture,f->captured*sizeof *local);
    size_t copy=argc<f->arity?argc:f->arity;
    if(copy)memcpy(local+f->captured,args,copy*sizeof *args);
    size_t base=vm->sp,pc=f->entry,marks[LP_PARSE_DEPTH],nmarks=0;int ok=0;
    const som_ir_insn *caller=vm->current;
    while(pc<f->end&&vm->error.status==LAPIS_OK){
        const som_ir_insn *in=vm->p->code+pc++;vm->current=in;
        if(vm->steps>=vm->limit.steps){lp_vm_error(vm,LAPIS_LIMIT,"instruction budget exhausted");break;}vm->steps++;
        lapis_value a,b,v=lapis_nil();size_t k,n;lapis_object *o;
        switch(in->op){
        case SOM_IR_NIL:if(!lp_push(vm,v))goto done;break;
        case SOM_IR_TRUE:case SOM_IR_FALSE:if(!lp_push(vm,lapis_bool(in->op==SOM_IR_TRUE)))goto done;break;
        case SOM_IR_INT:if(!lp_push(vm,lapis_integer(in->integer)))goto done;break;
        case SOM_IR_FLOAT:if(!lp_push(vm,lapis_float(in->real)))goto done;break;
        case SOM_IR_STRING:case SOM_IR_SYMBOL:
            if(lp_text_value(vm,in->op==SOM_IR_STRING?LAPIS_STRING:LAPIS_SYMBOL,vm->p->texts[in->a].p,vm->p->texts[in->a].n,&v)!=LAPIS_OK||!lp_push(vm,v))goto done;
            break;
        case SOM_IR_SELF:if(!lp_push(vm,self))goto done;break;
        case SOM_IR_LOAD:if(!lp_push(vm,local[in->a]))goto done;break;
        case SOM_IR_STORE:if(!lp_need(vm,base,1))goto done;local[in->a]=vm->stack[vm->sp-1];break;
        case SOM_IR_IVGET:case SOM_IR_IVSET:{
            if(self.type!=LAPIS_INSTANCE){lp_vm_error(vm,LAPIS_TYPE_ERROR,"instance variable needs an object receiver");goto done;}
            o=self.as.object;const char *name=lp_name_at(vm,in->a);size_t len=vm->p->texts[in->a].n;
            /* Lookup by borrowed text, allocate a new key only on insertion. */
            size_t i=0;for(;i<o->u.instance.length;i++){lapis_object *key=o->u.instance.fields[i].key.as.object;if(key->u.text.length==len&&!memcmp(key->u.text.bytes,name,len))break;}
            if(in->op==SOM_IR_IVGET){if(i<o->u.instance.length)v=o->u.instance.fields[i].value;if(!lp_push(vm,v))goto done;}
            else{if(!lp_need(vm,base,1))goto done;v=vm->stack[vm->sp-1];
                if(i<o->u.instance.length)o->u.instance.fields[i].value=v;
                else{if(lapis_string(vm,name,len,&a)!=LAPIS_OK||!lp_pairs_set(vm,&o->u.instance.fields,&o->u.instance.length,&o->u.instance.capacity,a,v))goto done;}}
            break;}
        case SOM_IR_CONST:o=lp_constant_get(vm,in->a);if(!o){lp_vm_error(vm,LAPIS_NAME_ERROR,"uninitialized constant %s",lp_name_at(vm,in->a));goto done;}if(!lp_push(vm,lp_objval(o)))goto done;break;
        case SOM_IR_POP:if(!lp_need(vm,base,1))goto done;vm->sp--;break;
        case SOM_IR_DUP:if(!lp_need(vm,base,1)||!lp_push(vm,vm->stack[vm->sp-1]))goto done;break;
        case SOM_IR_ARRAY:
            n=in->a;if(!lp_need(vm,base,n)||lapis_array(vm,vm->stack+vm->sp-n,n,&v)!=LAPIS_OK)goto done;vm->sp-=n;if(!lp_push(vm,v))goto done;break;
        case SOM_IR_HASH:
            n=in->a;if(n>SIZE_MAX/2||!lp_need(vm,base,n*2))goto done;
            o=lp_object(vm,LAPIS_HASH);if(!o)goto done;vm->sp-=n*2;
            for(size_t i=0;i<n;i++)if(!lp_pairs_set(vm,&o->u.hash.items,&o->u.hash.length,&o->u.hash.capacity,vm->stack[vm->sp+2*i],vm->stack[vm->sp+2*i+1]))goto done;
            if(!lp_push(vm,lp_objval(o)))goto done;
            break;
        case SOM_IR_INDEX:
            if(!lp_need(vm,base,2))goto done;
            b=vm->stack[--vm->sp];a=vm->stack[--vm->sp];if(!lp_index_get(vm,a,b,&v)||!lp_push(vm,v))goto done;break;
        case SOM_IR_SETINDEX:
            if(!lp_need(vm,base,3))goto done;
            v=vm->stack[--vm->sp];b=vm->stack[--vm->sp];a=vm->stack[--vm->sp];if(!lp_index_set(vm,a,b,v)||!lp_push(vm,v))goto done;break;
        case SOM_IR_SHL:case SOM_IR_ADD:case SOM_IR_SUB:case SOM_IR_MUL:case SOM_IR_DIV:case SOM_IR_MOD:case SOM_IR_POW:case SOM_IR_EQ:case SOM_IR_NE:case SOM_IR_LT:case SOM_IR_LE:case SOM_IR_GT:case SOM_IR_GE:
            if(!lp_need(vm,base,2))goto done;
            b=vm->stack[--vm->sp];a=vm->stack[--vm->sp];if(!lp_binary(vm,in->op,a,b,&v)||!lp_push(vm,v))goto done;break;
        case SOM_IR_NEG:case SOM_IR_POS:case SOM_IR_NOT:
            if(!lp_need(vm,base,1))goto done;
            a=vm->stack[vm->sp-1];if(in->op==SOM_IR_NOT)v=lapis_bool(!lapis_truthy(a));
            else if(!lp_numeric(a)){lp_vm_error(vm,LAPIS_TYPE_ERROR,"unary operator requires numeric operand");goto done;}
            else if(in->op==SOM_IR_POS)v=a;
            else if(a.type==LAPIS_FLOAT)v=lapis_float(-a.as.real);
            else{if(a.as.integer==INT64_MIN){lp_vm_error(vm,LAPIS_RANGE_ERROR,"integer overflow");goto done;}v=lapis_integer(-a.as.integer);}
            vm->stack[vm->sp-1]=v;break;
        case SOM_IR_JUMP:pc=in->a;break;
        case SOM_IR_JFALSE:case SOM_IR_JTRUE:
            if(!lp_need(vm,base,1))goto done;
            if(lapis_truthy(vm->stack[--vm->sp])==(in->op==SOM_IR_JTRUE))pc=in->a;
            break;
        case SOM_IR_AND:case SOM_IR_OR:
            if(!lp_need(vm,base,1))goto done;
            if(lapis_truthy(vm->stack[vm->sp-1])==(in->op==SOM_IR_OR))pc=in->a;else vm->sp--;
            break;
        case SOM_IR_CALL:
            n=in->b;if(!lp_need(vm,base,n+1))goto done;k=vm->sp-n-1;
            a=vm->stack[k];
            if(!lp_dispatch(vm,a,in->a,vm->stack+k+1,n,&v))goto done;
            vm->sp=k;if(!lp_push(vm,v))goto done;break;
        case SOM_IR_DEFINE:{
            const som_ir_func *m=vm->p->funcs+in->a;
            lapis_object *method_owner=m->owner==LP_NONE?NULL:vm->owners[m->owner];
            size_t slot=0;while(slot<vm->nm&&(vm->methods[slot].name!=m->name||vm->methods[slot].owner!=method_owner))slot++;
            if(slot==vm->nm){
                if(!lp_reserve((void **)&vm->methods,&vm->cm,vm->nm+1,sizeof(lp_method),LP_SYMBOL_MAX)){lp_vm_error(vm,LAPIS_MEMORY,"method table exhausted");goto done;}
                vm->nm++;
            }
            lp_method *d=vm->methods+slot;d->name=m->name;d->function=in->a;d->owner=method_owner;
            if(lp_text_value(vm,LAPIS_SYMBOL,vm->p->texts[m->name].p,vm->p->texts[m->name].n,&v)!=LAPIS_OK||!lp_push(vm,v))goto done;
            break;}
        case SOM_IR_CLASS:{
            const som_ir_class *c=vm->p->classes+in->a;
            lapis_object *parent=c->parent==LP_NONE?NULL:lp_constant_get(vm,c->parent);
            if(c->parent!=LP_NONE&&!parent){lp_vm_error(vm,LAPIS_NAME_ERROR,"unknown superclass %s",lp_name_at(vm,c->parent));goto done;}
            o=lp_constant_get(vm,c->name);
            if(o){if(parent&&o->u.klass.parent!=parent){lp_vm_error(vm,LAPIS_TYPE_ERROR,"superclass mismatch");goto done;}}
            else{
                o=lp_object(vm,LAPIS_CLASS);if(!o)goto done;
                o->u.klass.parent=parent;o->u.klass.name=lp_copy(vm,lp_name_at(vm,c->name),vm->p->texts[c->name].n);if(!o->u.klass.name)goto done;
                if(!lp_reserve((void **)&vm->constants,&vm->ck,vm->nk+1,sizeof(lp_constant),LP_SYMBOL_MAX)){lp_vm_error(vm,LAPIS_MEMORY,"constant table exhausted");goto done;}
                vm->constants[vm->nk].name=c->name;vm->constants[vm->nk++].object=o;}
            vm->owners[in->a]=o;if(!lp_push(vm,lp_objval(o)))goto done;break;}
        case SOM_IR_LOOP:
            if(nmarks==LP_PARSE_DEPTH){lp_vm_error(vm,LAPIS_LIMIT,"loop nesting exhausted");goto done;}marks[nmarks++]=vm->sp;break;
        case SOM_IR_UNLOOP:case SOM_IR_REWIND:
            if(!nmarks){lp_vm_error(vm,LAPIS_RUNTIME,"invalid loop transfer");goto done;}
            vm->sp=marks[nmarks-1];if(in->op==SOM_IR_UNLOOP)nmarks--;break;
        case SOM_IR_BLOCKCALL:
            n=in->b;if(!lp_need(vm,base,n+1))goto done;k=vm->sp-n-1;
            if(!lp_block_dispatch(vm,vm->stack[k],in->a,vm->stack+k+1,n,(size_t)in->integer,self,local,&v))goto done;
            vm->sp=k;if(!lp_push(vm,v))goto done;break;
        case SOM_IR_RETURN:
            if(!lp_need(vm,base,1))goto done;
            *out=vm->stack[vm->sp-1];ok=1;goto done;
        }
    }
    if(vm->error.status==LAPIS_OK)lp_vm_error(vm,LAPIS_RUNTIME,"method fell off bytecode");
done:
    if(capture&&f->captured)memcpy(capture,local,f->captured*sizeof *local);
    vm->current=caller;vm->sp=base;vm->depth--;return ok;
}
lapis_status lapis_run(lapis_vm *vm,const lapis_program *prog,lapis_value *out,lapis_error *e){
    lapis_error invalid;memset(&invalid,0,sizeof invalid);
    if(!vm||!prog||!out||vm->running){lp_error_set(&invalid,LAPIS_ARGUMENT_ERROR,0,0,"invalid or reentrant run");if(e)*e=invalid;return invalid.status;}
    vm->running=1;vm->p=lapis_ir(prog);
    memset(&vm->error,0,sizeof vm->error);vm->steps=vm->sp=vm->depth=vm->nm=vm->nk=0;vm->current=NULL;
    free(vm->owners);vm->owners=(lapis_object **)calloc(vm->p->nk?vm->p->nk:1,sizeof *vm->owners);
    lapis_value result=lapis_nil();int ok=0;
    if(!vm->owners)lp_vm_error(vm,LAPIS_MEMORY,"out of memory");
    else ok=lp_execute(vm,0,lapis_nil(),NULL,0,&result);
    vm->p=NULL;vm->current=NULL;vm->running=0;vm->nm=vm->nk=0;
    if(ok)*out=result;
    if(e)*e=vm->error;
    return vm->error.status;
}
lapis_status lapis_eval(lapis_vm *vm,const char *s,size_t n,lapis_value *out,lapis_error *e){
    lapis_program *p=NULL;lapis_status st=lapis_compile(s,n,&p,e);if(st!=LAPIS_OK)return st;
    st=lapis_run(vm,p,out,e);lapis_program_free(p);return st;
}
int lapis_disassemble(const lapis_program *prog,FILE *out){
    const som_ir_module *p=lapis_ir(prog);
    if(!p||!out)return 0;
    for(size_t i=0;i<p->nc;i++){
        const som_ir_insn *in=p->code+i;
        if(fprintf(out,"%06zu %4zu:%-3zu %-10s %zu %zu",i,in->line,in->col,som_ir_name(in->op),in->a,in->b)<0)return 0;
        if(in->op==SOM_IR_INT&&fprintf(out," %" PRId64,in->integer)<0)return 0;
        if(in->op==SOM_IR_FLOAT&&fprintf(out," %.17g",in->real)<0)return 0;
        if((in->op==SOM_IR_CALL||in->op==SOM_IR_BLOCKCALL||in->op==SOM_IR_CONST||in->op==SOM_IR_IVGET||in->op==SOM_IR_IVSET)&&fprintf(out," ; %s",p->texts[in->a].p)<0)return 0;
        if(fputc('\n',out)==EOF)return 0;
    }return !ferror(out);
}
#undef LP_NONE
#undef LP_SOURCE_MAX
#undef LP_CODE_MAX
#undef LP_SYMBOL_MAX
#undef LP_LOCAL_MAX
#undef LP_PARSE_DEPTH
#ifdef __cplusplus
}
#endif
#endif /* LAPIS_IMPLEMENTATION */
