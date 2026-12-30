#include <kernir/model.hpp>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
namespace am8::kernir {
void verify(const Module& m, Limits l) {
    if(m.name.empty() || m.name.size()>256 || m.filename.empty() || m.prepared.size()>l.bytes || m.original.size()>l.bytes ||
       m.nodes.empty() || m.nodes.size()>l.nodes || m.root>=m.nodes.size() ||
       !m.options.is_object() || !m.target.is_object() || !m.evidence.is_object())
        throw Error("invalid KernIR module header");
    if(m.nodes[m.root].kind!="translation-unit") throw Error("invalid KernIR root");
    std::vector<std::size_t> depth(m.nodes.size());
    std::size_t edges=0;
    for(std::size_t i=0;i<m.nodes.size();++i) {
        const auto& n=m.nodes[i];
        if(n.kind.empty() || n.kind.size()>256 || (!n.type.is_null() && !n.type.is_object()) ||
           n.declaration < -1 || (n.declaration>=0 && std::uint64_t(n.declaration)>=m.nodes.size()))
            throw Error("invalid KernIR node metadata at node "+std::to_string(i));
        if(n.origin.begin>n.origin.end || n.origin.end>m.prepared.size())
            throw Error("invalid KernIR source span at node "+std::to_string(i));
        if(n.children.size()>l.edges-edges)throw Error("KernIR edge budget exceeded");
        edges+=n.children.size();
        depth[i]=1;
        for(auto c:n.children) {
            if(c>=i) throw Error("KernIR child must precede parent at node "+std::to_string(i));
            depth[i]=std::max(depth[i],depth[c]+1);
        }
        if(depth[i]>l.depth)throw Error("KernIR depth exceeded at node "+std::to_string(i));
    }
    std::vector<bool> reached(m.nodes.size());
    reached[m.root]=true;
    for(std::size_t i=m.nodes.size();i--;)if(reached[i])for(auto c:m.nodes[i].children)reached[c]=true;
    if(std::find(reached.begin(),reached.end(),false)!=reached.end())throw Error("unreachable KernIR node");
    std::unordered_set<std::string> symbols,names;
    for(const auto& e:m.exports) {
        if(!identifier(e.name)||!identifier(e.symbol)||e.node>=m.nodes.size()||
           !names.insert(e.name).second||!symbols.insert(e.symbol).second||
           e.declaration.empty()||e.result.empty()||
           (m.nodes[e.node].kind!="function"&&m.nodes[e.node].kind!="binding"))
            throw Error("invalid or duplicate KernIR export");
        for(const auto& p:e.parameters)
            if((!p.name.empty()&&!identifier(p.name))||p.declaration.empty())
                throw Error("invalid KernIR parameter");
    }
}
} // namespace am8::kernir

