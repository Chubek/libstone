#include "tria.h"
#undef NDEBUG /* Assertions drive the tests, including in release builds. */
#include <assert.h>
#include <string.h>
#include <stdio.h>

static void check_sum(tr_grammar *g) {
    tr_tree t;
    tr_error e;
    assert(g && tr_parse(g,NULL,"12+(3+45)",&t,&e));
    const size_t spans[][3]={{0,9,9},{0,2,3},{0,2,3},{3,9,9},{4,8,9},
                             {4,5,7},{4,5,7},{6,8,9},{6,8,9}};
    const char *names[]={"sum","atom","number","atom","sum","atom","number","atom","number"};
    assert(t.count==9);
    for (size_t i=0;i<t.count;i++) {
        tr_node n=t.nodes[i];
        assert(!strcmp(n.name,names[i]));
        assert(n.begin==spans[i][0] && n.end==spans[i][1] && n.next==spans[i][2]);
    }
    tr_drop(&t);
    assert(!tr_parse(g,NULL,"1+",&t,&e) && e.offset==2);
    assert(!tr_parse(g,"missing","1",&t,&e));
    assert(tr_parse(g,"number","789",&t,&e));
    tr_drop(&t);
    tr_free(g);
}

static void check_diagnostics(void) {
    tr_error e;
    tr_tree t;
    assert(!tr_compile("\nentry = missing;",&e));
    assert(e.offset==9 && e.line==2 && e.column==9 && strstr(e.message,"missing"));

    tr_grammar *g=tr_compile("x=&probe a 'z'; probe='abc' | a; a='a';",&e);
    assert(g && tr_parse(g,NULL,"az",&t,&e));
    assert(t.count==2 && !strcmp(t.nodes[1].name,"a") && t.nodes[1].next==2);
    tr_drop(&t);
    assert(!tr_parse(g,NULL,"abq",&t,&e));
    assert(!t.nodes && !t.count && e.offset==1 && strstr(e.message,"'z'"));
    assert(!tr_parse(g,NULL,"b",&t,&e));
    assert(e.offset==0 && strstr(e.message,"'a'"));
    tr_free(g);

    g=tr_compile("x='a\\nxyzZ' | 'a\\n' !('x' loop); loop=loop;",&e);
    assert(g && !tr_parse(g,NULL,"a\nxyz",&t,&e));
    assert(!t.nodes && !t.count && e.offset==3 && e.line==2 && e.column==2);
    assert(strstr(e.message,"recursion"));
    tr_free(g);
}

int main(int argc,char **argv) {
    tr_error e;
    tr_tree t;
    check_sum(tr_file(argc>1?argv[1]:"examples/sum.tria",&e));
    check_sum(tr_compile("sum=atom ('+' atom)*;atom=number|'('sum')';number=[0-9]+;",&e));
    check_diagnostics();
    tr_grammar *g=tr_new();
    tr_expr *a=tr_ref(g,"atom");
    tr_expr *tail=tr_seq(g,tr_lit(g,"+"),a);
    tr_expr *group=tr_seq(g,tr_lit(g,"("),tr_seq(g,tr_ref(g,"sum"),tr_lit(g,")")));
    assert(tr_rule(g,"sum",tr_seq(g,a,tr_many(g,tail))));
    assert(tr_rule(g,"atom",tr_alt(g,tr_ref(g,"number"),group)));
    assert(tr_rule(g,"number",tr_some(g,tr_set(g,"0-9"))));
    assert(tr_finish(g,&e));
    check_sum(g);
    const char *invalid[]={"","x=","x=y;","x=();","x='a'; x=.;","x=[z-a];",
                           "x=[","x='a\\","x=!*;","x='x'|;","x='x'**;",NULL};
    for (int i=0;invalid[i];i++) assert(!tr_compile(invalid[i],&e) && e.line);
    g=tr_compile("x=&a (a 'z' | a) !. ; a=[^0-9]+;",&e);
    assert(g && tr_parse(g,NULL,"abc",&t,&e) && t.count==2);
    tr_drop(&t);
    assert(!tr_parse(g,NULL,"ab1",&t,&e));
    tr_free(g);
    g=tr_compile("x='a' '\\n' 'b'? 'c';",&e);
    assert(g && !tr_parse(g,NULL,"a\nbx",&t,&e) && e.line==2 && e.column==2);
    tr_free(g);
    g=tr_compile("x=y | 'a';y=x;",&e);
    assert(g && !tr_parse(g,NULL,"a",&t,&e) && strstr(e.message,"recursion"));
    tr_free(g);
    g=tr_compile("x=('a'?)*;",&e);
    assert(g && !tr_parse(g,NULL,"a",&t,&e) && e.offset==1 && strstr(e.message,"empty"));
    tr_free(g);
    g=tr_compile("x=a+;a=.;",&e);
    char buf[5000];
    memset(buf,'x',sizeof buf-1);
    buf[sizeof buf-1]=0;
    assert(g && tr_parse(g,NULL,buf,&t,&e) && t.count==sizeof buf);
    tr_drop(&t);
    tr_free(g);
    puts("C tests passed");
}
