#include "sysml.h"
#include <inttypes.h>
Expr *expr_new(Arena *a, ExprKind kind, Span span) {
    Expr *e=arena_alloc(a,sizeof(*e)); e->kind=kind; e->span=span; return e;
}
Decl *decl_new(Arena *a, DeclKind kind, Span span, const char *name) {
    Decl *d=arena_alloc(a,sizeof(*d)); d->kind=kind; d->span=span; d->name=name; return d;
}
static void type_dump(FILE *out, const TypeSyntax *t) {
    if(!t) { fputs("_",out); return; }
    if(t->kind==TS_NAME) { fputs(t->name,out); return; }
    fputc('(',out);
    for(size_t i=0;i<t->count;++i) { if(i) fputs(", ",out); type_dump(out,t->items[i]); }
    fputc(')',out);
    if(t->kind==TS_FUNCTION) { fputs(" -> ",out); type_dump(out,t->result); }
}
static void params_dump(FILE *out, const Param *args, size_t n) {
    fputc('(',out);
    for(size_t i=0;i<n;++i) {
        if(i) fputs(", ",out);
        if(args[i].name) fprintf(out,"%s: ",args[i].name);
        type_dump(out,args[i].annotation);
    }
    fputc(')',out);
}
static void string_dump(FILE *out, const char *s, size_t n) {
    fputc('"',out);
    for(size_t i=0;i<n;++i) {
        unsigned char c=(unsigned char)s[i];
        switch(c) {
        case '\n':fputs("\\n",out);break; case '\r':fputs("\\r",out);break;
        case '\t':fputs("\\t",out);break; case '"':fputs("\\\"",out);break;
        case '\\':fputs("\\\\",out);break;
        default:if(c<32 || c>=127) fprintf(out,"\\x%02x",c); else fputc(c,out);break;
        }
    }
    fputc('"',out);
}
void ast_dump_expr(FILE *out, const Expr *e) {
    if(!e) { fputs("<missing>",out); return; }
    switch(e->kind) {
    case EX_INT:fprintf(out,"%" PRId64,e->as.integer);break;
    case EX_BOOL:fputs(e->as.boolean?"true":"false",out);break;
    case EX_UNIT:fputs("()",out);break;
    case EX_STRING:string_dump(out,e->as.string.data,e->as.string.length);break;
    case EX_VAR:fputs(e->as.name,out);break;
    case EX_UNARY:
        fprintf(out,"(%s ",token_kind_name(e->as.unary.op)); ast_dump_expr(out,e->as.unary.operand); fputc(')',out);break;
    case EX_BINARY:
        fprintf(out,"(%s ",token_kind_name(e->as.binary.op)); ast_dump_expr(out,e->as.binary.left);
        fputc(' ',out); ast_dump_expr(out,e->as.binary.right); fputc(')',out);break;
    case EX_LET:
        fprintf(out,"(let %s: ",e->as.let.name); type_dump(out,e->as.let.annotation); fputs(" = ",out);
        ast_dump_expr(out,e->as.let.value); fputs(" in ",out); ast_dump_expr(out,e->as.let.body); fputc(')',out);break;
    case EX_BLOCK:case EX_TUPLE:
        fputs(e->kind==EX_BLOCK?"(block":"(tuple",out);
        for(size_t i=0;i<e->as.list.count;++i) { fputc(' ',out); ast_dump_expr(out,e->as.list.items[i]); }
        fputc(')',out);break;
    case EX_IF:
        fputs("(if ",out); ast_dump_expr(out,e->as.conditional.condition); fputs(" then ",out);
        ast_dump_expr(out,e->as.conditional.then_branch); fputs(" else ",out); ast_dump_expr(out,e->as.conditional.else_branch); fputc(')',out);break;
    case EX_FN:
        fputs("(fn ",out); params_dump(out,e->as.fn.params,e->as.fn.count); fputs(" -> ",out);
        type_dump(out,e->as.fn.result); fputs(" => ",out); ast_dump_expr(out,e->as.fn.body); fputc(')',out);break;
    case EX_CALL:
        fputs("(call ",out); ast_dump_expr(out,e->as.call.callee);
        for(size_t i=0;i<e->as.call.count;++i) { fputc(' ',out); ast_dump_expr(out,e->as.call.args[i]); }
        fputc(')',out);break;
    case EX_MATCH:
        fputs("(match ",out); ast_dump_expr(out,e->as.match.subject);
        for(size_t i=0;i<e->as.match.count;++i) {
            const MatchArm *a=&e->as.match.arms[i]; fprintf(out," | %s(",a->constructor);
            for(size_t j=0;j<a->count;++j) fprintf(out,"%s%s",j?", ":"",a->bindings[j]);
            fputs(") => ",out); ast_dump_expr(out,a->body);
        }
        fputs(" end)",out);break;
    case EX_WHILE:
        fputs("(while ",out); ast_dump_expr(out,e->as.loop.condition); fputs(" do ",out); ast_dump_expr(out,e->as.loop.body); fputc(')',out);break;
    }
}
void ast_dump_program(FILE *out, const Program *p) {
    for(const Decl *d=p->decls;d;d=d->next) {
        if(d->kind==DECL_TYPE) {
            fprintf(out,"type %s = ",d->name);
            for(size_t i=0;i<d->variant_count;++i) {
                const Variant *v=&d->variants[i]; fprintf(out,"%s%s",i?" | ":"",v->name);
                if(v->count) {
                    fputc('(',out);
                    for(size_t j=0;j<v->count;++j) { if(j) fputs(", ",out); type_dump(out,v->fields[j]); }
                    fputc(')',out);
                }
            }
        } else {
            fprintf(out,"%sfn %s",d->kind==DECL_EXTERN?"extern ":"",d->name);
            params_dump(out,d->params,d->param_count); fputs(" -> ",out); type_dump(out,d->result);
            if(d->body) { fputs(" = ",out); ast_dump_expr(out,d->body); }
        }
        fputs(";\n",out);
    }
}
