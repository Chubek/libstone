#include "som_ir_vm.h"
#include "som_sdk.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <math.h>
#include <string.h>

#define LAPIS_IMPLEMENTATION
#include "../../../headstone/Lapis/include/lapis.h"

static void expect_int(som_value value,int64_t expected){
    int64_t actual;
    assert(som_get_int(value,&actual) && actual==expected);
}

static som_value run(som_vm *v,som_ir_insn *code,size_t count){
    som_ir_func fn={.owner=SIZE_MAX,.end=count};
    som_ir_module m={.code=code,.nc=count,.funcs=&fn,.nf=1};
    som_ir_report r=som_ir_verify(&m);
    assert(!r.error);
    return som_ir_run(v,&m,0,som_nil(v),0,NULL,count);
}

static void check_messages(som_vm *v){
    som_value cls=som_load(v,"Counter = ( | n | plus: x = ( ^ n + x ) )");
    assert(cls);
    som_value obj=som_send(v,cls,"new",0,NULL);
    assert(obj);
    som_ir_text names[]={{"n",1},{"plus:",5}};
    som_ir_insn code[]={
        {.op=SOM_IR_INT,.integer=40},{.op=SOM_IR_IVSET},{.op=SOM_IR_POP},
        {.op=SOM_IR_SELF},{.op=SOM_IR_INT,.integer=2},
        {.op=SOM_IR_CALL,.a=1,.b=1},{.op=SOM_IR_RETURN}
    };
    som_ir_func fn={.owner=SIZE_MAX,.end=7};
    som_ir_module m={.code=code,.nc=7,.texts=names,.nt=2,.funcs=&fn,.nf=1};
    som_ir_report r=som_ir_verify(&m);
    assert(!r.error && r.peak==2 && r.reachable==7);
    expect_int(som_ir_run(v,&m,0,obj,0,NULL,7),42);
    code[5].b=2; assert(som_ir_verify(&m).error);
    code[5].b=1; code[5].a=2; assert(som_ir_verify(&m).error);
    code[5].a=1; code[0].op=SOM_IR_JUMP;
    assert(!som_ir_run(v,&m,0,obj,0,NULL,10));
    code[0].a=7; assert(som_ir_verify(&m).error);
    code[0].op=SOM_IR_TRUE; code[1].op=SOM_IR_JTRUE; code[1].a=4;
    code[2].op=SOM_IR_SELF; assert(som_ir_verify(&m).error);
}

static void check_literals(som_vm *v){
    som_ir_text text[]={{"worker",6}};
    som_ir_insn code[]={{.op=SOM_IR_SYMBOL},{.op=SOM_IR_RETURN}};
    som_ir_func fn={.owner=SIZE_MAX,.end=2};
    som_ir_module m={.code=code,.nc=2,.texts=text,.nt=1,.funcs=&fn,.nf=1};
    som_value symbol=som_ir_run(v,&m,0,som_nil(v),0,NULL,2);
    assert(som_type(symbol)==SOM_SYMBOL && !strcmp(som_get_string(symbol),"worker"));
    assert(som_ir_run(v,&m,0,som_nil(v),0,NULL,2)==symbol);
    assert(som_eval(v,"#worker")==symbol);
    text[0]=(som_ir_text){"a\0b",3};
    assert(som_ir_run(v,&m,0,som_nil(v),0,NULL,2)==som_eval(v,"#'a\\0b'"));
    code[0].op=SOM_IR_STRING;
    size_t size;
    som_value string=som_ir_run(v,&m,0,som_nil(v),0,NULL,2);
    const char *bytes=som_get_string_bytes(string,&size);
    assert(bytes && size==3 && !memcmp(bytes,"a\0b",3));
    code[0].op=SOM_IR_CONST;
    assert(!som_ir_run(v,&m,0,som_nil(v),0,NULL,2));
    assert(strstr(som_error(v),"embedded NUL"));
}

