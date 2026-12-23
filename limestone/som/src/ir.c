#include "som_ir_vm.h"
#include "som_sdk.h"
#include <math.h>
#include <string.h>

static int truthy(som_vm *vm,som_value value){
    return value!=som_nil(vm) && value!=som_bool(vm,0);
}

static int multiply(int64_t left,int64_t right,int64_t *result){
    if(left>0 && (right>INT64_MAX/left || right<INT64_MIN/left))return 0;
    if(left<0 && ((right>0 && left<INT64_MIN/right) ||
                  (right<0 && left<INT64_MAX/right)))return 0;
    *result=left*right;
    return 1;
}

static som_value integer_binary(som_vm *vm,som_ir_opcode op,int64_t left,int64_t right){
    int64_t result;
    switch(op){
    case SOM_IR_ADD:
        if((right>0 && left>INT64_MAX-right) || (right<0 && left<INT64_MIN-right))
            goto overflow;
        result=left+right;
        break;
    case SOM_IR_SUB:
        if((right>0 && left<INT64_MIN+right) || (right<0 && left>INT64_MAX+right))
            goto overflow;
        result=left-right;
        break;
    case SOM_IR_MUL:
        if(!multiply(left,right,&result))goto overflow;
        break;
    case SOM_IR_DIV: case SOM_IR_MOD:{
        if(!right)return som_fail(vm,"division by zero");
        if(left==INT64_MIN && right==-1){
            if(op==SOM_IR_DIV)goto overflow;
            return som_int(vm,0);
        }
        int64_t quotient=left/right,remainder=left%right;
        if(remainder && (remainder<0)!=(right<0)){
            quotient--;
            remainder+=right;
        }
        result=op==SOM_IR_DIV?quotient:remainder;
        break;
    }
    case SOM_IR_POW:
        result=1;
        while(right){
            if((right&1) && !multiply(result,left,&result))goto overflow;
            right/=2;
            if(right && !multiply(left,left,&left))goto overflow;
        }
        break;
    case SOM_IR_SHL:
        if(right<0 || right>=64)return som_fail(vm,"invalid shift count");
        result=left;
        for(int64_t i=0;i<right;i++)
            if(!multiply(result,2,&result))goto overflow;
        break;
    default:return som_fail(vm,"invalid integer operation");
    }
    return som_int(vm,result);
overflow:
    return som_fail(vm,"integer overflow");
}

static som_value compare(som_vm *vm,som_ir_opcode op,int less,int greater,int equal){
    switch(op){
    case SOM_IR_LT:return som_bool(vm,less);
    case SOM_IR_LE:return som_bool(vm,less || equal);
    case SOM_IR_GT:return som_bool(vm,greater);
    default:return som_bool(vm,greater || equal);
    }
}

static som_value concatenate_arrays(som_vm *vm,som_value left,som_value right){
    size_t left_count=som_length(left),right_count=som_length(right);
    if(right_count>SIZE_MAX-left_count)return som_fail(vm,"IR array too large");
    size_t count=left_count+right_count;
    som_value result=som_array(vm,count);
    if(!result)return NULL;
    for(size_t i=0;i<count;i++){
        som_value item=i<left_count?som_at(left,i+1):som_at(right,i-left_count+1);
        if(!som_put(result,i+1,item))return som_fail(vm,"invalid array item");
    }
    return result;
}

static som_value binary(som_vm *vm,som_ir_opcode op,som_value left,som_value right){
    if(op==SOM_IR_EQ || op==SOM_IR_NE)
        return som_send(vm,left,op==SOM_IR_EQ?"=":"<>",1,&right);
    if(op==SOM_IR_ADD && som_type(left)==SOM_ARRAY && som_type(right)==SOM_ARRAY)
        return concatenate_arrays(vm,left,right);
    if(som_type(left)==SOM_STRING && som_type(right)==SOM_STRING){
        if(op==SOM_IR_ADD)return som_send(vm,left,"concatenate:",1,&right);
        if(op>=SOM_IR_LT && op<=SOM_IR_GE){
            size_t left_size,right_size;
            const char *l=som_get_string_bytes(left,&left_size);
            const char *r=som_get_string_bytes(right,&right_size);
            int order=memcmp(l,r,left_size<right_size?left_size:right_size);
            if(!order) order=(left_size>right_size)-(left_size<right_size);
            return compare(vm,op,order<0,order>0,order==0);
        }
    }
    int64_t i,j;
    double x,y;
    int left_int=som_get_int(left,&i),right_int=som_get_int(right,&j);
    if((!left_int && !som_get_double(left,&x)) ||
       (!right_int && !som_get_double(right,&y)))
        return som_fail(vm,"arithmetic requires numeric operands");
    if(op>=SOM_IR_LT && op<=SOM_IR_GE){
        if(left_int && right_int)return compare(vm,op,i<j,i>j,i==j);
        long double a=left_int?(long double)i:x,b=right_int?(long double)j:y;
        return compare(vm,op,a<b,a>b,a==b);
    }
    if(left_int && right_int && (op!=SOM_IR_POW || j>=0))
        return integer_binary(vm,op,i,j);
    if(left_int)x=(double)i;
    if(right_int)y=(double)j;
    switch(op){
    case SOM_IR_ADD:return som_double(vm,x+y);
    case SOM_IR_SUB:return som_double(vm,x-y);
    case SOM_IR_MUL:return som_double(vm,x*y);
    case SOM_IR_DIV:
        if(y!=0.0)return som_double(vm,x/y);
        if(x==0.0 || isnan(x))return som_double(vm,NAN);
        return som_double(vm,!!signbit(x)==!!signbit(y)?INFINITY:-INFINITY);
    case SOM_IR_MOD:{
        if(!y)return som_fail(vm,"division by zero");
        double remainder=fmod(x,y);
        if(remainder && (remainder<0)!=(y<0))remainder+=y;
        return som_double(vm,remainder);
    }
    case SOM_IR_POW:return som_double(vm,pow(x,y));
    default:return som_fail(vm,"shift requires integer operands");
    }
}

