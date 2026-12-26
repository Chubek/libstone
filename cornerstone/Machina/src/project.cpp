#include "internal.hpp"
#include <set>
namespace machina {
namespace {
template<class Spec> Spec load_spec(const std::filesystem::path& path){
    auto text=read_file(path);
    try {
        return Spec::parse(text);
    }catch(const Diagnostic& error){
        throw Diagnostic(path.string()+": "+error.what());
    }
}
}
Project Project::load(const std::filesystem::path& manifest) try {
    detail::Reader r(read_file(manifest));
    const auto base=manifest.parent_path();
    std::string machine,grammar,lower;
    Policy policy;
    std::set<std::string> seen;
    auto path_value=[&](const std::string& key){
        auto value=r.literal();
        if(value.empty()||value.find('\0')!=std::string::npos)r.error("invalid path for "+key);
        return value;
    };
    r.need("project");r.need("{");
    while(!r.eat("}")){
        const auto key=r.ident();
        if(!seen.insert(key).second)r.error("duplicate manifest key "+key);
        r.need("=");
        if(key=="machine")machine=path_value(key);
        else if(key=="grammar")grammar=path_value(key);
        else if(key=="lowering")lower=path_value(key);
        else if(key=="baseline_after")policy.baseline_after=r.num();
        else if(key=="optimize_after")policy.optimize_after=r.num();
        else if(key=="quantum")policy.quantum=r.num();
        else r.error("unknown manifest key "+key);
        r.need(";");
    }
    if(!r.end())r.error("unexpected text after project manifest");
    for(auto key:{"machine","grammar","lowering"})
        if(!seen.count(key))r.error(std::string("missing manifest key ")+key);
    if(!policy.quantum)r.error("quantum must be positive");
    if(policy.baseline_after>policy.optimize_after)r.error("baseline_after must not exceed optimize_after");
    const auto lowering_path=base/lower;
    Project p{load_spec<Machine>(base/machine),load_spec<Grammar>(base/grammar),load_spec<Lowering>(lowering_path),policy};
    try {
        p.lowering.validate(p.machine,p.grammar);
    }catch(const Diagnostic& error){
        throw Diagnostic(lowering_path.string()+": "+error.what());
    }
    return p;
}catch(const Diagnostic& error){
    throw Diagnostic(manifest.string()+": "+error.what());
}
Program Project::compile(const std::string& src)const{return lowering.compile(machine,grammar.parse_source(src));}
}