static void check_arithmetic(som_vm *v){
    const struct {som_ir_opcode op; int64_t left,right,result;} ints[]={
        {SOM_IR_ADD,20,22,42},{SOM_IR_SUB,45,3,42},{SOM_IR_MUL,-6,-7,42},
        {SOM_IR_DIV,-7,3,-3},{SOM_IR_DIV,7,-3,-3},
        {SOM_IR_MOD,-7,3,2},{SOM_IR_MOD,7,-3,-2},{SOM_IR_MOD,INT64_MIN,-1,0},
        {SOM_IR_POW,-2,3,-8},{SOM_IR_SHL,-1,63,INT64_MIN}
    };
    som_ir_insn code[]={{.op=SOM_IR_INT},{.op=SOM_IR_INT},{.op=SOM_IR_ADD},{.op=SOM_IR_RETURN}};
    for(size_t i=0;i<sizeof(ints)/sizeof(*ints);i++){
        code[0].integer=ints[i].left;
        code[1].integer=ints[i].right;
        code[2].op=ints[i].op;
        expect_int(run(v,code,4),ints[i].result);
    }

    code[0].integer=2; code[1].integer=-2; code[2].op=SOM_IR_POW;
    double real;
    assert(som_get_double(run(v,code,4),&real) && real==0.25);
    code[0].op=SOM_IR_FLOAT; code[0].real=-7.5; code[1].integer=3; code[2].op=SOM_IR_MOD;
    assert(som_get_double(run(v,code,4),&real) && real==1.5);
    code[1].integer=0; code[2].op=SOM_IR_DIV;
    assert(som_get_double(run(v,code,4),&real) && isinf(real) && real<0);
    code[0].real=3.0; code[1].integer=3; code[2].op=SOM_IR_EQ;
    assert(run(v,code,4)==som_bool(v,1));
    code[2].op=SOM_IR_NE;
    assert(run(v,code,4)==som_bool(v,0));
    code[0].real=NAN; code[2].op=SOM_IR_LE;
    assert(run(v,code,4)==som_bool(v,0));
    code[0].real=3.5; code[2].op=SOM_IR_GT;
    assert(run(v,code,4)==som_bool(v,1));

    code[0].op=SOM_IR_INT; code[0].integer=2; code[1].integer=63; code[2].op=SOM_IR_POW;
    assert(!run(v,code,4) && strstr(som_error(v),"integer overflow"));
    code[1].integer=64; code[2].op=SOM_IR_SHL;
    assert(!run(v,code,4) && strstr(som_error(v),"invalid shift count"));
    code[1].integer=0; code[2].op=SOM_IR_DIV;
    assert(!run(v,code,4) && strstr(som_error(v),"division by zero"));

    code[0].integer=42; code[1].op=SOM_IR_POS; code[2].op=SOM_IR_NEG;
    expect_int(run(v,code,4),-42);
    code[0].integer=INT64_MIN;
    assert(!run(v,code,4) && strstr(som_error(v),"integer overflow"));
    code[0].op=SOM_IR_NIL; code[1].op=SOM_IR_NOT; code[2].op=SOM_IR_NOT;
    assert(run(v,code,4)==som_bool(v,0));
}

static void check_stack(som_vm *v){
    som_ir_insn code[]={
        {.op=SOM_IR_INT,.integer=40},{.op=SOM_IR_LOOP},
        {.op=SOM_IR_INT,.integer=2},{.op=SOM_IR_LOOP},
        {.op=SOM_IR_INT,.integer=99},{.op=SOM_IR_REWIND},
        {.op=SOM_IR_INT,.integer=100},{.op=SOM_IR_UNLOOP},
        {.op=SOM_IR_ADD},{.op=SOM_IR_RETURN}
    };
    /* Return may use the top at the active loop's saved height. */
    expect_int(run(v,code,10),42);
    code[1].op=SOM_IR_REWIND;
    som_ir_func fn={.owner=SIZE_MAX,.end=10};
    som_ir_module m={.code=code,.nc=10,.funcs=&fn,.nf=1};
    assert(som_ir_verify(&m).error);

    som_ir_insn shortcut[]={
        {.op=SOM_IR_INT,.integer=42},{.op=SOM_IR_OR,.a=3},
        {.op=SOM_IR_NIL},{.op=SOM_IR_RETURN}
    };
    expect_int(run(v,shortcut,4),42);
    shortcut[1].op=SOM_IR_AND;
    assert(run(v,shortcut,4)==som_nil(v));

    som_ir_insn cycle[]={{.op=SOM_IR_LOOP},{.op=SOM_IR_JUMP,.a=1}};
    assert(!run(v,cycle,2) && strstr(som_error(v),"step limit"));
    cycle[1].a=0;
    fn.end=2; m.code=cycle; m.nc=2;
    assert(som_ir_verify(&m).error); /* The back edge adds a second loop mark. */
}

