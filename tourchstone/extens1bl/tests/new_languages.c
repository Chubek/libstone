#include <extens1bl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define TILLY "G:Declare(Program, type: CLI, specs: YAML){\n $schema: \"CLISpecs.schema.json@v1\"\n name: \"Extension test\"\n};\n"
static ex1_language expected_language;
static void twice(ex1_call* c,void* user,const ex1_value* a,size_t n) {
    (void)user;CHECK(ex1_call_language(c)==expected_language);CHECK(n==1);CHECK(a[0].type==EX1_I64);
    if(a[0].as.i64>INT64_MAX/2||a[0].as.i64<INT64_MIN/2){ex1_fail(c,"overflow");return;}
    ex1_value result={.type=EX1_I64,.as.i64=2*a[0].as.i64};CHECK(ex1_return(c,&result)==EX1_OK);
}
static void echo(ex1_call* c,void* user,const ex1_tree* a,size_t n) {
    (void)user;CHECK(n==1);CHECK(ex1_call_language(c)==expected_language);CHECK(ex1_return_tree(c,a)==EX1_OK);
}
static void huge(ex1_call* c,void* user,const ex1_value* a,size_t n) {
    (void)user;(void)a;CHECK(n==0);ex1_value v={.type=EX1_I64,.as.i64=INT64_MAX};CHECK(ex1_return(c,&v)==EX1_OK);
}
static const ex1_tree* tree(ex1_session* s,const char* src,const char* schema) {
    const ex1_tree* out=NULL;ex1_status status=ex1_eval_tree(s,src,strlen(src),schema,&out);
    if(status!=EX1_OK)fprintf(stderr,"%s: %s\n%s\n",ex1_status_name(status),ex1_error(s),src);
    CHECK(status==EX1_OK&&out);return out;
}
static void reject(ex1_session* s,const char* src,const char* schema) {
    const ex1_tree* out=NULL;CHECK(ex1_eval_tree(s,src,strlen(src),schema,&out)!=EX1_OK);
    CHECK(ex1_error(s)&&*ex1_error(s));
}
int main(void) {
    ex1_registry* r=ex1_registry_new();CHECK(r);
    static const ex1_type p[]={EX1_I64};
    const ex1_function a={"math.twice",p,1,EX1_I64,twice,NULL};
    const ex1_function b={"math.huge",NULL,0,EX1_I64,huge,NULL};
    const ex1_tree_function c={"tree.echo","(map<list<i64>>)->map<list<i64>>",echo,NULL};
    CHECK(ex1_register(r,&a)==EX1_OK);CHECK(ex1_register(r,&b)==EX1_OK);CHECK(ex1_register_tree(r,&c)==EX1_OK);
    for(int i=EX1_TILLY;i<=EX1_MULL;++i) {
        expected_language=(ex1_language)i;ex1_session* s=NULL;
        if(!ex1_available(expected_language)) {CHECK(ex1_open(r,expected_language,&s)==EX1_UNAVAILABLE);continue;}
        CHECK(ex1_open(r,expected_language,&s)==EX1_OK);
        if(i==EX1_TILLY) {
            CHECK(tree(s,TILLY "Host:Call(name: \"math.twice\"){Expr:Eval{20+1};};","i64")->value.as.i64==42);
            CHECK(tree(s,TILLY "Host:Call(name: \"math.huge\");","i64")->value.as.i64==INT64_MAX);
            const ex1_tree* value=tree(s,TILLY "Host:Call(name: \"tree.echo\"){Host:Map{Host:Entry(key: \"left\"){Host:Array{Host:Value{1}; Host:Value{-2};};};};};","map<list<i64>>");
            CHECK(value->count==1&&value->items[0].count==2&&value->items[0].items[1].value.as.i64==-2);
            CHECK(tree(s,TILLY "Host:List;","list<string>")->count==3);
            CHECK(tree(s,TILLY "Host:Nil;","nil")->value.type==EX1_NIL);
            CHECK(tree(s,TILLY "Host:Real{1.25};","f64")->value.as.f64==1.25);
            CHECK(tree(s,TILLY "Host:Value{false};","bool")->value.as.boolean==0);
            CHECK(tree(s,TILLY "Host:Signature(name: \"math.twice\");","string")->value.as.string.size>0);
            reject(s,TILLY "Host:Call(name: \"math.twice\"){Host:Value{false};};","i64");
            reject(s,TILLY "Host:Call(name: \"missing\");","i64");
            reject(s,"G:Declare(Module){bad};","nil");
            reject(s,TILLY "Host:Value{true};","i64");
            CHECK(tree(s,TILLY "Expr:Eval{6*7};","i64")->value.as.i64==42);
        } else {
            CHECK(tree(s,"return extens1bl(\"math.twice\",21);","i64")->value.as.i64==42);
            const ex1_tree* value=tree(s,"return extens1bl(\"tree.echo\",{left:[1,-2]});","map<list<i64>>");
            CHECK(value->count==1&&value->items[0].count==2&&value->items[0].items[1].value.as.i64==-2);
            CHECK(tree(s,"return extens1bl_list();","list<string>")->count==3);
            reject(s,"return extens1bl(\"math.huge\");","i64");
            reject(s,"return extens1bl(\"math.twice\",0.5);","i64");
            reject(s,"return extens1bl(\"missing\");","i64");
            CHECK(tree(s,"return 42;","i64")->value.as.i64==42);
            ex1_value scalar;CHECK(ex1_eval(s,"return 42;",10,&scalar)==EX1_OK&&scalar.type==EX1_F64&&scalar.as.f64==42);
        }
        ex1_close(s);printf("backend %d passed\n",i);
    }
    ex1_registry_free(r);return 0;
}
