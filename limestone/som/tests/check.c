#include "som_sdk.h"
#include "som_ir_vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int check_syntax(void);

#define CHECK(test) do { if(!(test)) { fprintf(stderr,"failed at %d: %s (%s)\n",__LINE__,#test,som_error(v)); exit(1); } } while(0)
static int64_t num(som_value o) {
    int64_t n=0;
    return som_get_int(o,&n)?n:INT64_MIN;
}
static void check_gc_during_ir(som_vm *v) {
    CHECK(som_eval(v,"10 timesRepeat: [Array new: 16]. 0"));
    som_ir_text text[]={{"system",6},{"fullGC",6}};
    som_ir_insn code[]={
        {.op=SOM_IR_INT,.integer=123}, {.op=SOM_IR_ARRAY,.a=1},
        {.op=SOM_IR_STORE,.a=0}, {.op=SOM_IR_POP},
        {.op=SOM_IR_CONST,.a=0}, {.op=SOM_IR_CALL,.a=1},
        {.op=SOM_IR_JFALSE,.a=11},
        {.op=SOM_IR_LOAD,.a=0}, {.op=SOM_IR_INT,.integer=0},
        {.op=SOM_IR_INDEX}, {.op=SOM_IR_RETURN},
        {.op=SOM_IR_NIL}, {.op=SOM_IR_RETURN},
    };
    som_ir_func fn={.owner=SIZE_MAX,.locals=1,.end=sizeof code/sizeof *code};
    som_ir_module program={.code=code,.nc=fn.end,.texts=text,.nt=2,.funcs=&fn,.nf=1};
    CHECK(num(som_ir_run(v,&program,0,som_nil(v),0,NULL,100))==123);
}
static som_value identity(som_vm *v,som_value x,size_t n,const som_value *a,void *ctx) {
    (void)v; (void)n; (void)a; (void)ctx;
    return x;
}
static int capture(void *ctx,const char *s,size_t n) {
    if(n>31) return 0;
    memcpy(ctx,s,n); return 1;
}
int main(void) {
    if(check_syntax()) return 1;
    char buf[32]={0};
    som_config conf=som_defaults();
    conf.write=capture; conf.context=buf;
    som_vm *v=som_create(&conf);
    CHECK(v && som_abi_version()==1);
    CHECK(num(som_eval(v,"2 + 3 * 4"))==20);
    CHECK(num(som_eval(v,"2 + (3 * 4)"))==14);
    CHECK(num(som_eval(v,"| n | n := 0. 1 to: 10 do: [:i | n := n + i]. n"))==55);
    CHECK(num(som_eval(v,"| i | i := 1. [i < 9] whileTrue: [i := i + 1]. i"))==9);
    CHECK(som_eval(v,"true ifTrue: [system printString: 'ok'] ifFalse: [1 / 0]"));
    CHECK(!strcmp(buf,"ok"));
    CHECK(som_load(v,"Base = ( | x | set: n = ( x := n ) get = ( ^ x ) )"));
    CHECK(som_load(v,"Child = Base ( get = ( ^ super get + 1 ) ---- answer = ( ^ 42 ) )"));
    CHECK(num(som_eval(v,"Child answer"))==42);
    som_value obj=som_eval(v,"Child new set: 6");
    CHECK(num(som_field(obj,"x"))==6);
    CHECK(som_set_field(obj,"x",som_int(v,7)));
    CHECK(num(som_send(v,obj,"get",0,NULL))==8);
    CHECK(som_load(v,"Test = ( find = (1 to: 100 do: [:i | (i > 8) ifTrue: [^ i]]. ^ 0) make = (| x | x := 3. ^ [x := x + 1]) escape = (^ [^ 1]) )"));
    CHECK(num(som_eval(v,"Test new find"))==9);
    som_value b=som_eval(v,"Test new make");
    CHECK(num(som_send(v,b,"value",0,NULL))==4);
    CHECK(num(som_send(v,b,"value",0,NULL))==5);
    CHECK(!som_eval(v,"Test new escape value"));
    CHECK(strstr(som_error(v),"escaped"));
    CHECK(num(som_eval(v,"(#(1 2 3) collect: [:x | x * x]) at: 3"))==9);
    CHECK(som_eval(v,"#hello == 'hello' asSymbol")==som_bool(v,1));
    CHECK(num(som_eval(v,"'\\0rest' length"))==5);
    CHECK(som_eval(v,"'\\0a' = '\\0b'")==som_bool(v,0));
    CHECK(som_eval(v,"#'\\0a' == ('\\0' + 'a') asSymbol")==som_bool(v,1));
    CHECK(num(som_eval(v,"'a\\0b' indexOf: '\\0b'"))==2);
    CHECK(num(som_eval(v,"('a\\0b' split: '\\0') length"))==2);
    size_t byte_count;
    som_value bytes=som_eval(v,"'a\\0b' charAt: 2");
    const char *data=som_get_string_bytes(bytes,&byte_count);
    CHECK(data&&byte_count==1&&!data[0]);
    CHECK(som_symbol_bytes(v,"a\0b",3)==som_eval(v,"#'a\\0b'"));
    CHECK(!som_eval(v,"42 perform: #'asString\\0x'"));
    CHECK(som_eval(v,"1.5 + 2 = 3.5")==som_bool(v,1));
    CHECK(!som_eval(v,"1 / 0"));
    CHECK(!som_eval(v,"9223372036854775807 + 1"));
    CHECK(!som_eval(v,"-9223372036854775808 * -1"));
    CHECK(!som_eval(v,"#(1) at: 0"));
    CHECK(!som_eval(v,"[ :a | a ] value"));
    CHECK(!som_load(v,"Broken = ( foo = ( ^ 42 )"));
    CHECK(!som_global(v,"Broken"));
    CHECK(!som_load(v,"Test = ()"));
    CHECK(!som_eval(v,"'bad"));
    CHECK(!som_eval(v,"42 nonsense"));
    som_binding table[]={{"Base",0,"id",0,identity,NULL},{"Unknown",0,"id",0,identity,NULL}};
    CHECK(!som_install(v,1,table,2));
    CHECK(!som_send(v,obj,"id",0,NULL));
    CHECK(!som_install(v,2,table,1));
    CHECK(som_install(v,1,table,1));
    CHECK(som_send(v,obj,"id",0,NULL)==obj);
    som_vm *other=som_create(NULL);
    CHECK(!som_send(other,obj,"get",0,NULL));
    som_destroy(other);
    CHECK(num(som_eval(v,"7"))==7);
    CHECK(som_load(v,"State = ( ---- | saved | save: x = ( saved := x ) read = ( ^ saved ) )"));
    CHECK(num(som_eval(v,"State save: 13. State read"))==13);
    CHECK(num(som_eval(v,"State perform: #save: withArguments: #(17). State read"))==17);
    CHECK(som_eval(v,"system global: #State")==som_global(v,"State"));
    CHECK(som_eval(v,"system hasGlobal: #savedValue")==som_bool(v,0));
    CHECK(num(som_eval(v,"system global: #savedValue put: 8. savedValue"))==8);
    CHECK(som_eval(v,"system global: #savedValue put: nil. system hasGlobal: #savedValue")==som_bool(v,1));
    CHECK(som_eval(v,"system global: #savedValue")==som_nil(v));
    CHECK(num(som_eval(v,"system ticks"))>=0);
    CHECK(num(som_eval(v,"system time"))>=0);
    CHECK(num(som_eval(v,"system gcStats length"))==3);
    CHECK(som_eval(v,"system fullGC")==som_bool(v,1));
    int status;
    CHECK(!som_exit_status(v,&status));
    CHECK(!som_eval(v,"system exit: 17. 1 / 0"));
    CHECK(som_exit_status(v,&status)&&status==17&&!*som_error(v));
    CHECK(num(som_eval(v,"5"))==5);
    CHECK(!som_exit_status(v,NULL));
    CHECK(!som_load(v,"Broken = Base ( | x | )"));
    check_gc_during_ir(v);
    som_destroy(v);
    conf.steps=100;
    v=som_create(&conf);
    CHECK(!som_eval(v,"[true] whileTrue: []"));
    CHECK(strstr(som_error(v),"budget"));
    CHECK(num(som_eval(v,"5"))==5);
    som_destroy(v);
    return 0;
}