static void check_indexes(som_vm *v){
    som_ir_insn code[]={
        {.op=SOM_IR_INT,.integer=10},{.op=SOM_IR_INT,.integer=20},
        {.op=SOM_IR_ARRAY,.a=2},{.op=SOM_IR_DUP},{.op=SOM_IR_INT,.integer=-1},
        {.op=SOM_IR_INT,.integer=42},{.op=SOM_IR_SETINDEX},{.op=SOM_IR_POP},
        {.op=SOM_IR_INT,.integer=1},{.op=SOM_IR_INDEX},{.op=SOM_IR_RETURN}
    };
    expect_int(run(v,code,11),42);
    code[7].op=SOM_IR_RETURN;
    expect_int(run(v,code,11),42);
    code[7].op=SOM_IR_POP;
    code[8].integer=0;
    expect_int(run(v,code,11),10);
    code[8].integer=INT64_MIN;
    assert(run(v,code,11)==som_nil(v));

    som_ir_insn concat[]={
        {.op=SOM_IR_INT,.integer=10},{.op=SOM_IR_ARRAY,.a=1},
        {.op=SOM_IR_INT,.integer=20},{.op=SOM_IR_ARRAY,.a=1},
        {.op=SOM_IR_ADD},{.op=SOM_IR_RETURN}
    };
    som_value array=run(v,concat,6);
    assert(som_length(array)==2);
    expect_int(som_at(array,1),10);
    expect_int(som_at(array,2),20);
}

static som_value run_lapis(som_vm *v,const char *source,size_t budget){
    lapis_program *program=NULL;
    lapis_error error;
    if(lapis_compile(source,strlen(source),&program,&error)!=LAPIS_OK){
        fprintf(stderr,"Lapis %zu:%zu: %s\n",error.line,error.column,error.message);
        assert(program);
    }
    som_value result=som_ir_run(v,lapis_ir(program),0,som_nil(v),0,NULL,budget);
    lapis_program_free(program);
    return result;
}

static void check_hashes(som_vm *v){
    som_value values=run_lapis(v,
        "h = {\"a\" => 1, :a => 2, \"a\" => 3, 1 => 4, 1.0 => 5}\n"
        "h[:new] = 6\n"
        "[h.keys, h.values, h[\"a\"], h[:a], h[1], h[1.0], h[:missing], h.key?(:new)]\n",200);
    assert(som_length(values)==8);
    som_value keys=som_at(values,1),ordered=som_at(values,2);
    assert(som_length(keys)==5 && som_length(ordered)==5);
    assert(som_type(som_at(keys,1))==SOM_STRING && som_type(som_at(keys,2))==SOM_SYMBOL);
    const int64_t expected[]={3,2,4,5,6};
    for(size_t i=0;i<5;i++)expect_int(som_at(ordered,i+1),expected[i]);
    for(size_t i=0;i<4;i++)expect_int(som_at(values,i+3),expected[i]);
    assert(som_at(values,7)==som_nil(v) && som_at(values,8)==som_bool(v,1));

    som_value empty=run_lapis(v,"{}\n",20);
    assert(empty && !strcmp(som_class_name(empty),"Hash"));
    expect_int(som_send(v,empty,"size",0,NULL),0);
    som_value args[]={som_string(v,"key"),som_int(v,42)};
    assert(som_send(v,empty,"at:put:",2,args)==args[1]);
    assert(som_send(v,empty,"at:",1,args)==args[1]);
}

static void check_classes(som_vm *v){
    som_value object=run_lapis(v,
        "def increment(n) = n + 1\n"
        "class IRBase\n"
        "  def initialize(n)\n"
        "    IRCollector.fullGC()\n"
        "    @n = n\n"
        "  end\n"
        "  def value() = @n\n"
        "end\n"
        "class IRChild < IRBase\n"
        "  def extra() = @unset\n"
        "end\n"
        "IRChild.new(increment(40))\n",200);
    assert(object && !strcmp(som_class_name(object),"IRChild"));
    expect_int(som_send(v,object,"value",0,NULL),41);
    assert(som_send(v,object,"extra",0,NULL)==som_nil(v));
    assert(som_send(v,som_global(v,"system"),"fullGC",0,NULL));
    expect_int(som_send(v,object,"value",0,NULL),41);
    expect_int(som_send(v,som_nil(v),"increment",1,(som_value[]){som_int(v,41)}),42);

    som_value symbol=run_lapis(v,"def increment(n) = n + 2\n",10);
    assert(som_type(symbol)==SOM_SYMBOL && !strcmp(som_get_string(symbol),"increment"));
    expect_int(som_send(v,som_nil(v),"increment",1,(som_value[]){som_int(v,40)}),42);
    assert(run_lapis(v,"class IRChild\nend\n",10)==som_global(v,"IRChild"));
    assert(!run_lapis(v,"class IRChild < Object\nend\n",10));
    assert(strstr(som_error(v),"superclass mismatch"));
    assert(!run_lapis(v,"class IRMissing < MissingBase\nend\n",10));
    assert(strstr(som_error(v),"unknown superclass"));
    assert(!som_send(v,som_global(v,"IRChild"),"new",0,NULL));
    assert(strstr(som_error(v),"wrong argument count"));
    expect_int(som_send(v,object,"value",0,NULL),41);
    expect_int(run_lapis(v,
        "def wide(a0,a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,"
        "a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29,a30,a31,a32)\n"
        "  IRCollector.fullGC()\n"
        "  a0 + a32\n"
        "end\n"
        "wide(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,"
        "18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,41)\n",200),42);
}

