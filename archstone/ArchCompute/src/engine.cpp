#include <archcompute/compute.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <limits>
#include <set>
#include <stdexcept>
namespace archcompute {
namespace {
[[noreturn]] void fail(const char* s){throw std::invalid_argument(s);}
std::string key(const Resource& r,Type t,Op o){
    return r.id+"|"+r.domain+"|"+std::to_string(r.kind)+"|"+std::to_string(r.access)+"|"+type_name(t)+"|"+op_name(o);
}
void options(const Options& o,const Program& p,bool live_memory){
    if(o.tile_words==0||o.tile_words>(1u<<24)||o.max_live_bytes==0||o.max_live_bytes>(std::size_t{1}<<30))fail("invalid execution limits");
    if(o.synth_selection&&o.choose)fail("script policy conflicts with verified minimum selection");
    if(live_memory)return;
    // Preserve the aggregate value-storage check for the original API.
    std::size_t bytes=0;
    for(auto& n:p.nodes){if(n.count>(o.max_live_bytes-bytes)/sizeof(Word))fail("graph exceeds host buffer budget");bytes+=n.count*sizeof(Word);}
}
std::vector<std::size_t> value_last_uses(const Program& program){
    std::vector<std::size_t> last_uses(program.nodes.size());
    for(std::size_t i=0;i<program.nodes.size();++i){
        const auto& node=program.nodes[i];
        last_uses[i]=i;
        if(node.op==AC_INPUT)continue;
        last_uses[node.left]=i;
        if(node.op!=AC_SUM)last_uses[node.right]=i;
    }
    for(auto output:program.outputs)last_uses[output]=program.nodes.size();
    return last_uses;
}
template<class Release>
void retire_values(const Program& program,std::span<const std::size_t> last_uses,
                   std::size_t i,Release release){
    const auto& node=program.nodes[i];
    if(last_uses[i]==i)release(i);
    if(node.op==AC_INPUT)return;
    if(last_uses[node.left]==i)release(node.left);
    if(node.op!=AC_SUM&&node.right!=node.left&&last_uses[node.right]==i)release(node.right);
}
HostMemoryUsageV2 host_memory_usage(const Program& program,const Plan& plan,
                                   std::span<const std::size_t> last_uses,std::size_t budget){
    HostMemoryUsageV2 usage;
    std::size_t value_bytes=0, pos=0;
    for(std::size_t i=0;i<program.nodes.size();++i){
        const auto& node=program.nodes[i];
        if(node.count>(budget-value_bytes)/sizeof(Word))fail("live values exceed host buffer budget");
        value_bytes+=node.count*sizeof(Word);
        const auto begin=pos;
        while(pos<plan.tiles.size()&&plan.tiles[pos].node==i)++pos;
        const auto staging_bytes=node.op==AC_SUM?(pos-begin)*sizeof(Word):0;
        if(staging_bytes>budget-value_bytes)fail("reduction staging exceeds host buffer budget");
        usage.peak_value_bytes=std::max(usage.peak_value_bytes,value_bytes);
        usage.peak_staging_bytes=std::max(usage.peak_staging_bytes,staging_bytes);
        usage.peak_total_bytes=std::max(usage.peak_total_bytes,value_bytes+staging_bytes);
        retire_values(program,last_uses,i,[&](std::size_t index){
            value_bytes-=program.nodes[index].count*sizeof(Word);
        });
    }
    return usage;
}
const Provider& find(const std::vector<Provider>& pp,std::string_view id){
    auto it=std::find_if(pp.begin(),pp.end(),[&](auto& p){return p.resource.id==id;});
    if(it==pp.end())fail("unknown provider in plan");
    return *it;
}
std::size_t workload(const Program& p,std::size_t n){return p.nodes[p.nodes[n].left].count;}
double cost(const Resource& r,Type t,Op op,std::size_t n,const Options& o,const std::map<std::string,Profile>& stats){
    if(o.use_profiles){
        auto it=stats.find(key(r,t,op));
        if(it!=stats.end()&&it->second.words&&it->second.elapsed_ns)
            return std::max(1.0,static_cast<double>(it->second.elapsed_ns)/static_cast<double>(it->second.words)*static_cast<double>(n));
    }
    return r.latency_ns+(r.ns_per_word+r.transfer_ns_per_word)*static_cast<double>(n);
}
constexpr std::size_t max_tiles=65536;
}
void Engine::add(Provider p){std::vector<Provider> v;v.push_back(std::move(p));add_many(std::move(v));}
void Engine::add_many(std::vector<Provider> incoming){
    if(incoming.size()>32-providers_.size())fail("provider limit");
    std::set<std::string> ids;for(auto& p:providers_)ids.insert(p.resource.id);
    for(auto& p:incoming){validate_resource(p.resource);if(!p.execute||!ids.insert(p.resource.id).second)fail("invalid or duplicate provider");}
    providers_.reserve(providers_.size()+incoming.size());
    for(auto& p:incoming)providers_.push_back(std::move(p));
}
std::vector<Resource> Engine::resources() const {
    std::vector<Resource> r;for(auto& p:providers_)r.push_back(p.resource);return r;
}
Plan Engine::plan(const Program& p,const Options& o) const{
    return plan_impl(p,o,false);
}
Plan Engine::plan_memory_v2(const Program& p,const Options& o) const{
    return plan_impl(p,o,true);
}
Plan Engine::plan_impl(const Program& p,const Options& o,bool live_memory) const{
    p.validate();options(o,p,live_memory);Plan plan;
    for(std::size_t node=0;node<p.nodes.size();++node){
        auto& n=p.nodes[node];if(n.op==AC_INPUT)continue;
        const auto total=workload(p,node);
        std::map<std::string,double> domain_load;
        for(std::size_t off=0;off<total;){
            const Resource* best=nullptr;double score=0,estimate=0;std::size_t count=0;
            struct Candidate{const Resource* resource;double ns;std::size_t count;std::uint64_t score;};
            std::vector<Candidate> candidates;
            // Each candidate is capped by its operation-specific working memory.
            // Compare predicted finish per unit of useful work, penalizing queued
            // work in the same execution domain (CPU aliases do not double count).
            for(auto& provider:providers_){
                auto& r=provider.resource;
                if((!o.only_resource.empty()&&r.id!=o.only_resource)||!supports(r,n.type,n.op))continue;
                const auto k=std::min({total-off,o.tile_words,capacity(r,n.op)});if(!k)continue;
                const auto ns=cost(r,n.type,n.op,k,o,profiles_);
                const auto load=o.parallel?domain_load[r.domain]:0;
                const auto s=(load+ns)/static_cast<double>(k);
                if(o.synth_selection||o.choose)candidates.push_back({&r,ns,k,static_cast<std::uint64_t>(std::min(s*1024.0,static_cast<double>(std::uint64_t{1}<<60))) });
                if(!best||s<score||(s==score&&r.id<best->id)){best=&r;score=s;estimate=ns;count=k;}
            }
            if(!best)fail("no eligible compute resource");
            if(plan.tiles.size()>=max_tiles)fail("plan tile limit");
            Tile t{node,off,count,best->id,estimate,{},{},{}};
            if(o.choose){
                std::vector<PlacementCandidate> offered;
                for(auto& c:candidates)offered.push_back({c.resource->id,c.count,c.score});
                auto choice=o.choose(node,off,n.type,n.op,offered);
                if(choice>=candidates.size())fail("placement policy selected ineligible candidate");
                auto& c=candidates[choice];best=c.resource;count=c.count;estimate=c.ns;
                t.resource=best->id;t.count=count;t.estimated_ns=estimate;
            }
            if(o.synth_selection){
                if(plan.tiles.size()>=256)fail("synthesis tile limit");
                std::vector<std::uint64_t> scores;
                for(auto& c:candidates){scores.push_back(c.score);t.candidate_scores.emplace_back(c.resource->id,c.score);}
                auto choice=synthesize_minimum(scores);
                const Candidate* selected=nullptr;
                for(auto& c:candidates)if(c.score==choice.minimum&&(!selected||c.resource->id<selected->resource->id))selected=&c;
                if(!selected)fail("synthesis selected absent score");
                best=selected->resource;count=selected->count;estimate=selected->ns;
                t.resource=best->id;t.count=count;t.estimated_ns=estimate;t.selection_proof=std::move(choice.proof);
            }
            if(o.integer_proofs){
                if(plan.tiles.size()>=2048)fail("proof tile limit");
                t.proof=certify_tile(off,count,total,capacity(*best,n.op));
            }
            plan.tiles.push_back(std::move(t));domain_load[best->domain]+=estimate;off+=count;
        }
    }
    std::vector<std::size_t> last_uses;
    verify_impl(p,plan,o,live_memory?&last_uses:nullptr);
    return plan;
}
void Engine::verify(const Program& p,const Plan& plan,const Options& o) const{
    verify_impl(p,plan,o,nullptr);
}
HostMemoryUsageV2 Engine::verify_memory_v2(const Program& p,const Plan& plan,const Options& o) const{
    std::vector<std::size_t> last_uses;
    return verify_impl(p,plan,o,&last_uses);
}
HostMemoryUsageV2 Engine::verify_impl(const Program& p,const Plan& plan,const Options& o,
                                     std::vector<std::size_t>* last_uses) const{
    p.validate();options(o,p,last_uses!=nullptr);
    if(plan.tiles.size()>max_tiles||(o.integer_proofs&&plan.tiles.size()>2048)||(o.synth_selection&&plan.tiles.size()>256))fail("excessive plan size");
    std::size_t i=0;
    for(std::size_t node=0;node<p.nodes.size();++node){
        auto& n=p.nodes[node];if(n.op==AC_INPUT)continue;
        auto total=workload(p,node);std::size_t offset=0;
        while(i<plan.tiles.size()&&plan.tiles[i].node==node){
            auto& t=plan.tiles[i++];auto& r=find(providers_,t.resource).resource;
            if(t.offset!=offset||!t.count||t.count>total-offset||t.count>o.tile_words||t.count>capacity(r,n.op)||
               !supports(r,n.type,n.op)||(!o.only_resource.empty()&&r.id!=o.only_resource)||!std::isfinite(t.estimated_ns)||t.estimated_ns<0)
                fail("invalid tile coverage or provider capability");
            if((o.integer_proofs||!t.proof.empty())&&(t.proof.empty()||t.proof.size()>1u<<20||
                  !verify_tile(offset,t.count,total,capacity(r,n.op),t.proof)))fail("invalid tile proof");
            if(o.synth_selection||!t.selection_proof.empty()||!t.candidate_scores.empty()){
                if(t.selection_proof.empty()||t.selection_proof.size()>1u<<20||t.candidate_scores.size()>32)fail("invalid selection evidence");
                std::set<std::string> candidates;
                std::vector<std::uint64_t> scores;std::uint64_t selected=0;bool found=false;
                for(auto& [id,score]:t.candidate_scores){
                    auto& candidate=find(providers_,id).resource;
                    if(!candidates.insert(id).second||!supports(candidate,n.type,n.op)||!capacity(candidate,n.op)||
                        (!o.only_resource.empty()&&id!=o.only_resource))fail("ineligible synthesis candidate");
                    scores.push_back(score);if(id==t.resource){selected=score;found=true;}
                }
                for(auto& provider:providers_){auto& candidate=provider.resource;
                    if(supports(candidate,n.type,n.op)&&capacity(candidate,n.op)&&
                        (o.only_resource.empty()||candidate.id==o.only_resource)&&!candidates.count(candidate.id))fail("missing synthesis candidate");}
                if(!found||!verify_minimum(scores,{selected,t.selection_proof}))fail("invalid selection proof");
                for(auto& [id,score]:t.candidate_scores)if(score==selected&&id<t.resource)fail("noncanonical synthesis tie break");
            }
            offset+=t.count;
        }
        if(offset!=total)fail("incomplete tile coverage");
    }
    if(i!=plan.tiles.size())fail("extraneous or misordered tiles");
    if(!last_uses)return {};
    *last_uses=value_last_uses(p);
    return host_memory_usage(p,plan,*last_uses,o.max_live_bytes);
}
Result Engine::run(const Program& p,const Plan& plan,const Bindings& bindings,const Options& o){
    return run_impl(p,plan,bindings,o,false);
}
Result Engine::run_memory_v2(const Program& p,const Plan& plan,const Bindings& bindings,const Options& o){
    return run_impl(p,plan,bindings,o,true);
}
Result Engine::run_impl(const Program& p,const Plan& plan,const Bindings& bindings,const Options& o,
                        bool live_memory){
    std::vector<std::size_t> last_uses;
    verify_impl(p,plan,o,live_memory?&last_uses:nullptr);
    std::size_t inputs=0;
    for(auto& n:p.nodes)if(n.op==AC_INPUT){++inputs;auto it=bindings.find(n.name);if(it==bindings.end()||it->second.size()!=n.count)fail("missing or wrong-size input");}
    if(inputs!=bindings.size())fail("unexpected input");
    std::vector<Words> values(p.nodes.size());
    Words all_partials(live_memory?0:plan.tiles.size());
    Result result;result.samples.resize(plan.tiles.size());
    auto release=[&](std::size_t index){Words{}.swap(values[index]);};
    std::size_t pos=0;
    for(std::size_t i=0;i<p.nodes.size();++i){
        auto& n=p.nodes[i];
        if(n.op==AC_INPUT){
            values[i]=bindings.at(n.name);
            if(live_memory)retire_values(p,last_uses,i,release);
            continue;
        }
        values[i].resize(n.count);const auto begin=pos;
        std::map<std::string,std::vector<std::size_t>> groups;
        while(pos<plan.tiles.size()&&plan.tiles[pos].node==i){
            auto& t=plan.tiles[pos];auto& r=find(providers_,t.resource).resource;
            groups[o.parallel?r.domain:"serial"].push_back(pos++);
        }
        Words node_partials;
        std::span<Word> partials;
        if(n.op==AC_SUM){
            if(live_memory){
                node_partials.resize(pos-begin);
                partials=node_partials;
            }else{
                partials=std::span<Word>(all_partials).subspan(begin,pos-begin);
            }
        }
        auto work=[&](const std::vector<std::size_t>& indices){
            for(auto j:indices){
                auto& tile=plan.tiles[j];auto& provider=find(providers_,tile.resource);
                auto a=std::span<const Word>(values[n.left]).subspan(tile.offset,tile.count);
                auto b=n.op==AC_SUM?std::span<const Word>{}:std::span<const Word>(values[n.right]).subspan(tile.offset,tile.count);
                auto out=n.op==AC_SUM?partials.subspan(j-begin,1):std::span<Word>(values[i]).subspan(tile.offset,tile.count);
                const auto start=std::chrono::steady_clock::now();
                provider.execute(n.type,n.op,a,b,out);
                auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
                result.samples[j]={i,tile.offset,tile.count,tile.resource,static_cast<std::uint64_t>(std::max<std::int64_t>(1,elapsed))};
            }
        };
        if(groups.size()==1)work(groups.begin()->second);
        else{
            std::vector<std::future<void>> tasks;
            for(auto& [domain,indices]:groups){
                (void)domain;tasks.push_back(std::async(std::launch::async,work,std::cref(indices)));
            }
            for(auto& task:tasks)task.get();
        }
        if(n.op==AC_SUM){Word sum=0;for(auto partial:partials)sum+=partial;values[i][0]=sum;}
        if(live_memory)retire_values(p,last_uses,i,release);
    }
    // Never update learned profiles on an incomplete invocation.
    for(const auto& s:result.samples){
        auto& n=p.nodes[s.node];auto& r=find(providers_,s.resource).resource;
        auto& v=profiles_[key(r,n.type,n.op)];
        constexpr std::uint64_t cap=std::uint64_t{1}<<60;
        if(v.words>cap-s.count||v.elapsed_ns>cap-std::min(cap,s.elapsed_ns)||v.calls>=cap)v={v.words/2,v.elapsed_ns/2,v.calls/2};
        v.words+=s.count;v.elapsed_ns+=std::min(cap,s.elapsed_ns);++v.calls;
    }
    for(auto output:p.outputs){auto& n=p.nodes[output];result.outputs.emplace(n.name,Value{n.type,std::move(values[output])});}
    return result;
}
}
