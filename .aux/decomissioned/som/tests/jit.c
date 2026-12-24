#include "som_jit.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
    som_ir_insn ops[]={{.op=SOM_IR_LOAD},{.op=SOM_IR_INT,.integer=0},
        {.op=SOM_IR_ADD},{.op=SOM_IR_INT,.integer=3},{.op=SOM_IR_MUL},
        {.op=SOM_IR_INT,.integer=2},{.op=SOM_IR_SUB},{.op=SOM_IR_RETURN}};
    som_ir_func f={.arity=1,.locals=1,.end=8,.owner=SIZE_MAX};
    som_ir_module m={.code=ops,.nc=8,.funcs=&f,.nf=1};
    char error[256]={0};
    som_jit_code *code=som_jit_compile(&m,0,error,sizeof error);
    if(!code){fprintf(stderr,"%s\n",error);return 1;}
    assert(som_jit_tiles(code)==2);
    int64_t n=0;
    for(int64_t i=-500;i<=500;i++)
        assert(som_jit_call(code,&i,1,&n) && n==i*3-2);
    int64_t huge=INT64_MAX;
    assert(!som_jit_call(code,&huge,1,&n));
    assert(!som_jit_call(code,NULL,0,&n));
    som_jit_free(code);
    ops[2].op=SOM_IR_DIV;
    assert(!som_jit_compile(&m,0,error,sizeof error));
    som_vm *v=som_create(NULL);
    assert(v && som_jit_enable(v,2));
    som_value k=som_load(v,"Calc = ( square: x = ( ^ (x * x) + 1 ) other = ( ^ self ) )");
    assert(k);
    som_value obj=som_send(v,k,"new",0,NULL);
    for(int i=0;i<10;i++){
        som_value arg=som_int(v,i);
        assert(som_get_int(som_send(v,obj,"square:",1,&arg),&n) && n==i*i+1);
    }
    som_jit_stats stats=som_jit_statistics(v);
    assert(stats.compiled==1 && stats.hits==9);
    som_value arg=som_double(v,1.5);
    double d;
    assert(som_get_double(som_send(v,obj,"square:",1,&arg),&d) && d==3.25);
    arg=som_int(v,INT64_MAX);
    assert(!som_send(v,obj,"square:",1,&arg) && strstr(som_error(v),"overflow"));
    assert(som_jit_statistics(v).misses==2);
    assert(som_enable_bigints(v));
    som_value wide=som_send(v,obj,"square:",1,&arg);
    assert(som_type(wide)==SOM_INTEGER && !som_get_int(wide,&n));
    assert(som_get_int(som_send(v,obj,"square:",1,&(som_value){som_int(v,2)}),&n) && n==5);
    assert(som_jit_statistics(v).hits==10 && som_jit_statistics(v).misses==3);
    for(int i=0;i<3;i++)assert(som_send(v,obj,"other",0,NULL)==obj);
    assert(som_jit_statistics(v).rejected==1);
    assert(som_jit_enable(v,0));
    som_destroy(v);
    puts("SOM JIT passed");
}
