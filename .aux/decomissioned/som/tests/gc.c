#include "som_sdk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { \
    if(!(test)) { fprintf(stderr,"failed at %d: %s (%s)\n",__LINE__,#test,som_error(v)); exit(1); } \
} while(0)

static int equal_text(som_value x,const char *expected) {
    const char *text=som_get_string(x);
    return text&&!strcmp(text,expected);
}

static int equal_int(som_value x,int64_t expected) {
    int64_t actual;
    return som_get_int(x,&actual)&&actual==expected;
}

typedef struct {
    som_value item, created;
} NativeValues;

static som_value retain(som_vm *v,som_value self,size_t argc,const som_value *argv,void *context) {
    (void)self;
    (void)argc;
    NativeValues *saved=context;
    saved->item=som_at(argv[0],1);
    saved->created=som_string(v,"created in a callback");
    return som_nil(v);
}

int main(void) {
    som_config conf=som_defaults();
    conf.heap_bytes=256u*1024;
    som_vm *v=som_create(&conf);
    CHECK(v);
    som_value system=som_global(v,"system");
    som_value yes=som_bool(v,1),no=som_bool(v,0),nil=som_nil(v);
    CHECK(som_load(v,
        "Probe = ( | kept |"
        " hold: item = ( kept := item )"
        " take: item after: ignore = ( ^ item at: 1 )"
        " nested = ( | live | live := 'left' + ' thing'. self touch. ^ live )"
        " touch = ( system fullGC )"
        " captured = ( | x | x := 'captured' + ' value'. ^ [system fullGC. x] )"
        " returnHome = ( [system fullGC. ^ 42] value. ^ 0 )"
        " literal = ( ^ 'method literal' )"
        " ---- | classSlot |"
        " save: value = ( classSlot := value )"
        " read = ( ^ classSlot )"
        ")"));
    CHECK(som_load(v,"Child = Probe ()"));
    NativeValues saved={0};
    som_binding bindings[]={
        {"Probe",0,"native:",1,retain,&saved},
        {"Probe",0,"retain:",1,retain,&saved},
        {"Missing",0,"invalid:",1,retain,&saved},
    };
    size_t before=som_used(v);
    CHECK(!som_install(v,SOM_ABI_VERSION,bindings,3)&&som_used(v)==before);
    CHECK(som_install(v,SOM_ABI_VERSION,bindings,2));
    CHECK(som_send(v,system,"fullGC",0,NULL)==yes);
    CHECK(som_send(v,system,"fullGC",0,NULL)==no);

    /* A cycle with no external handle is collectible, including array storage. */
    CHECK(som_eval(v,"| a | a := Array new: 4096. a at: 1 put: a. nil")==nil);
    before=som_used(v);
    CHECK(som_send(v,system,"fullGC",0,NULL)==yes);
    CHECK(before-som_used(v)>=4096u*sizeof(som_value));
    CHECK(som_send(v,system,"fullGC",0,NULL)==no);
    CHECK(equal_int(som_eval(v,"system gcStats at: 1"),4));
    CHECK(som_eval(v,"1 to: 80 do: [:i | Array new: 4096. system fullGC]. nil")==nil);

    /* Evaluate argument expressions and built-in callbacks at GC safepoints. */
    CHECK(equal_text(som_eval(v,
        "(Probe new) take: (Array with: ('temporary' + ' argument')) after: (system fullGC)"),
        "temporary argument"));
    CHECK(equal_text(som_eval(v,"Probe new nested"),"left thing"));
    CHECK(equal_int(som_eval(v,"Probe new returnHome"),42));
    CHECK(equal_int(som_eval(v,"(#(1 2 3) collect: [:x | system fullGC. x * x]) at: 3"),9));
    CHECK(equal_int(som_eval(v,"(Array new: 3 withAll: [system fullGC. 17]) at: 2"),17));

    som_value block=som_eval(v,"Probe new captured");
    CHECK(block&&som_send(v,system,"fullGC",0,NULL)==yes);
    CHECK(equal_text(som_send(v,block,"value",0,NULL),"captured value"));
    CHECK(som_eval(v,
        "system global: ('#alias#' substringFrom: 2 to: 6) put: ('global' + ' value'). nil")==nil);
    CHECK(som_send(v,system,"fullGC",0,NULL)==yes);
    CHECK(equal_text(som_global(v,"alias"),"global value"));
    CHECK(equal_text(som_eval(v,"Probe new literal"),"method literal"));
    CHECK(equal_text(som_eval(v,
        "Child save: ('class' + ' slot'). system fullGC. Child read"),"class slot"));

    /* Public handles remain valid after all guest references have been removed. */
    som_value array=som_eval(v,"Array with: ('published' + ' item')");
    som_value item=som_at(array,1);
    som_value instance=som_eval(v,"Probe new hold: ('published' + ' field')");
    som_value field=som_field(instance,"kept");
    CHECK(som_put(array,1,nil)&&som_set_field(instance,"kept",nil));
    CHECK(som_eval(v,"Probe new retain: (Array with: 'another item')")==nil);
    CHECK(som_eval(v,"Probe new native: (Array with: ('retained' + ' in a callback'))")==nil);
    CHECK(som_send(v,system,"fullGC",0,NULL)==yes);
    CHECK(equal_text(item,"published item")&&equal_text(field,"published field"));
    CHECK(equal_text(saved.item,"retained in a callback")&&equal_text(saved.created,"created in a callback"));

    som_value method=som_eval(v,"Probe methods first");
    CHECK(method);
    CHECK(!som_eval(v,"| a | a := Array new: 4096. [system fullGC. 1 / 0] value"));
    before=som_used(v);
    CHECK(som_send(v,system,"fullGC",0,NULL)==yes);
    CHECK(before-som_used(v)>=4096u*sizeof(som_value));
    CHECK(!som_eval(v,"[system fullGC. system exit: 17] value"));
    int status;
    CHECK(som_exit_status(v,&status)&&status==17);
    CHECK(som_send(v,system,"fullGC",0,NULL)==yes);
    CHECK(som_send(v,method,"holder",0,NULL)==som_global(v,"Probe"));
    CHECK(equal_text(som_eval(v,"Probe new literal"),"method literal"));
    som_destroy(v);
    return 0;
}
