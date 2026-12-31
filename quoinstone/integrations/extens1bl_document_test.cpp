#include "extens1bl_document.hpp"
#include <cassert>
#include <iostream>
using namespace quoinstone;
int main(){
    std::string emitted;std::string count="12";
    document::ScriptContext ctx([&](std::string_view op,const document::ScriptContext::Arguments& args)->std::string{
        if(op=="emit"){for(auto& x:args)emitted+=x;return {};}
        if(op=="get_count"){assert(args.size()==1&&args[0]=="1");return count;}
        if(op=="set_count"){assert(args.size()==2&&args[0]=="1");count=args[1];return {};}
        throw std::invalid_argument("unsupported test operation");
    });
    using integrations::evaluate_extens1bl_document;
    if(ex1_available(EX1_CCAMR)){
        assert(evaluate_extens1bl_document(EX1_CCAMR,"tex.emit('a', 2); tex.set_count(1,tex.get_count(1)+1); return 'lua'",ctx)=="lua");
        assert(emitted=="a2"&&count=="13");
    }
    if(ex1_available(EX1_XTL)){
        assert(evaluate_extens1bl_document(EX1_XTL,"tex::emit t c l; tex set_count 1 32; return [tex::get_count 1]",ctx)=="32");
        assert(emitted.ends_with("tcl")&&count=="32");
    }
    if(ex1_available(EX1_LAZULI)){
        evaluate_extens1bl_document(EX1_LAZULI,"extens1bl(\"tex.emit\", [\"ruby\"])",ctx);
        assert(emitted.ends_with("ruby"));
    }
    std::cout<<"Extens1bl document bridge checks passed\n";
}
