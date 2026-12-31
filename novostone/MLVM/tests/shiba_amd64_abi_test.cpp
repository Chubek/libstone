#include "MLVM/interop/shiba_amd64_abi.hpp"
#include "MLVM/backend/native.h"
#include <cstring>
#include <iostream>
#include <vector>
#include <string>
using namespace mlvm::interop::shiba_amd64;
static unsigned checks=0;
static void check(bool b,const char *why){++checks;if(!b)throw std::runtime_error(why);}
static sh_id find(sh_context *c,const char *kind,const char *name) {
    std::vector<sh_id> pending{sh_root(c,SH_AST)};
    while(!pending.empty()){
        auto id=pending.back();pending.pop_back();sh_node n{};
        check(sh_get(c,SH_AST,id,&n),"AST read");
        if(!std::strcmp(n.kind,kind)&&!std::strcmp(n.text,name))return id;
        for(size_t i=0;i<n.count;++i)pending.push_back(n.children[i]);
    }
    throw std::runtime_error("node not found");
}
static void compile(sh_context *c,std::string_view source) {
    check(sh_compile(c,source.data(),source.size(),"cephyr-abi.c",nullptr),"Shiba30 compilation");
}
static const mlvm_k_value *at(const mlvm_k_value *v,const char *key) {
    auto x=mlvm_k_get(v,key);check(x,"missing ABI field");return x;
}
static std::string_view str(const mlvm_k_value *v,const char *key) {
    auto x=at(v,key);check(x->kind==MLVM_K_STRING,"ABI string");return x->as.string;
}
static long long num(const mlvm_k_value *v,const char *key){
    auto x=at(v,key);check(x->kind==MLVM_K_INTEGER,"ABI integer");return x->as.integer;
}
static Value invoke(const Value &payload,const char *op,const char *kernel="bekern.codegen.calling_convention") {
    auto o=object();put(o.get(),"operation",text(op));
    auto env=owned(mlvm_bekern_run(kernel,payload.get(),o.get()));
    auto r=at(env.get(),"result");check(str(r,"status")=="ok","BEKERN ABI operation");
    return owned(mlvm_k_clone(at(r,"value")));
}
static Value classify(const Value &payload){return invoke(payload,"assign_args");}
static void emit(const Value &v){
    auto xs=at(v.get(),"instructions");check(xs->kind==MLVM_K_ARRAY,"machine instructions");
    for(size_t i=0;i<xs->as.array.len;++i)std::cout<<"    "<<str(xs->as.array.items[i],"text")<<'\n';
}
static void native_wrapper(sh_context *c) {
    compile(c,"struct Mix { double fp; long n; };"
              "struct Mix relay(struct Mix m,long n,double d);");
    auto p=signature_for_node(c,find(c,"binding","relay"));
    auto args=at(p.get(),"args");check(args->kind==MLVM_K_ARRAY&&args->as.array.len==3,"relay signature");
    const long long offsets[]={-16,-24,-32};
    for(size_t i=0;i<3;++i)
        put(args->as.array.items[i],"frame_offset",owned(mlvm_k_integer(offsets[i])));
    put(p.get(),"frame_size",integer(64));
    put(p.get(),"capture_entry",owned(mlvm_k_bool(1)));
    std::cout<<".intel_syntax noprefix\n.text\n.globl mlvm_bridge_wrapper\n.type mlvm_bridge_wrapper,@function\nmlvm_bridge_wrapper:\n";
    emit(invoke(p,"emit_prologue","bekern.codegen.emission"));
    emit(invoke(p,"assign_args"));
    put(p.get(),"target",text("callee_bridge"));put(p.get(),"result_offset",owned(mlvm_k_integer(-48)));
    emit(invoke(p,"lower_call"));
    put(p.get(),"frame_offset",owned(mlvm_k_integer(-48)));
    emit(invoke(p,"lower_return"));emit(invoke(p,"emit_epilogue","bekern.codegen.emission"));
    std::cout<<".size mlvm_bridge_wrapper,.-mlvm_bridge_wrapper\n.section .note.GNU-stack,\"\",@progbits\n";
}
static const mlvm_k_value *piece(const mlvm_k_value *x,size_t index){
    auto p=at(x,"pieces");check(p->kind==MLVM_K_ARRAY&&index<p->as.array.len,"piece index");
    return p->as.array.items[index];
}
template<class F>static void rejects(F f){
    bool failed=false;try{f();}catch(const std::invalid_argument &){failed=true;}check(failed,"unsupported type accepted");
}
int main() {
    std::unique_ptr<sh_context,decltype(&sh_free)> holder(sh_new(),sh_free);auto c=holder.get();
    try {
        check(c!=nullptr,"Shiba context");
        configure_target(c);
        check(sh_set_semantic_analysis(c,1),"enable semantics");
        compile(c,"struct Mix { double fp; long n; };"
                  "struct Nested { int pre; struct Pair { int i; float f; } pair; };"
                  "struct Wide { long a; long b; long c; };"
                  "struct Wide f(struct Mix m, struct Nested n, ...);"
                  "int g(int a[3], struct Mix *p);"
                  "union Mixed { double d; long i; }; union Mixed u;"
                  "struct Array { float a[3]; };struct Array fa;"
                  "double vararg;");
        check(sh_semantic_status(c)==SH_SEMANTIC_CHECKED,"checked graph");
        auto sig=signature_for_node(c,find(c,"binding","f"));auto out=classify(sig);
        auto ret=at(out.get(),"return_location");check(str(ret,"kind")=="indirect","wide result");
        auto locations=at(out.get(),"locations");
        auto a=at(locations,"arg0");check(str(piece(a,0),"register")=="xmm0"&&
            str(piece(a,1),"register")=="rsi","mixed record layout from Shiba");
        auto b=at(locations,"arg1");check(str(piece(b,0),"register")=="rdx"&&
            str(piece(b,1),"register")=="xmm1","nested straddling layout from Shiba");
        check(num(out.get(),"al")==2,"variadic fixed vector arguments");
        auto desc=type_descriptor(c,sh_c23_type_for_node(c,find(c,"binding","vararg")));
        push(const_cast<mlvm_k_value*>(at(sig.get(),"args")),argument("anonymous",std::move(desc)));
        out=classify(sig);check(num(out.get(),"al")==3,"variadic actual from checked type");
        auto gs=signature_for_node(c,find(c,"binding","g"));auto gg=classify(gs);
        auto gl=at(gg.get(),"locations");check(str(gl,"arg0")=="rdi"&&str(gl,"arg1")=="rsi","array decay");
        auto ud=type_descriptor(c,sh_c23_type_for_node(c,find(c,"binding","u")));
        check(str(ud.get(),"kind")=="union"&&num(ud.get(),"size")==8,"union layout");
        auto ad=type_descriptor(c,sh_c23_type_for_node(c,find(c,"binding","fa")));
        auto fields=at(ad.get(),"fields");check(fields->kind==MLVM_K_ARRAY&&fields->as.array.len==1,"array field");
        check(num(at(fields->as.array.items[0],"type"),"count")==3,"array extent");
        // Checked syntax is not sufficient if a target representation is unmodeled.
        compile(c,"long double bad(long double x);");
        rejects([&]{(void)signature_for_node(c,find(c,"binding","bad"));});
        compile(c,"struct Flex { int n; char data[]; };struct Flex fl;");
        rejects([&]{(void)type_descriptor(c,sh_c23_type_for_node(c,find(c,"binding","fl")));});
        configure_target(c);
        rejects([&]{(void)type_descriptor(c,SH_C23_TYPE_NONE);});
        native_wrapper(c);
        std::cerr<<"Shiba30 -> BEKERN ABI bridge checks: "<<checks<<'\n';
    } catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
