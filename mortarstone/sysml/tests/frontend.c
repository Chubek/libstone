#include "sysml.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void valid(const char *source) {
    Arena a={0}; Diagnostics d; diagnostics_init(&d,&a);
    Program *p=parse_program(&a,&d,source);
    if(d.count) diagnostics_print(&d,stderr,"valid fixture");
    assert(!d.count && p->count);
    FILE *f=tmpfile(); assert(f); ast_dump_program(f,p); fclose(f);
    arena_free(&a);
}
static void invalid(const char *source) {
    Arena a={0}; Diagnostics d; diagnostics_init(&d,&a);
    (void)parse_program(&a,&d,source); assert(d.count);
    for(Diagnostic *it=d.head;it;it=it->next) assert(it->span.line && it->span.column && it->message[0]);
    arena_free(&a);
}
static void shape(void) {
    Arena a={0}; Diagnostics d; diagnostics_init(&d,&a);
    Program *p=parse_program(&a,&d,"fn f() = 1+2*3-4; fn g() = { let x=1; print_int(x); x }; fn h() = {1;}; fn min()=-9223372036854775808;");
    assert(!d.count && p->count==4);
    Expr *e=p->decls->body;
    assert(e->kind==EX_BINARY && e->as.binary.op==TOK_MINUS);
    assert(e->as.binary.left->as.binary.op==TOK_PLUS);
    assert(e->as.binary.left->as.binary.right->as.binary.op==TOK_STAR);
    e=p->decls->next->body; assert(e->kind==EX_LET);
    assert(e->as.let.body->kind==EX_BLOCK);
    e=p->decls->next->next->body;
    assert(e->kind==EX_BLOCK && e->as.list.items[1]->kind==EX_UNIT);
    assert(p->decls->next->next->next->body->as.integer==INT64_MIN);
    arena_reset(&a); assert(!a.head);
    void *aligned=arena_alloc(&a,sizeof(max_align_t));
    assert((uintptr_t)aligned % _Alignof(max_align_t)==0);
    arena_free(&a);
}
static void tokens(void) {
    Arena a={0}; Diagnostics d; diagnostics_init(&d,&a); Lexer l;
    lexer_init(&l,"// comment\r\n/* b */ foo-0x2a <= 7 && !false \"a\\n\\x42\\0\"",&a,&d);
    Token t=lexer_next(&l); assert(t.kind==TOK_IDENT && t.span.line==2 && t.span.column==9);
    Lexer look=l; assert(lexer_next(&look).kind==TOK_MINUS);
    assert(lexer_next(&l).kind==TOK_MINUS);
    t=lexer_next(&l); assert(t.kind==TOK_INT && t.magnitude==42);
    assert(lexer_next(&l).kind==TOK_LE); assert(lexer_next(&l).kind==TOK_INT);
    assert(lexer_next(&l).kind==TOK_AND); assert(lexer_next(&l).kind==TOK_BANG);
    assert(lexer_next(&l).kind==TOK_FALSE); t=lexer_next(&l);
    assert(t.kind==TOK_STRING && t.string_length==4 && !memcmp(t.string,"a\nB\0",4));
    assert(lexer_next(&l).kind==TOK_EOF && !d.count); arena_free(&a);
}
static void ownership(void) {
    Arena a={0}; Diagnostics d; diagnostics_init(&d,&a);
    char source[]="fn copy(x: int) = { let y=\"ok\"; x };";
    Program *p=parse_program(&a,&d,source);
    memset(source,'?',sizeof(source)-1);
    assert(!d.count && !strcmp(p->decls->name,"copy"));
    assert(!strcmp(p->decls->params[0].name,"x"));
    assert(!strcmp(p->decls->params[0].annotation->name,"int"));
    Expr *e=p->decls->body;
    assert(e->kind==EX_LET && !strcmp(e->as.let.name,"y"));
    assert(e->as.let.value->as.string.length==2);
    assert(!memcmp(e->as.let.value->as.string.data,"ok",2));
    assert(!strcmp(e->as.let.body->as.name,"x"));
    arena_free(&a);
}
static void punctuation(void) {
    Arena a={0}; Diagnostics d; diagnostics_init(&d,&a); Lexer l;
    lexer_init(&l,"( ) { } , : ; . | -> => = + - * / % ! == != < <= > >= && ||",&a,&d);
    for(TokenKind k=TOK_LPAREN;k<=TOK_OR;k=(TokenKind)(k+1))
        assert(lexer_next(&l).kind==k);
    assert(lexer_next(&l).kind==TOK_EOF && !d.count);
    arena_free(&a);
}
int main(int argc, char **argv) {
    tokens(); shape(); ownership(); punctuation();
    valid("type Option=None|Some(int); extern fn host(int, ptr)->int; fn f(n:int)->int=if n<=1 then 1 else n*f(n-1);");
    valid("type Pair=Pair(int,bool)|Empty; fn f()={let id=fn(x)=>x; let pair=(id(1), true); match Pair(1,false) with | Pair(x,b)=>if b then x else 0 | Empty=>0 end};");
    valid("fn loop()={while false do {print_string(\"hi\");}; ()}; fn ops(a,b)= !false || a==b && a!=b || a<b || a>=b || a>b || a<=b; fn arith()= -0x2a + 9/3%2*4;");
    valid("fn f(g: (int, bool)->int, p: (int,bool)) -> int = g(1,true); fn main()={let x:int=3; {let x=4; x}; x}");
    const char *bad[]={"fn f()=9223372036854775808;","fn f()=-9223372036854775809;","fn f()=0x;","fn f()=12abc;","fn f()=\"bad\\q\";","/* unterminated","fn f()=\"unterminated","fn f()=if true then 1;","fn f()={let x=1 x};","fn f()=a.b;","fn f()=match x with | C(a)=> end;","fn f()=(1,);","fn f()=&;"};
    for(size_t i=0;i<sizeof(bad)/sizeof(bad[0]);++i) invalid(bad[i]);
    invalid("fn f()=\"bad\\\r\nlong following line\";");
    invalid("fn f()=\"bad\\\nlong following line\";");
    char deep[1500]; strcpy(deep,"fn deep()="); size_t n=strlen(deep);
    for(int i=0;i<600;++i) deep[n++]='(';
    deep[n++]='0'; for(int i=0;i<600;++i) deep[n++]=')'; deep[n]=0; invalid(deep);
    for(int i=1;i<argc;++i) {
        FILE *f=fopen(argv[i],"rb"); if(!f) { perror(argv[i]); return 1; }
        if(fseek(f,0,SEEK_END)) return 1;
        long size=ftell(f); if(size<0) return 1; rewind(f);
        char *s=xmalloc((size_t)size+1); size_t got=fread(s,1,(size_t)size,f); fclose(f); s[got]=0;
        Arena a={0}; Diagnostics d; diagnostics_init(&d,&a); Program *p=parse_program(&a,&d,s);
        if(d.count) { diagnostics_print(&d,stderr,argv[i]); arena_free(&a); free(s); return 1; }
        ast_dump_program(stdout,p); arena_free(&a); free(s);
    }
    puts("frontend tests passed"); return 0;
}