namespace am8::kernir {
namespace {
using Names = std::unordered_map<std::string, std::size_t>;
struct Definition { std::string type; std::size_t block, position; bool parameter; };
void fields(const Json& j, std::initializer_list<const char*> names) {
    if(!j.is_object() || j.size()!=names.size()) throw Error("semantic IR: unexpected fields");
    for(auto name:names) if(!j.contains(name)) throw Error(std::string("semantic IR: missing field ")+name);
}
std::string word(const Json& j, const char* key) {
    if(!j.at(key).is_string()) throw Error(std::string("semantic IR: expected string ")+key);
    auto s=j.at(key).get<std::string>();
    if(s.size()>128 || !identifier(s)) throw Error(std::string("semantic IR: invalid name ")+key);
    return s;
}
void semantic_impl(const Json& j) {
    fields(j,{"format","parameters","blocks"});
    if(j.at("format")!="KernIR-CFG/1") throw Error("semantic IR: unsupported format");
    const auto& ps=j.at("parameters"); const auto& bs=j.at("blocks");
    if(!ps.is_array() || ps.size()>256 || !bs.is_array() || bs.empty() || bs.size()>512)
        throw Error("semantic IR: parameter or block limit");
    Names blocks; std::unordered_map<std::string,Definition> defs;
    auto define=[&](const std::string& id,const std::string& type,std::size_t b,std::size_t p,bool param) {
        if(!defs.emplace(id,Definition{type,b,p,param}).second) throw Error("semantic IR: duplicate value "+id);
    };
    for(const auto& p:ps) {
        fields(p,{"id","type"}); auto id=word(p,"id"), type=word(p,"type");
        if(type!="i32" && type!="ptr32") throw Error("semantic IR: unsupported parameter type");
        define(id,type,0,0,true);
    }
    for(std::size_t b=0;b<bs.size();++b) {
        const auto& block=bs[b]; fields(block,{"id","instructions","terminator"});
        if(!blocks.emplace(word(block,"id"),b).second) throw Error("semantic IR: duplicate block");
        if(!block.at("instructions").is_array()) throw Error("semantic IR: expected instructions");
    }
    std::size_t count=0;
    for(std::size_t b=0;b<bs.size();++b) {
        const auto& ins=bs[b].at("instructions");
        if(ins.size()>4096-count) throw Error("semantic IR: instruction limit");
        count+=ins.size();
        for(std::size_t p=0;p<ins.size();++p) {
            const auto& i=ins[p]; auto op=word(i,"op");
            if(op=="const") { fields(i,{"op","id","value"}); std::uint32_t v; get_unsigned_field(i,v,"value"); define(word(i,"id"),"i32",b,p,false); }
            else if(op=="add" || op=="eq") { fields(i,{"op","id","lhs","rhs"}); define(word(i,"id"),op=="eq"?"i1":"i32",b,p,false); }
            else if(op=="load") { fields(i,{"op","id","address"}); define(word(i,"id"),"i32",b,p,false); }
            else if(op=="store") fields(i,{"op","address","value"});
            else throw Error("semantic IR: unsupported instruction "+op);
        }
    }
    std::vector<std::vector<std::size_t>> succ(bs.size()), pred(bs.size());
    auto edge=[&](std::size_t b,const Json& t,const char* key) {
        auto name=word(t,key); auto it=blocks.find(name);
        if(it==blocks.end()) throw Error("semantic IR: unknown target "+name);
        succ[b].push_back(it->second); pred[it->second].push_back(b);
    };
    for(std::size_t b=0;b<bs.size();++b) {
        const auto& t=bs[b].at("terminator"); auto op=word(t,"op");
        if(op=="br") { fields(t,{"op","target"}); edge(b,t,"target"); }
        else if(op=="cbr") { fields(t,{"op","condition","then","else"}); edge(b,t,"then"); edge(b,t,"else"); }
        else if(op=="ret") fields(t,{"op","value"});
        else throw Error("semantic IR: unsupported terminator "+op);
    }
    std::vector<bool> reached(bs.size()); std::vector<std::size_t> work{0}; reached[0]=true;
    for(std::size_t n=0;n<work.size();++n) for(auto s:succ[work[n]]) if(!reached[s]) { reached[s]=true; work.push_back(s); }
    if(work.size()!=bs.size()) throw Error("semantic IR: unreachable block");
    // Greatest fixed point of predecessor intersection, entry dominated only by itself.
    std::vector<std::vector<bool>> dom(bs.size(),std::vector<bool>(bs.size(),true));
    std::fill(dom[0].begin(),dom[0].end(),false); dom[0][0]=true;
    bool changed=true;
    while(changed) {
        changed=false;
        for(std::size_t b=1;b<bs.size();++b) {
            std::vector<bool> next(bs.size(),true);
            for(auto p:pred[b]) for(std::size_t d=0;d<bs.size();++d) next[d]=next[d] && dom[p][d];
            next[b]=true;
            if(next!=dom[b]) { dom[b]=std::move(next); changed=true; }
        }
    }
    auto use=[&](const Json& i,const char* key,const char* type,std::size_t b,std::size_t pos) {
        auto name=word(i,key); auto it=defs.find(name);
        if(it==defs.end()) throw Error("semantic IR: undefined value "+name);
        const auto& d=it->second;
        if(d.type!=type) throw Error("semantic IR: operand type mismatch for "+name);
        if(!d.parameter && (!dom[b][d.block] || (d.block==b && d.position>=pos)))
            throw Error("semantic IR: value does not dominate use: "+name);
    };
    for(std::size_t b=0;b<bs.size();++b) {
        const auto& ins=bs[b].at("instructions");
        for(std::size_t p=0;p<ins.size();++p) {
            const auto& i=ins[p]; auto op=i.at("op").get<std::string>();
            if(op=="add"||op=="eq") { use(i,"lhs","i32",b,p); use(i,"rhs","i32",b,p); }
            else if(op=="load") use(i,"address","ptr32",b,p);
            else if(op=="store") { use(i,"address","ptr32",b,p); use(i,"value","i32",b,p); }
        }
        const auto& t=bs[b].at("terminator"); auto op=t.at("op").get<std::string>();
        if(op=="cbr") use(t,"condition","i1",b,ins.size());
        else if(op=="ret") use(t,"value","i32",b,ins.size());
    }
}
} // namespace
void verify_semantic(const Json& j) {
    try { semantic_impl(j); }
    catch(const Json::exception& e) { throw Error(std::string("semantic IR: malformed input: ")+e.what()); }
}
} // namespace am8::kernir
