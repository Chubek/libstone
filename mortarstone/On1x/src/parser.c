#include "sysml.h"
#include <string.h>
#include <stdlib.h>

/* Arrays grow geometrically. Old storage remains in the arena until reset. */
static void *append(Parser *p, void *old, size_t count, size_t size, const void *item) {
    void *data=old;
    if (!count || (count & (count-1))==0) {
        size_t cap=count ? count*2 : 1;
        if (cap < count || size > SIZE_MAX/cap) { fputs("sysml: list overflow\n",stderr); exit(EXIT_FAILURE); }
        data=arena_alloc(p->arena,cap*size);
        if (count) memcpy(data,old,count*size);
    }
    memcpy((char *)data+count*size,item,size); return data;
}
#define PUSH(p,arr,n,item) do { (arr)=append((p),(arr),(n),sizeof(*(arr)),&(item)); ++(n); } while(0)
static void advance(Parser *p) {
    p->previous=p->current;
    do { p->current=lexer_next(&p->lexer); } while(p->current.kind==TOK_ERROR);
}
static bool accept(Parser *p, TokenKind k) { if(p->current.kind!=k) return false; advance(p); return true; }
static Token expect(Parser *p, TokenKind k) {
    Token t=p->current;
    if (!accept(p,k)) {
        diagnostic_add(p->diagnostics,t.span,"expected %s, found %s",token_kind_name(k),token_kind_name(t.kind));
        if(t.kind!=TOK_EOF) advance(p);
    }
    return t;
}
static const char *name(Parser *p) {
    Token t=expect(p,TOK_IDENT);
    return arena_strndup(p->arena,t.text,t.length);
}
static Span span_to(Parser *p, Span s) { s.end=p->previous.span.end; return s; }
static bool enter(Parser *p) {
    if (++p->depth <= 256) return true;
    diagnostic_add(p->diagnostics,p->current.span,"parser nesting limit exceeded");
    p->current.kind=TOK_EOF; p->lexer.pos=p->lexer.length; --p->depth; return false;
}
static TypeSyntax *type_parse(Parser *p) {
    if (!enter(p)) return NULL;
    TypeSyntax *t=arena_alloc(p->arena,sizeof(*t)); t->span=p->current.span;
    bool parens=accept(p,TOK_LPAREN);
    if (parens) {
        t->kind=TS_TUPLE;
        if(p->current.kind!=TOK_RPAREN) do {
            TypeSyntax *x=type_parse(p); PUSH(p,t->items,t->count,x);
        } while(accept(p,TOK_COMMA));
        expect(p,TOK_RPAREN);
    } else { t->kind=TS_NAME; t->name=name(p); }
    if(accept(p,TOK_ARROW)) {
        if(!parens) {
            TypeSyntax *arg=t;
            t=arena_alloc(p->arena,sizeof(*t)); t->span=arg->span;
            PUSH(p,t->items,t->count,arg);
        }
        t->kind=TS_FUNCTION; t->result=type_parse(p);
    } else if (parens && t->count==1) t=t->items[0];
    t->span=span_to(p,t->span); --p->depth; return t;
}
static void parameters(Parser *p, Param **params, size_t *count, bool external) {
    expect(p,TOK_LPAREN);
    if(p->current.kind!=TOK_RPAREN) do {
        Param arg={0}; arg.span=p->current.span;
        if(external) {
            Lexer look=p->lexer; /* only inspect ':'; valid lookahead has no side effects */
            Token next=lexer_next(&look);
            if(p->current.kind==TOK_IDENT && next.kind==TOK_COLON) {
                arg.name=name(p); expect(p,TOK_COLON); arg.annotation=type_parse(p);
            } else arg.annotation=type_parse(p);
        } else {
            arg.name=name(p); if(accept(p,TOK_COLON)) arg.annotation=type_parse(p);
        }
        PUSH(p,*params,*count,arg);
    } while(accept(p,TOK_COMMA));
    expect(p,TOK_RPAREN);
}
static Expr *expression(Parser *p, int min);
static Expr *sequence(Parser *p) {
    if (!enter(p)) return expr_new(p->arena,EX_UNIT,p->current.span);
    Span start=p->current.span;
    Expr *e;
    if(p->current.kind==TOK_RBRACE || p->current.kind==TOK_EOF) e=expr_new(p->arena,EX_UNIT,start);
    else if(accept(p,TOK_LET)) {
        e=expr_new(p->arena,EX_LET,start); e->as.let.name=name(p);
        if(accept(p,TOK_COLON)) e->as.let.annotation=type_parse(p);
        expect(p,TOK_EQ); e->as.let.value=expression(p,0); expect(p,TOK_SEMI);
        e->as.let.body=sequence(p);
    } else {
        e=expression(p,0);
        if(accept(p,TOK_SEMI)) {
            Expr *rest=sequence(p), *block=expr_new(p->arena,EX_BLOCK,start);
            PUSH(p,block->as.list.items,block->as.list.count,e);
            PUSH(p,block->as.list.items,block->as.list.count,rest); e=block;
        }
    }
    e->span=span_to(p,start); --p->depth; return e;
}
static Expr *prefix(Parser *p) {
    Token t=p->current; advance(p); Expr *e=NULL;
    switch(t.kind) {
    case TOK_INT:
        e=expr_new(p->arena,EX_INT,t.span);
        if(t.magnitude>(uint64_t)INT64_MAX) diagnostic_add(p->diagnostics,t.span,"positive integer exceeds INT64_MAX");
        else e->as.integer=(int64_t)t.magnitude;
        break;
    case TOK_TRUE: case TOK_FALSE:
        e=expr_new(p->arena,EX_BOOL,t.span); e->as.boolean=t.kind==TOK_TRUE; break;
    case TOK_STRING:
        e=expr_new(p->arena,EX_STRING,t.span); e->as.string.data=t.string; e->as.string.length=t.string_length; break;
    case TOK_IDENT:
        e=expr_new(p->arena,EX_VAR,t.span); e->as.name=arena_strndup(p->arena,t.text,t.length); break;
    case TOK_MINUS: case TOK_BANG:
        if(t.kind==TOK_MINUS && p->current.kind==TOK_INT && p->current.magnitude==UINT64_C(9223372036854775808)) {
            e=expr_new(p->arena,EX_INT,t.span); e->as.integer=INT64_MIN; advance(p);
        } else {
            e=expr_new(p->arena,EX_UNARY,t.span); e->as.unary.op=t.kind; e->as.unary.operand=expression(p,7);
        }
        break;
    case TOK_LPAREN:
        if(accept(p,TOK_RPAREN)) { e=expr_new(p->arena,EX_UNIT,t.span); break; }
        e=expression(p,0);
        if(accept(p,TOK_COMMA)) {
            Expr *tuple=expr_new(p->arena,EX_TUPLE,t.span); PUSH(p,tuple->as.list.items,tuple->as.list.count,e);
            do { Expr *x=expression(p,0); PUSH(p,tuple->as.list.items,tuple->as.list.count,x); } while(accept(p,TOK_COMMA));
            e=tuple;
        }
        expect(p,TOK_RPAREN); break;
    case TOK_LBRACE: e=sequence(p); expect(p,TOK_RBRACE); break;
    case TOK_LET:
        e=expr_new(p->arena,EX_LET,t.span); e->as.let.name=name(p);
        if(accept(p,TOK_COLON)) e->as.let.annotation=type_parse(p);
        expect(p,TOK_EQ); e->as.let.value=expression(p,0); expect(p,TOK_SEMI); e->as.let.body=expression(p,0); break;
    case TOK_IF:
        e=expr_new(p->arena,EX_IF,t.span); e->as.conditional.condition=expression(p,0);
        expect(p,TOK_THEN); e->as.conditional.then_branch=expression(p,0);
        expect(p,TOK_ELSE); e->as.conditional.else_branch=expression(p,0); break;
    case TOK_FN:
        e=expr_new(p->arena,EX_FN,t.span); parameters(p,&e->as.fn.params,&e->as.fn.count,false);
        if(accept(p,TOK_ARROW)) e->as.fn.result=type_parse(p);
        expect(p,TOK_FATARROW); e->as.fn.body=expression(p,0); break;
    case TOK_WHILE:
        e=expr_new(p->arena,EX_WHILE,t.span); e->as.loop.condition=expression(p,0);
        expect(p,TOK_DO); e->as.loop.body=expression(p,0); break;
    case TOK_MATCH:
        e=expr_new(p->arena,EX_MATCH,t.span); e->as.match.subject=expression(p,0); expect(p,TOK_WITH);
        accept(p,TOK_PIPE);
        do {
            MatchArm arm={0}; arm.span=p->current.span; arm.constructor=name(p);
            if(accept(p,TOK_LPAREN)) {
                if(p->current.kind!=TOK_RPAREN) do { const char *s=name(p); PUSH(p,arm.bindings,arm.count,s); } while(accept(p,TOK_COMMA));
                expect(p,TOK_RPAREN);
            }
            expect(p,TOK_FATARROW); arm.body=expression(p,0); arm.span=span_to(p,arm.span);
            PUSH(p,e->as.match.arms,e->as.match.count,arm);
        } while(accept(p,TOK_PIPE));
        expect(p,TOK_END); break;
    default:
        diagnostic_add(p->diagnostics,t.span,"expected expression, found %s",token_kind_name(t.kind));
        e=expr_new(p->arena,EX_UNIT,t.span); break;
    }
    e->span=span_to(p,t.span); return e;
}
static int precedence(TokenKind k) {
    switch(k) {
    case TOK_OR:return 1; case TOK_AND:return 2;
    case TOK_EQEQ:case TOK_NE:return 3;
    case TOK_LT:case TOK_LE:case TOK_GT:case TOK_GE:return 4;
    case TOK_PLUS:case TOK_MINUS:return 5;
    case TOK_STAR:case TOK_SLASH:case TOK_PERCENT:return 6;
    default:return 0;
    }
}
static Expr *expression(Parser *p, int min) {
    if(!enter(p)) return expr_new(p->arena,EX_UNIT,p->current.span);
    Expr *left=prefix(p);
    for(;;) {
        if(p->current.kind==TOK_LPAREN) {
            advance(p); Expr *call=expr_new(p->arena,EX_CALL,left->span); call->as.call.callee=left;
            if(p->current.kind!=TOK_RPAREN) do { Expr *arg=expression(p,0); PUSH(p,call->as.call.args,call->as.call.count,arg); } while(accept(p,TOK_COMMA));
            expect(p,TOK_RPAREN); call->span=span_to(p,left->span); left=call; continue;
        }
        int prec=precedence(p->current.kind); if(!prec || prec<min) break;
        Token op=p->current; advance(p);
        Expr *right=expression(p,prec+1), *bin=expr_new(p->arena,EX_BINARY,left->span);
        bin->as.binary.op=op.kind; bin->as.binary.left=left; bin->as.binary.right=right;
        bin->span=span_to(p,left->span); left=bin;
    }
    --p->depth; return left;
}
static Decl *declaration(Parser *p) {
    Token t=p->current; advance(p); DeclKind kind;
    if(t.kind==TOK_TYPE) kind=DECL_TYPE;
    else if(t.kind==TOK_EXTERN) { kind=DECL_EXTERN; expect(p,TOK_FN); }
    else if(t.kind==TOK_FN) kind=DECL_FN;
    else {
        diagnostic_add(p->diagnostics,t.span,"expected type, extern or fn declaration");
        while(p->current.kind!=TOK_EOF && p->current.kind!=TOK_TYPE && p->current.kind!=TOK_FN && p->current.kind!=TOK_EXTERN) advance(p);
        return NULL;
    }
    const char *s=name(p); Decl *d=decl_new(p->arena,kind,t.span,s);
    if(kind==DECL_TYPE) {
        expect(p,TOK_EQ);
        do {
            Variant v={0}; v.span=p->current.span; v.name=name(p);
            if(accept(p,TOK_LPAREN)) {
                if(p->current.kind!=TOK_RPAREN) do { TypeSyntax *ty=type_parse(p); PUSH(p,v.fields,v.count,ty); } while(accept(p,TOK_COMMA));
                expect(p,TOK_RPAREN);
            }
            v.span=span_to(p,v.span); PUSH(p,d->variants,d->variant_count,v);
        } while(accept(p,TOK_PIPE));
    } else {
        parameters(p,&d->params,&d->param_count,kind==DECL_EXTERN);
        if(accept(p,TOK_ARROW)) d->result=type_parse(p);
        if(kind==DECL_FN) { expect(p,TOK_EQ); d->body=expression(p,0); }
    }
    accept(p,TOK_SEMI); d->span=span_to(p,t.span); return d;
}
void parser_init(Parser *p, const char *s, Arena *a, Diagnostics *d) {
    *p=(Parser){0}; p->arena=a; p->diagnostics=d; lexer_init(&p->lexer,s,a,d); advance(p);
}
Program *parser_parse(Parser *p) {
    Program *program=arena_alloc(p->arena,sizeof(*program)); Decl **tail=&program->decls;
    while(p->current.kind!=TOK_EOF) {
        Decl *d=declaration(p); if(d) { *tail=d; tail=&d->next; ++program->count; }
    }
    return program;
}
Program *parse_program(Arena *a, Diagnostics *d, const char *s) { Parser p; parser_init(&p,s,a,d); return parser_parse(&p); }
