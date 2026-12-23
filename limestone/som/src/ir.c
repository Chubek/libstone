#include "som_ir_vm.h"
#include "som_sdk.h"
#include <string.h>

som_value som_ir_run(som_vm *vm,const som_ir_module *m,size_t id,
                     som_value self,size_t argc,const som_value *argv,size_t budget){
    if(!vm)return NULL;
    som_ir_report check=som_ir_verify(m);
    if(check.error)return som_fail(vm,check.error);
    if(id>=m->nf || !self || (argc && !argv))return som_fail(vm,"invalid IR invocation");
    const som_ir_func *f=m->funcs+id;
    if(f->captured || argc!=f->arity || f->locals>=SIZE_MAX-check.peak)
        return som_fail(vm,"invalid IR frame");
    som_value *locals=calloc(f->locals+check.peak+1,sizeof(*locals));
    if(!locals)return som_fail(vm,"IR frame allocation failed");
    som_value *stack=locals+f->locals,result=NULL;
    for(size_t i=0;i<f->locals;i++){
        locals[i]=i<argc?argv[i]:som_nil(vm);
        if(!locals[i]){som_fail(vm,"null IR argument");goto done;}
    }
    size_t pc=f->entry,sp=0;
    while(budget--){
        const som_ir_insn *x=m->code+pc++;
        size_t a=x->a;
        som_value value=NULL;
        switch(x->op){
        case SOM_IR_NIL:value=som_nil(vm);break;
        case SOM_IR_TRUE:case SOM_IR_FALSE:value=som_bool(vm,x->op==SOM_IR_TRUE);break;
        case SOM_IR_SELF:value=self;break;
        case SOM_IR_INT:value=som_int(vm,x->integer);break;
        case SOM_IR_FLOAT:value=som_double(vm,x->real);break;
        case SOM_IR_LOAD:value=locals[a];break;
        case SOM_IR_STORE:locals[a]=stack[sp-1];continue;
        case SOM_IR_POP:sp--;continue;
        case SOM_IR_DUP:value=stack[sp-1];break;
        case SOM_IR_ARRAY:
            value=som_array(vm,a);
            sp-=a;
            for(size_t i=0;value && i<a;i++)
                if(!som_put(value,i+1,stack[sp+i]))value=NULL;
            break;
        case SOM_IR_STRING:case SOM_IR_CONST:case SOM_IR_IVGET:
        case SOM_IR_IVSET:case SOM_IR_CALL:{
            const char *name=m->texts[a].p;
            if(strlen(name)!=m->texts[a].n){som_fail(vm,"embedded NUL in SOM text");goto done;}
            if(x->op==SOM_IR_STRING)value=som_string(vm,name);
            else if(x->op==SOM_IR_CONST)value=som_global(vm,name);
            else if(x->op==SOM_IR_IVGET)value=som_field(self,name);
            else if(x->op==SOM_IR_IVSET){
                if(som_set_field(self,name,stack[sp-1]))continue;
            }else{
                sp-=1+x->b;
                value=som_send(vm,stack[sp],name,x->b,stack+sp+1);
                if(!value)goto done;
            }
            break;}
        case SOM_IR_JUMP:pc=a;continue;
        case SOM_IR_JTRUE:case SOM_IR_JFALSE:case SOM_IR_AND:case SOM_IR_OR:{
            som_value top=stack[--sp];
            int truth=top!=som_nil(vm) && top!=som_bool(vm,0);
            if(truth==(x->op==SOM_IR_JTRUE || x->op==SOM_IR_OR)){
                pc=a;
                if(x->op==SOM_IR_AND || x->op==SOM_IR_OR)sp++;
            }
            continue;}
        case SOM_IR_RETURN:result=stack[sp-1];goto done;
        default:som_fail(vm,"operation outside SOM message profile");goto done;
        }
        if(!value){som_fail(vm,"IR operation failed");goto done;}
        stack[sp++]=value;
    }
    som_fail(vm,"IR step limit");
done:
    free(locals);
    return result;
}
