#define LAPIS_IMPLEMENTATION
#include "lapis.h"
#include <assert.h>
static unsigned rng=12345;
static unsigned random_u(void){rng=rng*1664525u+1013904223u;return rng;}
int main(void){
    const char *tokens[]={"if ","end ","while ","def ","class ","else ","elsif ","return ","x ","Y ","@x ","1 ","2 ","= ","[ ","] ","{ ","} ","| ","do ","( ",") ","* ","+ ",". ","\n",", ","<< ","nil ","false ","'x' ","#a\n"};
    lapis_limits lim=lapis_default_limits();lim.steps=1000;lim.memory=65536;lim.call_depth=8;
    lapis_vm *vm=lapis_vm_new(&lim);assert(vm);
    for(unsigned i=0;i<20000;i++){char buffer[512];size_t n=0,count=random_u()%100;
        for(size_t j=0;j<count;j++){const char *s=tokens[random_u()%(sizeof tokens/sizeof *tokens)];size_t z=strlen(s);if(z>sizeof buffer-n)break;memcpy(buffer+n,s,z);n+=z;}
        lapis_program *p=NULL;lapis_error e;lapis_value v;
        if(lapis_compile(buffer,n,&p,&e)==LAPIS_OK){lapis_run(vm,p,&v,&e);lapis_program_free(p);}
        lapis_vm_reset(vm);
    }lapis_vm_free(vm);
}
