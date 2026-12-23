#include "som_ir_vm.h"
#include <assert.h>
#include <math.h>
#include <string.h>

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

static void check_profile(som_vm *v){
    som_ir_insn code[]={
        {.op=SOM_IR_TRUE},{.op=SOM_IR_JTRUE,.a=4},
        {.op=SOM_IR_HASH},{.op=SOM_IR_RETURN},
        {.op=SOM_IR_INT,.integer=42},{.op=SOM_IR_RETURN}
    };
    expect_int(run(v,code,6),42);
    code[0].op=SOM_IR_FALSE;
    assert(!run(v,code,6) && strstr(som_error(v),"outside SOM message profile"));
}

int main(void){
    som_vm *v=som_create(NULL);
    assert(v);
    check_messages(v);
    check_literals(v);
    check_arithmetic(v);
    check_stack(v);
    check_indexes(v);
    check_profile(v);
    som_destroy(v);
    return 0;
}
