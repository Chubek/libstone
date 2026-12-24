#define LAPIS_IMPLEMENTATION
#include "lapis.h"
#include "som_ir_vm.h"

int main(void){
    const char source[]="items = [10, 20, 30]\nitems.length";
    lapis_program *program=NULL;
    lapis_error error;
    if(lapis_compile(source,sizeof source-1,&program,&error)!=LAPIS_OK)return 1;
    som_vm *vm=som_create(NULL);
    if(!vm){lapis_program_free(program);return 1;}
    const som_ir_module *ir=lapis_ir(program);
    som_value value=som_ir_run(vm,ir,0,som_nil(vm),0,NULL,100);
    int64_t n=0;
    int ok=som_get_int(value,&n) && n==3;
    if(ok)printf("%lld\n",(long long)n);
    else fprintf(stderr,"%s\n",som_error(vm));
    som_destroy(vm);
    lapis_program_free(program);
    return !ok;
}
