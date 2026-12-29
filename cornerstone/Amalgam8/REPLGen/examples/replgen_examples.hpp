#pragma once
#include <replgen/ccamr.hpp>
#ifdef REPLGEN_WITH_XTL
#include <replgen/xtl.hpp>
#endif
namespace examples {
inline void configure(replgen::Registry& r){
    replgen::register_ccamr_scripts(r);
    replgen::lua_directive(r,"luaecho","return repl_args");
#ifdef REPLGEN_WITH_XTL
    replgen::register_xtl_scripts(r);
    replgen::xtl_directive(r,"tclecho","set repl_args");
#endif
    replgen::install(r,{replgen::sdk_version,"example",[](replgen::Registry& registry){
        registry.directive("upper",[](replgen::DirectiveContext&,std::string_view s){
            std::string out(s);
            for(char& c:out)if(c>='a'&&c<='z')c=static_cast<char>(c-'a'+'A');
            return replgen::Result{true,out};
        });
    }});
}
}
