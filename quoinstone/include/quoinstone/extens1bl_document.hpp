#pragma once
#include <extens1bl.h>
#include <quoinstone/script_context.hpp>
#include <array>
#include <charconv>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace quoinstone::integrations {
// One registry, one native document API and one interpreter session per chunk.
// The host still controls script opt-in and resource access. This is not a sandbox.
namespace extens1bl_document_detail {
struct Operation { const char* name; const char* target; const char* signature; };
inline constexpr Operation operations[]={
    {"tex.emit","emit","(list<string>)->nil"},
    {"tex.print","emit","(list<string>)->nil"},
    {"tex.sprint","emit","(list<string>)->nil"},
    {"tex.get_count","get_count","(list<string>)->i64"},
    {"tex.set_count","set_count","(list<string>)->nil"},
    {"tex.expand","expand","(list<string>)->string"},
    {"tex.define","define","(list<string>)->nil"},
    {"tex.set_typography","set_typography","(list<string>)->nil"},
    {"tex.define_package","define_package","(list<string>)->nil"},
    {"tex.define_class","define_class","(list<string>)->nil"},
    {"tex.use_package","use_package","(list<string>)->nil"},
    {"tex.use_class","use_class","(list<string>)->nil"},
    {"tex.input","input","(list<string>)->string"}
};
struct Binding { document::ScriptContext* context; const Operation* op; };
inline void invoke(ex1_call* call,void* user,const ex1_tree* args,size_t count) noexcept {
    try {
        auto& b=*static_cast<Binding*>(user);
        if(count!=1||args[0].value.type!=EX1_LIST)throw std::invalid_argument("expected argument list");
        if(args[0].count>4096)throw std::length_error("too many document script arguments");
        document::ScriptContext::Arguments strings;
        for(size_t i=0;i<args[0].count;++i){
            auto v=args[0].items[i].value;
            if(v.type!=EX1_STRING)throw std::invalid_argument("expected scalar string");
            strings.emplace_back(v.as.string.data?v.as.string.data:"",v.as.string.size);
        }
        auto response=b.context->call(b.op->target,strings);
        ex1_tree result{};
        if(std::string_view(b.op->target)=="get_count"){
            result.value.type=EX1_I64;
            auto [end,error]=std::from_chars(response.data(),response.data()+response.size(),result.value.as.i64);
            if(error!=std::errc{}||end!=response.data()+response.size())throw std::runtime_error("invalid count result");
        }else if(std::string_view(b.op->target)=="expand"||std::string_view(b.op->target)=="input"){
            result.value.type=EX1_STRING;
            result.value.as.string={response.data(),response.size()};
        }else result.value.type=EX1_NIL;
        if(ex1_return_tree(call,&result)!=EX1_OK)ex1_fail(call,"document result rejected");
    }catch(const std::exception& e){ex1_fail(call,e.what());}
    catch(...){ex1_fail(call,"unknown document operation error");}
}
inline std::string prelude(ex1_language lang){
    std::string out;
    if(lang==EX1_CCAMR){
        out=R"LUA(
local function quoininvoke(name, ...)
  local values = {}
  for i=1,select("#", ...) do
    local v=select(i, ...)
    local t=type(v)
    if t~="string" and t~="number" and t~="boolean" then error("expected scalar document argument") end
    values[i]=tostring(v)
  end
  return extens1bl(name, values)
end
tex={}
)LUA";
        for(const auto& op:operations){
            std::string name(op.name);
            out+=name+"=function(...) return quoininvoke(\""+name+"\", ...) end\n";
        }
    }else if(lang==EX1_XTL){
        out="namespace eval ::tex {}\npackage provide tex 1.0\n";
        for(const auto& op:operations){
            std::string name(op.name);
            out+="proc ::tex::"+name.substr(4)+" {args} {return [extens1bl "+name+" $args]}\n";
        }
        out+="proc ::tex {op args} {return [extens1bl tex.$op $args]}\n";
    }
    // Ruby uses the identical registry via extens1bl("tex.emit", ["text"]).
    return out;
}
inline std::string evaluate(ex1_language lang,std::string_view code,document::ScriptContext* context){
    if(!ex1_available(lang))throw std::runtime_error("requested Extens1bl language is unavailable");
    std::array<Binding,std::size(operations)> bindings{};
    std::unique_ptr<ex1_registry,decltype(&ex1_registry_free)> registry(ex1_registry_new(),ex1_registry_free);
    if(!registry)throw std::bad_alloc();
    if(context)for(size_t i=0;i<bindings.size();++i){
        bindings[i]={context,&operations[i]};
        ex1_tree_function fn{operations[i].name,operations[i].signature,invoke,&bindings[i]};
        if(ex1_register_tree(registry.get(),&fn)!=EX1_OK)throw std::runtime_error(ex1_registry_error(registry.get()));
    }
    ex1_session* ptr=nullptr;
    auto status=ex1_open(registry.get(),lang,&ptr);
    std::unique_ptr<ex1_session,decltype(&ex1_close)> session(ptr,ex1_close);
    if(status!=EX1_OK)throw std::runtime_error(ex1_status_name(status));
    std::string source=context?prelude(lang):std::string{};
    source.append(code);
    ex1_value value{};
    status=ex1_eval(session.get(),source.data(),source.size(),&value);
    if(status!=EX1_OK)throw std::runtime_error(std::string("Extens1bl: ")+ex1_error(session.get()));
    switch(value.type){
    case EX1_NIL:return {};
    case EX1_STRING:return std::string(value.as.string.data?value.as.string.data:"",value.as.string.size);
    case EX1_I64:return std::to_string(value.as.i64);
    case EX1_BOOL:return value.as.boolean?"true":"false";
    default:throw std::runtime_error("document script must return text, integer, boolean or nil");
    }
}
}
inline std::string evaluate_extens1bl_document(ex1_language language,std::string_view code,document::ScriptContext& tex){
    return extens1bl_document_detail::evaluate(language,code,&tex);
}
inline std::string evaluate_extens1bl_transform(ex1_language language,std::string_view code){
    return extens1bl_document_detail::evaluate(language,code,nullptr);
}
}
