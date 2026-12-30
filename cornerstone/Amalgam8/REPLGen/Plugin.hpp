#pragma once
#include "../Native.hpp"
#include <sstream>
namespace am8::replgen_plugin {
inline std::string qualified(const Syntax& x) {
    auto s=atom(x);std::string_view rest=s;
    if(x.quoted)fail(x,"expected a C++ qualified identifier");
    while(true){
        auto colon=rest.find("::");auto part=rest.substr(0,colon);
        if(!is_identifier(part))fail(x,"expected a C++ qualified identifier");
        if(colon==rest.npos)break;
        rest.remove_prefix(colon+2);
    }
    return s;
}
inline std::string cpp_string(std::string_view x){
    // Use fixed-width octal escape for every non-printing byte.
    std::string out="\"";
    for(unsigned char c:x){
        if(c=='"'||c=='\\'){out+='\\';out+=char(c);}
        else if(c<32||c>=127){out+='\\';out+=char('0'+(c>>6));out+=char('0'+((c>>3)&7));out+=char('0'+(c&7));}
        else out+=char(c);
    }
    return out+'"';
}
inline std::vector<Syntax> lower(const Syntax& form){
    auto name=identifier(form.items.at(1));auto header=quoted_text(form.items.at(2));
    if(header.empty()||header.front()=='/'||header.find("..")!=header.npos||
        header.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_/.-")!=header.npos)
        fail(form,"invalid REPL adapter include");
    auto factory=qualified(form.items.at(3));
    auto prompt=quoted_text(form.items.at(4)),cont=quoted_text(form.items.at(5));
    if(prompt.size()>128||cont.size()>128)fail(form,"REPL prompt too long");
    std::string config;
    if(form.items.size()>=7)config=", "+qualified(form.items[6]);
    std::string prefix="@";
    if(form.items.size()==8){
        prefix=quoted_text(form.items[7]);
        if(prefix.empty()||prefix.size()>8||!std::all_of(prefix.begin(),prefix.end(),[](unsigned char c){
            return c>=33&&c<=126&&!letter(static_cast<char>(c))&&!digit(static_cast<char>(c));
        }))fail(form.items[7],"invalid directive prefix (expected 1..8 ASCII punctuation bytes)");
    }
    auto prefix_init=prefix=="@"?std::string{}:"  settings.directive_prefix="+cpp_string(prefix)+";\n";
    auto raw="#include <replgen/replgen.hpp>\n#include <"+header+">\n"
        "namespace "+name+" { inline int run(int argc, char** argv) {\n"
        "  replgen::Settings settings; settings.prompt="+cpp_string(prompt)+"; settings.continuation="+cpp_string(cont)+";\n"+prefix_init+
        "  return replgen::run(argc, argv, "+factory+", settings, "+cpp_string(name)+config+");\n} }\n";
    Syntax key;key.is_atom=true;key.text="cpp";key.span=form.span;
    Syntax body;body.is_atom=true;body.quoted=true;body.text=std::move(raw);body.span=form.span;
    Syntax decl;decl.span=form.span;decl.items={std::move(key),std::move(body)};
    return {std::move(decl)};
}
inline void register_plugin(NativeRegistry& registry){
    registry.add(NativeForm{.name="replgen",.min_arity=5,.max_arity=7,.validate=[](const Syntax& s){(void)lower(s);},.lower=lower,
        .capabilities={"cpp-consumer","terminal","optional-history"}});
}
}
