#include "som.h"
#include <stdio.h>
#include <string.h>

#define CHECK(test) do { \
    if(!(test)) { \
        fprintf(stderr,"syntax:%d: %s (%s)\n",__LINE__,#test,som_error(v)); \
        goto failed; \
    } \
} while(0)

static int integer_is(som_value value,int64_t expected) {
    int64_t actual;
    return som_get_int(value,&actual)&&actual==expected;
}

static int text_is(som_value value,const char *expected) {
    const char *actual=som_get_string(value);
    return actual&&!strcmp(actual,expected);
}

int check_syntax(void) {
    som_vm *v=som_create(NULL);
    CHECK(v);

    CHECK(som_load(v,
        "SyntaxRoot = nil ( | stored |"
        "  direct = (^ 11)"
        "  --- x = (^ x)"
        "  ------| shared |"
        "  read = (^ shared)"
        ")"));
    CHECK(som_eval(v,"SyntaxRoot superclass")==som_nil(v));
    CHECK(som_load(v,
        "SyntaxChild = SyntaxRoot ("
        "  direct = (^ 22)"
        "  viaSuper = (^ super direct)"
        "  viaGroup = (^ (super) direct)"
        "  nested: n = ( | local |"
        "    local := n."
        "    [:delta | | temp | temp := delta. local := stored := local + temp] value: 2."
        "    ^ stored"
        "  )"
        "  late = (^ SyntaxLater)"
        "  ----"
        "  write: value = (shared := value)"
        ")"));
    CHECK(integer_is(som_eval(v,"SyntaxChild new --- 7"),7));
    CHECK(integer_is(som_eval(v,"SyntaxChild new viaSuper"),11));
    CHECK(integer_is(som_eval(v,"SyntaxChild new viaGroup"),22));
    CHECK(integer_is(som_eval(v,"SyntaxChild new nested: 40"),42));
    CHECK(integer_is(som_eval(v,"SyntaxChild write: 42. SyntaxChild read"),42));
    CHECK(som_load(v,"SyntaxLater = ()"));
    CHECK(som_eval(v,"SyntaxChild new late")==som_global(v,"SyntaxLater"));

    som_value literals=som_eval(v,"#('don''t' '\\b\\f' #'can''t' #at:put: #(-7 -8.0))");
    CHECK(som_length(literals)==5);
    CHECK(text_is(som_at(literals,1),"don't"));
    CHECK(text_is(som_at(literals,2),"\b\f"));
    CHECK(som_type(som_at(literals,3))==SOM_SYMBOL);
    CHECK(text_is(som_at(literals,3),"can't"));
    CHECK(text_is(som_at(literals,4),"at:put:"));
    CHECK(integer_is(som_at(som_at(literals,5),1),-7));
    CHECK(!som_eval(v,"'bad\\q'"));
    CHECK(!som_eval(v,"1.\n\n\"unterminated"));
    CHECK(strstr(som_error(v),"line 3:")&&strstr(som_error(v),"unterminated comment"));
    CHECK(!som_eval(v,"1.\n\n'unterminated"));
    CHECK(strstr(som_error(v),"line 3:")&&strstr(som_error(v),"unterminated string"));

    CHECK(!som_load(v,"BrokenWrite = (\n never = (\n  [missing := 1]\n )\n)"));
    CHECK(strstr(som_error(v),"line 3:")&&strstr(som_error(v),"undeclared variable missing"));
    CHECK(!som_global(v,"BrokenWrite"));
    CHECK(!som_load(v,"BrokenWrite = SyntaxRoot (wrong = (shared := 1))"));
    CHECK(!som_load(v,"BrokenWrite = SyntaxRoot (---- wrong = (stored := 1))"));
    CHECK(!som_load(v,"BrokenWrite = SyntaxRoot (wrong = (self := 1))"));
    CHECK(!som_load(v,"BrokenWrite = SyntaxRoot (---- | shared |)"));
    CHECK(!som_load(v,"BrokenWrite = (bad: arg = (| arg |))"));
    CHECK(!som_load(v,"BrokenWrite = (bad = (^ 1. 2))"));
    CHECK(!som_load(v,"BrokenWrite = () extra"));
    CHECK(som_load(v,"BrokenWrite = ()"));

    /* Expression mode still permits a dormant block with a runtime error. */
    CHECK(integer_is(som_eval(v,"[absent := 1]. 10"),10));
    CHECK(integer_is(som_eval(v,"| x y | x:=y:=5. ^ x + y"),10));
    som_destroy(v);
    return 0;

failed:
    som_destroy(v);
    return 1;
}
