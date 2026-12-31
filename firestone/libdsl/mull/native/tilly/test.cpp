#include "Native.hpp"
#include <iostream>
static void double_it(ex1_call* c,void*,const ex1_value* args,size_t n) {
    if(n!=1||ex1_call_language(c)!=EX1_TILLY){ex1_fail(c,"bad arguments");return;}
    ex1_value result{};result.type=EX1_I64;result.as.i64=args[0].as.i64*2;
    ex1_return(c,&result);
}
int main() {
    if (!ex1_available(EX1_TILLY)) return 77;
    try {
        mull::Runtime vm(std::vector<std::filesystem::path>{});
        mull::tilly::install(vm);
        vm.define("source",mull::Value(R"(G:Declare(Program, type: CLI, specs: YAML){
 $schema: "CLISpecs.schema.json@v1"
 name: "MuLL bridge"
}; Host:Array{Expr:Eval{6*7}; Host:Value{-5};};)"));
        auto result=vm.run("return Tilly:Eval(source,\"list<i64>\");");
        if(result.list().size()!=2||result.list()[0].number()!=42||result.list()[1].number()!=-5) return 1;
        if(!vm.run("return Tilly:Available();").truth()) return 1;
        try { vm.run("return Tilly:Eval(source,\"i64\");"); return 1; }
        catch(const mull::Error&) {}
        auto registry=std::unique_ptr<ex1_registry,decltype(&ex1_registry_free)>(ex1_registry_new(),ex1_registry_free);
        ex1_type p[]={EX1_I64};ex1_function f{"demo.twice",p,1,EX1_I64,double_it,nullptr};
        if(!registry||ex1_register(registry.get(),&f)!=EX1_OK)return 1;
        mull::Runtime vm2(std::vector<std::filesystem::path>{});
        mull::tilly::install(vm2,registry.get());registry.reset();
        vm2.define("source",mull::Value(R"(G:Declare(Program, type: CLI, specs: YAML){
 $schema: "CLISpecs.schema.json@v1"
 name: "MuLL registry"
}; Host:Call(name: "demo.twice"){Host:Value{21};};)"));
        if(vm2.run("return Tilly:Eval(source,\"i64\");").number()!=42)return 1;
        std::cout << "MuLL -> Tilly typed evaluation and native registry passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