static void check_blocks(som_vm *v){
    som_value values=run_lapis(v,
        "sum = 0\n"
        "4.times do |i|\n"
        "  [1, 2].each { |n| sum = sum + n + i }\n"
        "end\n"
        "h = {:a => 5, :b => 6}\n"
        "h.each { |k, v, missing| IRCollector.fullGC(); sum = sum + v }\n"
        "mapped = [1, 2, 3].collect { |n| n * 2 }\n"
        "selected = mapped.select { |n| n > 2 }\n"
        "[sum, selected.inject(10) { |memo, n| memo + n }, selected.reduce { |a, b| a + b }]\n",500);
    assert(som_length(values)==3);
    expect_int(som_at(values,1),35);
    expect_int(som_at(values,2),20);
    expect_int(som_at(values,3),10);
    som_value missing=run_lapis(v,"[1].map { |x, y| y }\n",40);
    assert(som_at(missing,1)==som_nil(v));
    expect_int(run_lapis(v,"[].reduce(42) { |a,b| a+b }\n",40),42);
    assert(run_lapis(v,"[].reduce { |a,b| a+b }\n",40)==som_nil(v));
    som_value grown=run_lapis(v,
        "a = [1, 2]\n"
        "a.each { |x| a.push(x + 10); IRCollector.fullGC() }\n"
        "a\n",100);
    assert(som_length(grown)==4);
    expect_int(som_at(grown,3),11);
    expect_int(som_at(grown,4),12);
    assert(!run_lapis(v,"[1].each(0) { |x| x }\n",40));
    assert(strstr(som_error(v),"wrong argument count"));
    assert(!run_lapis(v,"4.map { |x| x }\n",40));
    assert(strstr(som_error(v),"does not support a block"));
    assert(!run_lapis(v,"100.times { |x| x }\n",10));
    assert(strstr(som_error(v),"step limit"));
    assert(!run_lapis(v,"[1].each { |x| x.noSuchMethod() }\n",40));
    expect_int(run_lapis(v,"42\n",20),42);
}

static void check_invalid_ir(som_vm *v){
    som_ir_text text[]={{"each",4}};
    som_ir_insn code[]={
        {.op=SOM_IR_NIL},{.op=SOM_IR_BLOCKCALL,.integer=1},{.op=SOM_IR_RETURN},
        {.op=SOM_IR_NIL},{.op=SOM_IR_RETURN}
    };
    som_ir_func functions[]={
        {.owner=SIZE_MAX,.end=3},{.owner=SIZE_MAX,.entry=3,.end=5}
    };
    som_ir_module m={.code=code,.nc=5,.texts=text,.nt=1,.funcs=functions,.nf=2};
    assert(som_ir_verify(&m).error); /* BLOCKCALL must name a block function. */
    functions[1].block=1;
    assert(!som_ir_verify(&m).error);
    code[1].op=SOM_IR_HASH;
    code[1].a=1;
    assert(som_ir_verify(&m).error); /* HASH needs a key and value for each pair. */
    code[1].op=SOM_IR_DEFINE;
    functions[1].block=0;
    functions[1].locals=functions[1].captured=1;
    assert(som_ir_verify(&m).error);

    som_vm *other=som_create(NULL);
    assert(other);
    code[1].op=SOM_IR_POP;
    code[2].op=SOM_IR_JUMP;
    code[2].a=0;
    assert(!som_ir_run(v,&m,0,som_nil(other),0,NULL,10));
    assert(strstr(som_error(v),"invalid IR invocation"));
    som_destroy(other);

    som_ir_insn entry[]={{.op=SOM_IR_NIL},{.op=SOM_IR_RETURN}};
    som_ir_func large={.owner=SIZE_MAX,.locals=som_defaults().heap_bytes,.end=2};
    som_ir_module oversized={.code=entry,.nc=2,.funcs=&large,.nf=1};
    size_t before=som_used(v);
    assert(!som_ir_run(v,&oversized,0,som_nil(v),0,NULL,2));
    assert(strstr(som_error(v),"IR frame exceeds heap budget")&&som_used(v)==before);
}

int main(void){
    som_vm *v=som_create(NULL);
    assert(v);
    som_value system=som_global(v,"system");
    assert(som_send(v,system,"global:put:",2,(som_value[]){som_string(v,"IRCollector"),system}));
    check_messages(v);
    check_literals(v);
    check_arithmetic(v);
    check_stack(v);
    check_indexes(v);
    check_hashes(v);
    check_classes(v);
    check_blocks(v);
    check_invalid_ir(v);
    som_destroy(v);
    return 0;
}
