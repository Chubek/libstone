#include <extens1bl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"%d: %s\n",__LINE__,#x);exit(1);}}while(0)
static unsigned checks, calls;
static void echo(ex1_call *c,void *u,const ex1_tree *a,size_t n){
    (void)u;CHECK(n==1);CHECK(a[0].value.type==EX1_MAP);++calls;
    CHECK(ex1_return_tree(c,a)==EX1_OK);
}
static void echo_list(ex1_call *c,void *u,const ex1_tree *a,size_t n){
    (void)u;CHECK(n==1);CHECK(a[0].value.type==EX1_LIST);
    CHECK(ex1_return_tree(c,a)==EX1_OK);
}
static void new_list(ex1_call *c,void *u,const ex1_tree *a,size_t n){
    (void)u;CHECK(n==0);(void)a;
    char data[]="hello";
    ex1_tree values[2]={0};
    values[0].value.type=EX1_STRING;values[0].value.as.string=(ex1_string){data,5};
    values[1].value.type=EX1_STRING;values[1].value.as.string=(ex1_string){"world",5};
    ex1_tree v={0};v.value.type=EX1_LIST;v.items=values;v.count=2;
    CHECK(ex1_return_tree(c,&v)==EX1_OK);memset(data,'!',5);
}
static void invalid(ex1_call *c,void *u,const ex1_tree *a,size_t n){
    (void)u;(void)a;(void)n;
    ex1_tree v={0};v.value.type=EX1_LIST;v.count=1;
    CHECK(ex1_return_tree(c,&v)==EX1_INVALID);
}
static void dupmap(ex1_call *c,void *u,const ex1_tree *a,size_t n){
    (void)u;(void)a;(void)n;
    ex1_tree child[2]={0};
    child[0].value.type=EX1_I64;child[1].value.type=EX1_I64;
    ex1_string keys[2]={{"x",1},{"x",1}};
    ex1_tree v={0};v.value.type=EX1_MAP;v.items=child;v.keys=keys;v.count=2;
    CHECK(ex1_return_tree(c,&v)==EX1_TYPE);
}
static void empty(ex1_call *c,void *u,const ex1_tree *a,size_t n){
    (void)u;CHECK(n==1);CHECK(a[0].value.type==EX1_LIST);CHECK(a[0].count==0);
    CHECK(ex1_return_tree(c,a)==EX1_OK);
}
static void limit(ex1_call *c,void *u,const ex1_tree *a,size_t n){
    (void)u;(void)a;(void)n;
    ex1_tree v={0};v.value.type=EX1_LIST;v.count=4097;
    CHECK(ex1_return_tree(c,&v)==EX1_LIMIT);
}
static void scalar_cb(ex1_call *c,void *u,const ex1_value *a,size_t n){
    (void)u;CHECK(n==1);CHECK(ex1_return(c,a)==EX1_OK);
}
static ex1_status run(ex1_session *s,const char *src,const char *type,const ex1_tree **out){
    return ex1_eval_tree(s,src,strlen(src),type,out);
}
static const ex1_tree *ok(ex1_session *s,const char *src,const char *type){
    const ex1_tree *out=NULL;ex1_status rc=run(s,src,type,&out);
    if(rc!=EX1_OK)fprintf(stderr,"%s: %s: %s\n",src,ex1_status_name(rc),ex1_error(s));
    CHECK(rc==EX1_OK);CHECK(out);return out;
}
static const ex1_tree *field(const ex1_tree *t,const char *name){
    CHECK(t->value.type==EX1_MAP);
    for(size_t i=0;i<t->count;++i)if(t->keys[i].size==strlen(name)&&memcmp(t->keys[i].data,name,strlen(name))==0)return t->items+i;
    return NULL;
}
static void expect_str(const ex1_tree *t,const char *value){
    CHECK(t->value.type==EX1_STRING);CHECK(t->value.as.string.size==strlen(value));CHECK(memcmp(t->value.as.string.data,value,strlen(value))==0);
}
int main(void){
    CHECK(ex1_abi_version()==1);CHECK(ex1_tree_api_version()==1);
    ex1_registry *r=ex1_registry_new();CHECK(r);
    const ex1_tree_function f[]={
        {"tree.echo"," ( map < list < i64 > > ) -> map<list<i64>> ",echo,NULL},
        {"tree.list","()->list<string>",new_list,NULL},
        {"tree.bad","()->list<string>",invalid,NULL},
        {"tree.dup","()->map<i64>",dupmap,NULL},
        {"tree.empty","(list<bool>)->list<bool>",empty,NULL},
        {"tree.limit","()->list<i64>",limit,NULL},{"tree.roundtrip","(list<i64>)->list<i64>",echo_list,NULL}};
    for(size_t i=0;i<sizeof f/sizeof *f;++i){
        ex1_status rc=ex1_register_tree(r,f+i);
        if(rc!=EX1_OK)fprintf(stderr,"%s\n",ex1_registry_error(r));
        CHECK(rc==EX1_OK);
    }
    CHECK(ex1_register_tree(r,f)==EX1_DUPLICATE);
    ex1_tree_function bad={"bad","(list<nil>)->nil",echo,NULL};
    CHECK(ex1_register_tree(r,&bad)==EX1_TYPE);
    bad.signature="(list<i64>)->garbage";CHECK(ex1_register_tree(r,&bad)==EX1_INVALID);
    bad.signature="(i64)->i64 extra";CHECK(ex1_register_tree(r,&bad)==EX1_INVALID);
    bad.signature="(list<list<list<list<list<list<list<list<list<list<list<list<list<list<list<list<list<i64>>>>>>>>>>>>>>>>>) -> nil";
    CHECK(ex1_register_tree(r,&bad)==EX1_LIMIT);
    const ex1_type pt=EX1_I64;ex1_function sf={"scalar",&pt,1,pt,scalar_cb,NULL};
    CHECK(ex1_register(r,&sf)==EX1_OK);
    CHECK(ex1_registry_count(r)==8);
    int seen=0;
    for(size_t i=0;i<ex1_registry_count(r);++i){
        const char *name,*sig;CHECK(ex1_registry_describe(r,i,&name,&sig)==EX1_OK);
        if(strcmp(name,"tree.echo")==0){CHECK(strcmp(sig,"(map<list<i64>>)->map<list<i64>>")==0);seen++;}
        if(strcmp(name,"scalar")==0){CHECK(strcmp(sig,"(i64)->i64")==0);seen++;}
    }
    CHECK(seen==2);
    const char *scripts[]={
        "return extens1bl('tree.echo',{left={1,2},right={3}})",
        "extens1bl('tree.echo',{'left'=>[1,2],'right'=>[3]})",
        "extens1bl tree.echo [dict create left {1 2} right {3}]"};
    const char *lists[]={"return extens1bl('tree.list')","extens1bl('tree.list')","extens1bl tree.list"};
    const char *empties[]={"return extens1bl('tree.empty',{})","extens1bl('tree.empty',[])","extens1bl tree.empty {}"};
    const char *badargs[]={"return extens1bl('tree.echo',{left={[2]=5}})","extens1bl('tree.echo',{'left'=>['bad']})","extens1bl tree.echo {left {oops}}"};
    for(int l=EX1_CCAMR;l<=EX1_XTL;++l){
        if(!ex1_available((ex1_language)l))continue;
        ex1_session *s=NULL;CHECK(ex1_open(r,(ex1_language)l,&s)==EX1_OK);CHECK(ex1_session_count(s)==8);
        const char *name,*sig;CHECK(ex1_session_describe(s,0,&name,&sig)==EX1_OK);CHECK(strcmp(name,"scalar")==0);
        const char *catalogues[]={"return extens1bl_list()","extens1bl_list()","extens1bl_list"};
        const ex1_tree *v=ok(s,catalogues[l-1],"list<string>");CHECK(v->count==8);
        expect_str(v->items,"scalar");
        const char *signatures[]={"return extens1bl_signature('tree.echo')","extens1bl_signature('tree.echo')","extens1bl_signature tree.echo"};
        v=ok(s,signatures[l-1],"string");expect_str(v,"(map<list<i64>>)->map<list<i64>>");
        v=ok(s,scripts[l-1],"map<list<i64>>");
        CHECK(v->count==2);const ex1_tree *left=field(v,"left");const ex1_tree *right=field(v,"right");
        CHECK(left&&right);CHECK(left->count==2&&right->count==1);
        CHECK(left->items[0].value.as.i64==1&&left->items[1].value.as.i64==2&&right->items[0].value.as.i64==3);
        v=ok(s,lists[l-1],"list<string>");CHECK(v->count==2);expect_str(v->items,"hello");expect_str(v->items+1,"world");
        v=ok(s,empties[l-1],"list<bool>");CHECK(v->count==0);
        unsigned prior=calls;CHECK(run(s,badargs[l-1],"map<list<i64>>",&v)==EX1_SCRIPT);CHECK(calls==prior);
        const char *badcalls[]={"tree.bad","tree.dup","tree.limit"};
        for(size_t i=0;i<3;++i){
            char source[128];if(l==EX1_CCAMR)snprintf(source,sizeof source,"return extens1bl('%s')",badcalls[i]);
            else if(l==EX1_LAZULI)snprintf(source,sizeof source,"extens1bl('%s')",badcalls[i]);
            else snprintf(source,sizeof source,"extens1bl %s",badcalls[i]);
            CHECK(run(s,source,"list<string>",&v)==EX1_SCRIPT);CHECK(*ex1_error(s));
        }
        const char *typed[]={"return extens1bl('scalar',42)","extens1bl('scalar',42)","extens1bl scalar 42"};
        v=ok(s,typed[l-1],"i64");CHECK(v->value.as.i64==42);
        CHECK(run(s,typed[l-1],"garbage",&v)==EX1_INVALID);CHECK(v==NULL);
        if(l==EX1_CCAMR)CHECK(run(s,"local t={}; t[1]=t; return extens1bl('tree.empty',t)","list<bool>",&v)==EX1_SCRIPT);
        if(l==EX1_XTL)CHECK(run(s,"extens1bl tree.echo {left {1} left {2}}","map<list<i64>>",&v)==EX1_SCRIPT);
        /* Independent deterministic integer-vector round trips across the real VMs. */
        uint32_t seed=0x9e3779b9u;
        for(unsigned round=0;round<100;++round){
            char source[1024];size_t used=0;int64_t values[12];
            unsigned count=round%12;
            const char *prefix=l==EX1_CCAMR?"return extens1bl('tree.roundtrip',{":
                l==EX1_LAZULI?"extens1bl('tree.roundtrip',[":"extens1bl tree.roundtrip {";
            const char *suffix=l==EX1_CCAMR?"})":l==EX1_LAZULI?"])":"}";
            used=(size_t)snprintf(source,sizeof source,"%s",prefix);
            for(unsigned k=0;k<count;++k){
                seed=seed*UINT32_C(1664525)+UINT32_C(1013904223);
                values[k]=(int64_t)seed-INT64_C(2147483648);
                used+=(size_t)snprintf(source+used,sizeof source-used,"%s%lld",k?(l==EX1_XTL?" ":","):"",(long long)values[k]);
            }
            snprintf(source+used,sizeof source-used,"%s",suffix);
            v=ok(s,source,"list<i64>");CHECK(v->count==count);
            for(unsigned k=0;k<count;++k){CHECK(v->items[k].value.type==EX1_I64);CHECK(v->items[k].value.as.i64==values[k]);}
        }
        ex1_close(s);
    }
    ex1_registry_free(r);
    printf("%u tree checks, %u native tree echoes\n",checks,calls);
    return 0;
}
