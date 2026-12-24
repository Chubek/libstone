#include "internal.hpp"
#include <set>
namespace machina {
Project Project::load(const std::filesystem::path& manifest){
    detail::Reader r(read_file(manifest));auto base=manifest.parent_path();
    std::string machine,grammar,lower;Policy policy;std::set<std::string> seen;
    r.need("project");r.need("{");
    while(!r.eat("}")){
        auto k=r.ident();detail::ensure(seen.insert(k).second,"duplicate manifest key "+k);r.need("=");
        if(k=="machine")machine=r.literal();else if(k=="grammar")grammar=r.literal();else if(k=="lowering")lower=r.literal();
        else if(k=="baseline_after")policy.baseline_after=r.num();else if(k=="optimize_after")policy.optimize_after=r.num();else if(k=="quantum")policy.quantum=r.num();
        else r.error("unknown manifest key "+k);
        r.need(";");
    }
    detail::ensure(r.end()&&!machine.empty()&&!grammar.empty()&&!lower.empty(),"invalid project manifest");
    detail::ensure(policy.quantum&&policy.baseline_after<=policy.optimize_after,"invalid tiering policy");
    Project p{Machine::parse(read_file(base/machine)),Grammar::parse(read_file(base/grammar)),Lowering::parse(read_file(base/lower)),policy};
    p.lowering.validate(p.machine,p.grammar);return p;
}
Program Project::compile(const std::string& src)const{return lowering.compile(machine,grammar.parse_source(src));}
}
