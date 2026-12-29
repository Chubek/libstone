// Independent test of the actual Tria capture shape and the actual CCAMR
// script runtime. This models Shiba30's documented postorder AST projection,
// which is separately exercised by the optional shiba-front CLI gate.
#include <tria.h>
#include <ccamr/ccamr.hpp>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <stdexcept>
static std::string read(const char* path){ std::ifstream f(path);if(!f)throw std::runtime_error(path);return {std::istreambuf_iterator<char>(f),{}}; }
static std::string lua_quote(std::string_view s){
    std::string q="\"";
    for(char c:s){
        if(c=='\n')q+="\\n";else if(c=='\r')q+="\\r";else if(c=='\t')q+="\\t";
        else {if(c=='"'||c=='\\')q+='\\';q+=c;}
    }
    return q+"\"";
}
struct Capture {std::string name,text;std::vector<std::size_t> children;};
static std::size_t visit(const tr_tree& tree,std::size_t index,std::string_view input,std::vector<Capture>& captures){
    const auto& n=tree.nodes[index];
    std::vector<std::size_t> children;
    for(std::size_t i=index+1;i<n.next;i=tree.nodes[i].next)children.push_back(visit(tree,i,input,captures));
    auto id=captures.size();
    captures.push_back({n.name,children.empty()?std::string(input.substr(n.begin,n.end-n.begin)):"",std::move(children)});
    return id;
}
static std::string model(const std::vector<Capture>& captures,const std::string& script){
    std::string harness="local tree={";
    for(const auto& node:captures){
        harness+="{kind="+lua_quote(node.name)+",text="+lua_quote(node.text)+",children={";
        for(auto id:node.children)harness+=std::to_string(id)+",";
        harness+="}},";
    }
    harness+="}\nlocal emitted=''\nlshiba30={count=function() return #tree end,node=function(i) return tree[i+1] end,write=function(s) emitted=s end}\n";
    ccamr::State state;
    auto result=ccamr::run(state,harness+script+"\nreturn emitted");
    const auto* text=result.as_string();
    if(!text)throw std::runtime_error("CCAMR model returned no bytes");
    return *text;
}
int main(int argc,char** argv){
    try{
        if(argc!=3)throw std::runtime_error("usage: model_test GRAMMAR MODEL");
        auto source=read(argv[1]),script=read(argv[2]);
        tr_error error{};
        std::unique_ptr<tr_grammar,decltype(&tr_free)> grammar(tr_compile(source.c_str(),&error),tr_free);
        if(!grammar)throw std::runtime_error(error.message);
        const std::string input="And(Eq(Add(Lit(-12),Mul(Lit(2),Lit(7))),Lit(2)),NaturalEq(S(N(4)),N(5)))";
        tr_tree tree{};
        if(!tr_parse(grammar.get(),"hp_program",input.c_str(),&tree,&error))throw std::runtime_error(error.message);
        std::vector<Capture> captures;
        visit(tree,0,input,captures);
        tr_drop(&tree);
        auto valid=model(captures,script);
        if(valid.find("\"status\":\"checked\"")==std::string::npos||valid.find("\"spelling\":\"Int\"")==std::string::npos||
           valid.find("\"spelling\":\"Nat\"")==std::string::npos||valid.find("\"spelling\":\"Bool\"")==std::string::npos)
            throw std::runtime_error("missing checked types: "+valid);
        bool mutated=false;
        for(auto& c:captures)if(c.name=="hp_int"){c.text="-0";mutated=true;break;}
        if(!mutated||model(captures,script).find("\"status\":\"invalid\"")==std::string::npos)
            throw std::runtime_error("lexeme mutation accepted");
        std::cout<<"Tria captures + actual CCAMR semantic model passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