static som_value unary(som_vm *vm,som_ir_opcode op,som_value operand){
    if(op==SOM_IR_NOT)return som_bool(vm,!truthy(vm,operand));
    int64_t i;
    double real;
    if(som_get_int(operand,&i)){
        if(op==SOM_IR_POS)return operand;
        if(i==INT64_MIN)return som_fail(vm,"integer overflow");
        return som_int(vm,-i);
    }
    if(som_get_double(operand,&real))
        return op==SOM_IR_POS?operand:som_double(vm,-real);
    return som_fail(vm,"unary operator requires a numeric operand");
}

static som_value index_value(som_vm *vm,som_value target,som_value key,som_value assigned){
    int64_t index;
    som_kind kind=som_type(target);
    if(!som_get_int(key,&index) || (kind!=SOM_ARRAY && (kind!=SOM_STRING || assigned)))
        return som_fail(vm,"unsupported index operation");

    size_t length=som_length(target),offset;
    const char *text=kind==SOM_STRING?som_get_string_bytes(target,&length):NULL;
    if(index<0){
        uint64_t distance=(uint64_t)(-(index+1))+1;
        offset=distance>length?length:length-(size_t)distance;
    }else{
        offset=(uint64_t)index>=length?length:(size_t)index;
    }
    if(assigned){
        if(offset==length || !som_put(target,offset+1,assigned))
            return som_fail(vm,"invalid array assignment");
        return assigned;
    }
    if(offset==length)return som_nil(vm);
    if(!text)return som_at(target,offset+1);
    return som_string_bytes(vm,text+offset,1);
}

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
    size_t *marks=NULL,nmarks=0,mark_capacity=0;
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
                if(!som_put(value,i+1,stack[sp+i]))value=som_fail(vm,"invalid array item");
            break;
        case SOM_IR_INDEX:case SOM_IR_SETINDEX:{
            som_value assigned=x->op==SOM_IR_SETINDEX?stack[--sp]:NULL;
            sp-=2;
            value=index_value(vm,stack[sp],stack[sp+1],assigned);
            break;}
        case SOM_IR_ADD:case SOM_IR_SUB:case SOM_IR_MUL:case SOM_IR_DIV:
        case SOM_IR_MOD:case SOM_IR_POW:case SOM_IR_SHL:
        case SOM_IR_EQ:case SOM_IR_NE:case SOM_IR_LT:case SOM_IR_LE:case SOM_IR_GT:case SOM_IR_GE:
            sp-=2;
            value=binary(vm,x->op,stack[sp],stack[sp+1]);
            break;
        case SOM_IR_NEG:case SOM_IR_POS:case SOM_IR_NOT:
            value=unary(vm,x->op,stack[--sp]);
            break;
        case SOM_IR_STRING:case SOM_IR_SYMBOL:case SOM_IR_CONST:case SOM_IR_IVGET:
        case SOM_IR_IVSET:case SOM_IR_CALL:{
            const char *name=m->texts[a].p;
            size_t length=m->texts[a].n;
            if(x->op==SOM_IR_STRING)value=som_string_bytes(vm,name,length);
            else if(x->op==SOM_IR_SYMBOL)value=som_symbol_bytes(vm,name,length);
            else if(memchr(name,0,length)){som_fail(vm,"embedded NUL in SOM name");goto done;}
            else if(x->op==SOM_IR_CONST){
                value=som_global(vm,name);
                if(!value)som_fail(vm,"unknown IR global");
            }else if(x->op==SOM_IR_IVGET){
                value=som_field(self,name);
                if(!value)som_fail(vm,"unknown IR field");
            }else if(x->op==SOM_IR_IVSET){
                if(som_set_field(self,name,stack[sp-1]))continue;
                som_fail(vm,"invalid IR field assignment");
            }else{
                sp-=1+x->b;
                value=som_send(vm,stack[sp],name,x->b,stack+sp+1);
            }
            break;}
        case SOM_IR_JUMP:pc=a;continue;
        case SOM_IR_JTRUE:case SOM_IR_JFALSE:case SOM_IR_AND:case SOM_IR_OR:{
            som_value top=stack[--sp];
            if(truthy(vm,top)==(x->op==SOM_IR_JTRUE || x->op==SOM_IR_OR)){
                pc=a;
                if(x->op==SOM_IR_AND || x->op==SOM_IR_OR)sp++;
            }
            continue;}
        case SOM_IR_LOOP:
            if(nmarks==mark_capacity){
                /* The verifier bounds nesting by the number of instructions. */
                size_t capacity=mark_capacity?mark_capacity*2:4;
                size_t *grown=realloc(marks,capacity*sizeof(*marks));
                if(!grown){som_fail(vm,"IR loop allocation failed");goto done;}
                marks=grown;
                mark_capacity=capacity;
            }
            marks[nmarks++]=sp;
            continue;
        case SOM_IR_REWIND:case SOM_IR_UNLOOP:
            sp=marks[nmarks-1];
            if(x->op==SOM_IR_UNLOOP)nmarks--;
            continue;
        case SOM_IR_RETURN:result=stack[sp-1];goto done;
        default:som_fail(vm,"operation outside SOM message profile");goto done;
        }
        if(!value)goto done;
        stack[sp++]=value;
    }
    som_fail(vm,"IR step limit");
 done:
    free(marks);
    free(locals);
    return result;
}
