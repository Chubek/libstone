#include <asdl/rewrite.hpp>
#include "lua_vendor.hpp"
#include <stdexcept>
#include <string_view>

namespace asdl {
namespace {
std::string_view text_arg(lua_State* l,int i) {
    if(lua_type(l,i)!=LUA_TSTRING) throw std::invalid_argument("rewrite string argument required");
    std::size_t n=0;const char* s=lua_tolstring(l,i,&n);return {s,n};
}
rewrite::Limits get_limits(lua_State* l,int index) {
    rewrite::Limits result;
    if(lua_isnoneornil(l,index)) return result;
    if(lua_type(l,index)!=LUA_TTABLE) throw std::invalid_argument("rewrite limits must be a table");
    auto get=[&](const char* key,std::size_t& value){
        lua_pushstring(l,key);lua_rawget(l,index);
        if(!lua_isnil(l,-1)) {
            if(!lua_isinteger(l,-1) || lua_tointeger(l,-1)<=0)
                throw std::invalid_argument("rewrite limit must be a positive integer");
            value=static_cast<std::size_t>(lua_tointeger(l,-1));
        }
        lua_pop(l,1);
    };
    get("nodes",result.nodes);get("depth",result.depth);get("steps",result.steps);get("rounds",result.rounds);
    return result;
}
int available(lua_State* l) {
    try {lua_pushboolean(l,rewrite::script_available(text_arg(l,1)));return 1;}
    catch(const std::exception& e){lua_pushstring(l,e.what());}
    return lua_error(l);
}
int run_provider(lua_State* l) {
    try {
        auto provider=text_arg(l,1), input=text_arg(l,2), source=text_arg(l,3);
        auto limits=get_limits(l,5);
        auto t=rewrite::parse(input,limits);
        if(provider=="pattern") t=rewrite::pattern(t,rewrite::rules(source,limits),limits);
        else if(provider=="egraph") t=rewrite::egraph(t,rewrite::rules(source,limits),limits);
        else if(provider=="datalog") t=rewrite::datalog(t,source,limits);
        else if(provider=="script") t=rewrite::script(t,text_arg(l,4),source,limits);
        else throw std::invalid_argument("unknown AST rewrite provider");
        auto output=rewrite::print(t,limits);
        lua_pushlstring(l,output.data(),output.size());
        return 1;
    } catch (const std::exception& e) {lua_pushstring(l,e.what());}
    return lua_error(l);
}
}
void install_rewrite(lua_State* l) {
    lua_pushcfunction(l,run_provider);lua_setfield(l,-2,"rewrite_term");
    lua_pushcfunction(l,available);lua_setfield(l,-2,"rewrite_script_available");
}
}
