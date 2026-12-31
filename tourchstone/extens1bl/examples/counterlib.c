#include "counterlib.h"
static void increment(ex1_call *call,void *user,const ex1_value *args,size_t count){
    int64_t *counter=user;
    (void)count;
    int64_t delta=args[0].as.i64;
    if((delta>0&&*counter>INT64_MAX-delta)||(delta<0&&*counter<INT64_MIN-delta)){
        ex1_fail(call,"counter overflow");return;
    }
    *counter+=delta;
    ex1_value v={.type=EX1_I64,.as.i64=*counter};
    ex1_return(call,&v);
}
ex1_status counter_register(ex1_registry *registry, int64_t *counter){
    if(!counter)return EX1_INVALID;
    const ex1_type types[]={EX1_I64};
    ex1_function fn={"counter.add",types,1,EX1_I64,increment,counter};
    return ex1_register(registry,&fn);
}
