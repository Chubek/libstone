#include <archlld/pipeline.hpp>
#include <set>
namespace archlld {
void Pipeline::filter(std::string name){archbfo::require(!name.empty()&&filters_.size()<64,"filter chain limit");filters_.push_back(std::move(name));}
void Pipeline::policy(std::string name){archbfo::require(!name.empty()&&policies_.size()<64,"policy chain limit");policies_.push_back(std::move(name));}
void Pipeline::transform(ObjectTransform fn){archbfo::require(bool(fn)&&transforms_.size()<64,"transform chain limit");transforms_.push_back(std::move(fn));}
static void validate(const std::vector<Input>& in){
    archbfo::require(!in.empty()&&in.size()<=16384,"transform input count limit");std::set<std::string> names;U size=0;
    for(auto& x:in){archbfo::require(!x.name.empty()&&names.insert(x.name).second,"duplicate or empty transformed input");size=archbfo::add(size,x.bytes.size());}
    archbfo::require(size<=archbfo::Limits{}.file,"transform byte limit");
}
LinkResult Pipeline::run(const archbfo::Registry& reg,std::vector<Input> inputs,LinkOptions opts)const{
    validate(inputs);ext::Limits limits;limits.bytes=64u<<20;
    for(auto& name:filters_){
        std::vector<Input> next;
        for(auto& item:inputs){auto result=registry_.filter(name,{item.name,item.bytes},limits);if(result)next.push_back({std::move(result->name),std::move(result->bytes)});}
        validate(next);inputs=std::move(next);
    }
    auto r=link(reg,inputs,opts);
    for(auto& transform:transforms_){
        auto facts=analysis_facts(r,opts);
        auto replacement=transform({inputs,r,facts});
        validate(replacement);
        r=link(reg,replacement,opts);inputs=std::move(replacement);
    }
    ext::ScriptPolicy proposals;
    for(auto& name:policies_){auto next=registry_.evaluate(name,analysis_facts(r,opts));proposals.insert(proposals.end(),next.begin(),next.end());ext::validate(proposals);}
    if(!proposals.empty())r=apply_policy(reg,inputs,opts,proposals);
    return r;
}
LinkOptions profile_order(const LinkResult& result,LinkOptions opts,const std::map<std::string,U,std::less<>>& counts){
    std::set<std::string> available;
    for(auto& section:result.sections)available.insert(section.name);
    std::vector<std::pair<std::string,U>> ordered;
    for(auto& [name,count]:counts){archbfo::require(available.contains(name),"profile names unknown section");ordered.emplace_back(name,count);}
    std::sort(ordered.begin(),ordered.end(),[](auto& a,auto& b){return a.second!=b.second?a.second>b.second:a.first<b.first;});
    opts.section_order.clear();for(auto& x:ordered)opts.section_order.push_back(x.first);return opts;
}
}
