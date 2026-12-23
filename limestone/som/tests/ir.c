#include "som_ir_vm.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    som_vm *v=som_create(NULL);
    assert(v);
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
    int64_t n=0;
    assert(som_get_int(som_ir_run(v,&m,0,obj,0,NULL,7),&n) && n==42);
    printf("%lld\n",(long long)n);
    code[5].b=2; assert(som_ir_verify(&m).error);
    code[5].b=1; code[5].a=2; assert(som_ir_verify(&m).error);
    code[5].a=1; code[0].op=SOM_IR_JUMP;
    assert(!som_ir_run(v,&m,0,obj,0,NULL,10));
    code[0].a=7; assert(som_ir_verify(&m).error);
    code[0].op=SOM_IR_TRUE; code[1].op=SOM_IR_JTRUE; code[1].a=4;
    code[2].op=SOM_IR_SELF; assert(som_ir_verify(&m).error);
    som_destroy(v);
    return 0;
}
