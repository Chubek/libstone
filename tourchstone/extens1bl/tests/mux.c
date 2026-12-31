#include <extens1bl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static unsigned checks;
static int calls;
static ex1_session *active;
static void echo(ex1_call *c,void *user,const ex1_value *a,size_t n){
    CHECK(n==1);CHECK(a[0].type==*(const ex1_type*)user);
    CHECK(ex1_call_language(c)>=EX1_CCAMR&&ex1_call_language(c)<=EX1_XTL);
    ++calls;CHECK(ex1_return(c,a)==EX1_OK);
}
static void copied(ex1_call *c,void *u,const ex1_value *a,size_t n){
    (void)u;(void)a;(void)n;
    char buffer[]="transient";
    ex1_value v={.type=EX1_STRING,.as.string={buffer,sizeof(buffer)-1}};
    CHECK(ex1_return(c,&v)==EX1_OK);memset(buffer,'x',sizeof(buffer));
}
static void bytes_result(ex1_call *c,void *u,const ex1_value *a,size_t n){
    (void)u;(void)a;(void)n;
    char buffer[]={'a',0,'b'};
    ex1_value v={.type=EX1_STRING,.as.string={buffer,sizeof buffer}};
    CHECK(ex1_return(c,&v)==EX1_OK);
}
static void fail_native(ex1_call *c,void *u,const ex1_value *a,size_t n){
    (void)u;(void)a;(void)n;ex1_fail(c,"native failure sentinel");
}
static void no_result(ex1_call *c,void *u,const ex1_value *a,size_t n){
    (void)c;(void)u;(void)a;(void)n;
}
static void wrong_result(ex1_call *c,void *u,const ex1_value *a,size_t n){
    (void)u;(void)a;(void)n;ex1_value v={.type=EX1_I64,.as.i64=3};
    CHECK(ex1_return(c,&v)==EX1_TYPE);
}
static void reenter(ex1_call *c,void *u,const ex1_value *a,size_t n){
    (void)u;(void)a;(void)n;ex1_value v;
    CHECK(ex1_eval(active,"",0,&v)==EX1_BUSY);
    v.type=EX1_NIL;CHECK(ex1_return(c,&v)==EX1_OK);
}
static ex1_status run(ex1_session *s,const char *src,ex1_value *v){
    return ex1_eval(s,src,strlen(src),v);
}
static void ok(ex1_session *s,const char *src,ex1_value *v){
    ex1_status rc=run(s,src,v);
    if(rc!=EX1_OK)fprintf(stderr,"script %s: %s\n",src,ex1_error(s));
    CHECK(rc==EX1_OK);
}
static void text(ex1_value v,const char *s){
    CHECK(v.type==EX1_STRING);CHECK(v.as.string.size==strlen(s));
    CHECK(memcmp(v.as.string.data,s,strlen(s))==0);
}
int main(void){
    CHECK(ex1_abi_version()==EXTENS1BL_ABI_VERSION);
    ex1_registry *reg=ex1_registry_new();CHECK(reg);
    static const ex1_type types[]={EX1_NIL,EX1_BOOL,EX1_I64,EX1_F64,EX1_STRING};
    const char *names[]={"nil","boolean","integer","real","string"};
    for(size_t i=0;i<5;i++){
        ex1_function f={names[i],types+i,1,types[i],echo,(void*)(types+i)};
        CHECK(ex1_register(reg,&f)==EX1_OK);
        CHECK(ex1_register(reg,&f)==EX1_DUPLICATE);
    }
    const ex1_function extras[]={
        {"copy",NULL,0,EX1_STRING,copied,NULL},{"fail",NULL,0,EX1_NIL,fail_native,NULL},
        {"missing",NULL,0,EX1_NIL,no_result,NULL},{"wrong",NULL,0,EX1_STRING,wrong_result,NULL},
        {"reenter",NULL,0,EX1_NIL,reenter,NULL},{"bytes",NULL,0,EX1_STRING,bytes_result,NULL}};
    for(size_t i=0;i<sizeof extras/sizeof *extras;i++)CHECK(ex1_register(reg,extras+i)==EX1_OK);
    ex1_function bad={"bad..name",NULL,0,EX1_NIL,no_result,NULL};
    CHECK(ex1_register(reg,&bad)==EX1_INVALID);
    int backend_count=0;
    for(int l=EX1_CCAMR;l<=EX1_XTL;l++){
        ex1_session *s=NULL;
        if(!ex1_available((ex1_language)l)){CHECK(ex1_open(reg,(ex1_language)l,&s)==EX1_UNAVAILABLE);continue;}
        CHECK(ex1_open(reg,(ex1_language)l,&s)==EX1_OK);CHECK(s);active=s;++backend_count;
        const char *script[3][5]={
            {"return extens1bl('nil',nil)","return extens1bl('boolean',true)","return extens1bl('integer',-9223372036854775807)","return extens1bl('real',1.25)","return extens1bl('string','hello world')"},
            {"extens1bl('nil',nil)","extens1bl('boolean',true)","extens1bl('integer',-9223372036854775807)","extens1bl('real',1.25)","extens1bl('string','hello world')"},
            {"extens1bl nil {}","extens1bl boolean true","extens1bl integer -9223372036854775807","extens1bl real 1.25","extens1bl string {hello world}"}};
        ex1_value v;
        for(int i=0;i<5;i++){
            ok(s,script[l-1][i],&v);
            if(l==EX1_XTL){
                const char *expected[]={"","1","-9223372036854775807","1.25","hello world"};text(v,expected[i]);
            }else{
                CHECK(v.type==types[i]);
                if(i==1)CHECK(v.as.boolean==1);
                if(i==2)CHECK(v.as.i64==INT64_C(-9223372036854775807));
                if(i==3)CHECK(v.as.f64==1.25);
                if(i==4)text(v,"hello world");
            }
        }
        const char *forms[]={"copy","fail","missing","wrong","reenter","unknown","integer"};
        for(size_t i=0;i<7;i++){
            char src[128];
            if(l==EX1_CCAMR)snprintf(src,sizeof src,"return extens1bl('%s')",forms[i]);
            else if(l==EX1_LAZULI)snprintf(src,sizeof src,"extens1bl('%s')",forms[i]);
            else snprintf(src,sizeof src,"extens1bl %s",forms[i]);
            if(i==0){ok(s,src,&v);text(v,"transient");}
            else if(i==4)ok(s,src,&v);
            else {CHECK(run(s,src,&v)==EX1_SCRIPT);CHECK(*ex1_error(s));if(i==1)CHECK(strstr(ex1_error(s),"native failure sentinel")!=NULL);}
        }
        int prior=calls;
        const char *badarg[]={"return extens1bl('integer','abc')","extens1bl('integer','abc')","extens1bl integer abc"};
        CHECK(run(s,badarg[l-1],&v)==EX1_SCRIPT);CHECK(calls==prior);
        ok(s,script[l-1][4],&v);text(v,"hello world");
        CHECK(ex1_eval(s,"",1024*1024+1,&v)==EX1_LIMIT);
        CHECK(ex1_eval(s,"a\0b",3,&v)==EX1_INVALID);
        if(l!=EX1_XTL) CHECK(run(s,l==EX1_CCAMR?"return {}":"[]",&v)==EX1_TYPE);
        const char *binary[]={"return extens1bl('string', 'a\\0b')","extens1bl('string', \"a\\0b\")","extens1bl string \"a\\x00b\""};
        if(l!=EX1_XTL){
            ok(s,binary[l-1],&v);CHECK(v.type==EX1_STRING);CHECK(v.as.string.size==3);
            CHECK(memcmp(v.as.string.data,"a\0b",3)==0);
        }
        const char *native_bytes[]={"return extens1bl('bytes')","extens1bl('bytes')","extens1bl bytes"};
        ok(s,native_bytes[l-1],&v);CHECK(v.type==EX1_STRING);CHECK(v.as.string.size==3);
        CHECK(memcmp(v.as.string.data,"a\0b",3)==0);
        /* A registry can be amended while an existing snapshot is active. */
        const char *extra_names[]={"added.lua","added.ruby","added.tcl"};
        ex1_function later={extra_names[l-1],NULL,0,EX1_STRING,copied,NULL};
        CHECK(ex1_register(reg,&later)==EX1_OK);
        char script_later[128];
        if(l==EX1_CCAMR)snprintf(script_later,sizeof script_later,"return extens1bl('%s')",later.name);
        else if(l==EX1_LAZULI)snprintf(script_later,sizeof script_later,"extens1bl('%s')",later.name);
        else snprintf(script_later,sizeof script_later,"extens1bl %s",later.name);
        CHECK(run(s,script_later,&v)==EX1_SCRIPT);
        ex1_session *fresh=NULL;CHECK(ex1_open(reg,(ex1_language)l,&fresh)==EX1_OK);
        ok(fresh,script_later,&v);text(v,"transient");ex1_close(fresh);
        ex1_close(s);active=NULL;
    }
    ex1_registry_free(reg);
    printf("%u checks; %d backend(s), %d successful native calls\n",checks,backend_count,calls);
    return 0;
}
