#include <kernir/model.hpp>
#include <algorithm>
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
