#include <archlld/policy.hpp>
#include <charconv>
#include <set>
#include <tuple>
namespace archlld {
static U integer(std::string_view s){
    U n=0;int b=10;if(s.starts_with("0x")||s.starts_with("0X")){s.remove_prefix(2);b=16;}
    auto [p,e]=std::from_chars(s.data(),s.data()+s.size(),n,b);
    archbfo::require(e==std::errc{}&&p==s.data()+s.size(),"invalid policy integer");return n;
}
ext::Facts analysis_facts(const LinkResult& r,const LinkOptions& o){
    ext::Facts f{{"entry",o.entry},{"base",std::to_string(o.base)},{"image.size",std::to_string(r.image.size())},{"input.count",std::to_string(r.inputs.size())}};
    for(size_t i=0;i<r.inputs.size();++i)f["input."+std::to_string(i)]=r.inputs[i];
    for(size_t i=0;i<r.sections.size();++i){auto& x=r.sections[i];auto k="section."+std::to_string(i)+".";f[k+"name"]=x.name;f[k+"input"]=x.input;f[k+"size"]=std::to_string(x.size);f[k+"address"]=std::to_string(x.address);}
    for(auto& x:r.symbols)f["symbol."+x.name]=std::to_string(x.address);
    return f;
}
LinkResult apply_policy(const archbfo::Registry& reg,const std::vector<Input>& in,LinkOptions o,const ext::ScriptPolicy& p){
    ext::validate(p);std::vector<std::pair<U,std::string>> order;std::set<std::string> discard,required,mentioned;
    for(auto& a:p)switch(a.action){
        case ext::Action::entry:o.entry=a.target;break;
        case ext::Action::keep:o.retain_sections.push_back(a.target);mentioned.insert(a.target);break;
        case ext::Action::order:order.emplace_back(integer(a.value),a.target);mentioned.insert(a.target);break;
        case ext::Action::align:o.section_alignment[a.target]=integer(a.value);mentioned.insert(a.target);break;
        case ext::Action::discard:discard.insert(a.target);mentioned.insert(a.target);o.gc_sections=true;break;
        case ext::Action::require:required.insert(a.target);break;
        case ext::Action::define:throw std::runtime_error("arbitrary symbol definition not supported by this ABI profile");
    }
    std::sort(order.begin(),order.end());for(auto& [rank,name]:order){(void)rank;o.section_order.push_back(name);}
    auto r=link(reg,in,o);
    std::set<std::string> kept,dropped;
    for(auto& x:r.sections)kept.insert(x.name);
    for(auto& x:r.discarded_sections)dropped.insert(x.name);
    for(auto& name:mentioned)archbfo::require(kept.contains(name)||dropped.contains(name),"unknown section policy target");
    for(auto& name:discard)archbfo::require(!kept.contains(name)&&dropped.contains(name),"discard cannot be justified by conservative reachability");
    for(auto& name:required)archbfo::require(std::any_of(r.symbols.begin(),r.symbols.end(),[&](auto& x){return x.name==name;}),"required symbol absent");
    return r;
}
LinkResult script_link(const archbfo::Registry& reg,const std::vector<Input>& in,LinkOptions o,std::string_view lang,std::string_view source){
    auto before=link(reg,in,o);auto p=lang=="llx"?rewrite_policy(before,source):ext::run_script(lang,source,analysis_facts(before,o));return apply_policy(reg,in,std::move(o),p);
}
LinkResult unix_link(const archbfo::Registry& reg,const std::vector<Input>& in,LinkOptions o,const ext::LdScript& ld){
    if(ld.entry)o.entry=*ld.entry;
    std::vector<Input> ordered=in;
    if(!ld.inputs.empty()){
        ordered.clear();std::set<std::string> used;
        for(auto& name:ld.inputs){
            auto p=std::find_if(in.begin(),in.end(),[&](auto& x){return x.name==name;});
            archbfo::require(p!=in.end()&&used.insert(name).second,"LD INPUT requires an explicitly supplied unique input");ordered.push_back(*p);
        }
        for(auto& x:in)if(!used.contains(x.name))ordered.push_back(x);
    }
    if(ld.sections.empty())return link(reg,ordered,o);
    auto baseline=link(reg,ordered,o);ext::ScriptPolicy proposals;std::set<std::string> seen;
    std::map<std::string,std::size_t> totals;
    for(auto& p:baseline.sections)++totals[p.name];
    U rank=0;
    for(auto& section:ld.sections)for(auto& pattern:section.patterns){
        std::map<std::string,std::size_t> matches;
        for(auto& p:baseline.sections)
            if(ext::glob(pattern.file,p.input)&&ext::glob(pattern.section,p.name))++matches[p.name];
        for(auto& p:baseline.sections){
            if(!matches.contains(p.name)||seen.contains(p.name))continue;
            archbfo::require(matches.at(p.name)==totals.at(p.name),
                             "LD selector distinguishes same-name input sections unsupported by policy");
            seen.insert(p.name);
            if(section.name=="/DISCARD/")proposals.push_back({ext::Action::discard,p.name,{}});
            else{
                proposals.push_back({ext::Action::order,p.name,std::to_string(rank++)});
                if(pattern.keep)proposals.push_back({ext::Action::keep,p.name,{}});
            }
        }
    }
    auto r=apply_policy(reg,ordered,o,proposals);
    // Explicit addresses are post-layout constraints, not silently ignored.
    for(auto& section:ld.sections)if(section.address){
        std::optional<U> first;
        for(auto& pattern:section.patterns)for(auto& p:r.sections)if(ext::glob(pattern.file,p.input)&&ext::glob(pattern.section,p.name))
            first=first?std::min(*first,p.address):p.address;
        archbfo::require(first&&*first==*section.address,"LD explicit placement constraint unsatisfied");
    }
    return r;
}
Speculation speculate(const archbfo::Registry& reg,const std::vector<Input>& in,const std::vector<LinkOptions>& alternatives){
    archbfo::require(!alternatives.empty()&&alternatives.size()<=64,"speculation count limit");
    Speculation out{};std::optional<std::tuple<U,U,size_t>> cost;
    for(size_t i=0;i<alternatives.size();++i)try{
        auto r=link(reg,in,alternatives[i]);U mapped=0;for(auto& s:r.segments)mapped=archbfo::add(mapped,s.memory_size);
        auto rank=std::make_tuple(U(r.image.size()),mapped,i);
        out.diagnostics.push_back("candidate "+std::to_string(i)+": "+std::to_string(r.image.size())+" bytes");
        if(!cost||rank<*cost){cost=rank;out.selected=i;out.result=std::move(r);}
    }catch(const std::exception& e){out.diagnostics.push_back("candidate "+std::to_string(i)+": "+e.what());}
    archbfo::require(cost.has_value(),"no feasible speculative candidates");return out;
}
}
