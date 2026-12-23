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
