#include "internal.hpp"
#include <tria.h>
#include <cstring>
namespace ex1 {
namespace {
constexpr char grammar[] =
    "signature = ws '(' ws (type (',' ws type)*)? ')' ws '->' ws type;"
    "type = ws (list | map | scalar) ws;"
    "list = 'list' ws '<' type '>';"
    "map = 'map' ws '<' type '>';"
    "scalar = 'nil' | 'bool' | 'i64' | 'f64' | 'string';"
    "ws = [ \t\r\n]*;";
struct Parsed {
    std::unique_ptr<tr_grammar,decltype(&tr_free)> g{nullptr,&tr_free};
    tr_tree tree{};
    std::string_view input;
    Parsed(const char* s,const char* start){
        if(!s)fail(EX1_INVALID,"null signature");
        size_t n=0,depth=0;
        for(;n<=2048&&s[n];++n){
            if(s[n]=='<'&&++depth>16)fail(EX1_LIMIT,"schema depth exceeded");
            if(s[n]=='>'&&depth)--depth;
        }
        if(n>2048)fail(EX1_LIMIT,"signature length exceeded");
        input={s,n};
        tr_error err{};
        g.reset(tr_compile(grammar,&err));
        if(!g)fail(EX1_NATIVE,"invalid internal signature grammar");
        if(!tr_parse(g.get(),start,s,&tree,&err))
            fail(EX1_INVALID,"signature at "+std::to_string(err.line)+":"+std::to_string(err.column)+": "+err.message);
    }
    ~Parsed(){tr_drop(&tree);}
    Parsed(const Parsed&)=delete;
};
bool named(const tr_node& n,const char* name){return std::strcmp(n.name,name)==0;}
Schema read_type(const Parsed& p,size_t index){
    const auto& root=p.tree.nodes[index];
    for(size_t i=index+1;i<root.next;i=p.tree.nodes[i].next){
        const auto& n=p.tree.nodes[i];
        if(named(n,"scalar")){
            auto s=p.input.substr(n.begin,n.end-n.begin);
            if(s=="nil")return {EX1_NIL,{}};
            if(s=="bool")return {EX1_BOOL,{}};
            if(s=="i64")return {EX1_I64,{}};
            if(s=="f64")return {EX1_F64,{}};
            if(s=="string")return {EX1_STRING,{}};
        }else if(named(n,"list")||named(n,"map")){
            for(size_t j=i+1;j<n.next;j=p.tree.nodes[j].next){
                if(!named(p.tree.nodes[j],"type"))continue;
                Schema child=read_type(p,j);
                // Lua tables cannot hold nil without losing the element.
                if(child.type==EX1_NIL)fail(EX1_TYPE,"nil is not a container element type");
                return {named(n,"list")?EX1_LIST:EX1_MAP,std::make_shared<Schema>(std::move(child))};
            }
        }
    }
    fail(EX1_NATIVE,"missing signature capture");
}
}
std::string schema_name(const Schema& s){
    switch(s.type){
    case EX1_NIL:return "nil";case EX1_BOOL:return "bool";case EX1_I64:return "i64";
    case EX1_F64:return "f64";case EX1_STRING:return "string";
    case EX1_LIST:return "list<"+schema_name(*s.item)+">";
    case EX1_MAP:return "map<"+schema_name(*s.item)+">";
    }fail(EX1_TYPE,"invalid schema");
}
std::string signature_name(const std::vector<Schema>& params,const Schema& result){
    std::string s="(";
    for(const auto& p:params){if(s.size()>1)s+=",";s+=schema_name(p);}
    return s+")->"+schema_name(result);
}
Signature parse_signature(const char* s){
    Parsed p(s,"signature");
    Signature sig;
    for(size_t i=1;i<p.tree.count;i=p.tree.nodes[i].next)
        if(named(p.tree.nodes[i],"type"))sig.params.push_back(read_type(p,i));
    if(sig.params.empty())fail(EX1_INVALID,"signature has no result");
    sig.result=std::move(sig.params.back());sig.params.pop_back();
    if(sig.params.size()>max_args)fail(EX1_LIMIT,"signature arity exceeded");
    sig.canonical=signature_name(sig.params,sig.result);return sig;
}
Schema parse_schema(const char* s){Parsed p(s,"type");return read_type(p,0);}
}
