#include <archcompute/compute.hpp>
#include <Algorithms/Synthesis/Synthesis.hpp>
#include <algorithm>
#include <iterator>
#include <limits>
#include <queue>
#include <set>
#include <stdexcept>
namespace archcompute {
namespace {
namespace p=Firestone::proof;
namespace s=henpeck::algorithms::synthesis;
p::Term num(std::uint64_t u){return p::Term::number(p::Integer(std::to_string(u)));}
s::Query request(std::span<const std::uint64_t> scores){
    if(scores.empty()||scores.size()>32)throw std::invalid_argument("invalid synthesis score catalogue");
    s::Nonterminal nt{"Score",p::Type::integer(),{}};
    std::set<std::uint64_t> unique(scores.begin(),scores.end());
    // Each score is a grammar terminal; the exact candidate must be <= every
    // recorded alternative. Henpeck searches, then LibProof replays the claim.
    auto r=p::Term::free("score",p::Type::integer());auto goal=p::Term::truth(true);
    for(auto score:unique){
        if(score>(std::uint64_t{1}<<60))throw std::invalid_argument("score limit");
        auto n=num(score);nt.productions.push_back(s::Production::leaf(n));
        goal=p::conjunction(std::move(goal),p::binary(p::Op::Le,r,n));
    }
    return {{"Score",{std::move(nt)}},{},r,{{},std::move(goal)}};
}
}
SynthChoice synthesize_minimum(std::span<const std::uint64_t> scores){
    auto q=request(scores);s::SearchLimits limits;limits.depth=1;limits.terms=64;limits.verifications=64;limits.attempts=256;limits.sample_assignments=1;
    auto r=s::cegis(p::Theory{},q,limits,p::finite_tactic());
    if(!r.candidate||!r.proof||!s::verify(p::Theory{},q,*r.candidate,*r.proof))throw std::runtime_error("Henpeck failed to synthesize a checked placement score: "+r.diagnostic);
    for(auto score:scores)if(*r.candidate==num(score))return {score,p::serialize(*r.proof)};
    throw std::runtime_error("Henpeck returned an out-of-grammar score");
}
bool verify_minimum(std::span<const std::uint64_t> scores,const SynthChoice& choice){
    try{if(choice.proof.size()>1u<<20)return false;return s::verify(p::Theory{},request(scores),num(choice.minimum),p::deserialize(choice.proof));}
    catch(...){return false;}
}

namespace {
struct TileCost {
    double latency, per_word;
    bool profiled;

    double estimate(std::size_t words) const {
        const auto ns=latency+per_word*static_cast<double>(words);
        return profiled?std::max(1.0,ns):ns;
    }

    double estimate_node(std::size_t words,std::size_t cap) const {
        const auto remainder=words%cap;
        return static_cast<double>(words/cap)*estimate(cap)+(remainder?estimate(remainder):0.0);
    }
};

TileCost compute_cost(const Engine& engine,const Resource& resource,const Node& node,const Options& options){
    if(options.use_profiles){
        // Use the v1 profile identity so either planner can consume existing snapshots.
        auto key=resource.id+"|"+resource.domain+"|"+std::to_string(resource.kind)+"|"+
                 std::to_string(resource.access)+"|"+type_name(node.type)+"|"+op_name(node.op);
        auto profile=engine.profiles().find(key);
        if(profile!=engine.profiles().end()&&profile->second.words&&profile->second.elapsed_ns)
            return {0.0,static_cast<double>(profile->second.elapsed_ns)/static_cast<double>(profile->second.words),true};
    }
    return {resource.latency_ns,resource.ns_per_word,false};
}

// Prefix sums over a node's tile ranges, and separately over each domain's
// ranges. A transfer estimate needs only logarithmic lookups, even when a
// large candidate tile consumes data from many small predecessor tiles.
struct TransferAmounts {
    std::size_t words{};
    double send_ns{};
};
struct TransferPrefix {
    struct Range {
        std::size_t begin,end;
        double rate;
        TransferAmounts before;
    };
    std::vector<Range> ranges;
    TransferAmounts total;

    void add(std::size_t begin,std::size_t count,double rate){
        ranges.push_back({begin,begin+count,rate,total});
        total.words+=count;
        total.send_ns+=rate*static_cast<double>(count);
    }

    TransferAmounts prefix(std::size_t end) const {
        auto it=std::upper_bound(ranges.begin(),ranges.end(),end,
                                 [](auto offset,const auto& range){return offset<range.begin;});
        if(it==ranges.begin())return {};
        const auto& range=*std::prev(it);
        const auto words=std::min(end,range.end)-range.begin;
        return {range.before.words+words,range.before.send_ns+range.rate*static_cast<double>(words)};
    }

    TransferAmounts slice(std::size_t begin,std::size_t count) const {
        const auto first=prefix(begin),last=prefix(begin+count);
        return {last.words-first.words,last.send_ns-first.send_ns};
    }
};

struct OutputLocation {
    TransferPrefix all;
    std::map<std::size_t,TransferPrefix> domains;

    void add(std::size_t domain,std::size_t offset,std::size_t count,double send_rate){
        all.add(offset,count,send_rate);
        domains[domain].add(offset,count,send_rate);
    }

    double transfer(std::size_t domain,std::size_t offset,std::size_t count,double receive_rate) const {
        // Inputs and merged reductions are on the host.
        if(all.ranges.empty())return receive_rate*static_cast<double>(count);
        auto remote=all.slice(offset,count);
        if(auto local=domains.find(domain);local!=domains.end()){
            const auto amounts=local->second.slice(offset,count);
            remote.words-=amounts.words;
            remote.send_ns=std::max(0.0,remote.send_ns-amounts.send_ns);
        }
        if(!remote.words)return 0.0;
        return remote.send_ns+receive_rate*static_cast<double>(remote.words);
    }
};

struct EligibleResource {
    const Resource* resource;
    std::size_t domain,cap;
    TileCost cost;
};
struct ScheduleNode {
    std::vector<std::size_t> inputs,users;
    std::vector<EligibleResource> eligible;
    std::vector<Tile> tiles;
    OutputLocation output;
    std::size_t pending{};
    double rank{},finish{};
};
struct ProjectedTile {
    const EligibleResource* eligible;
    std::size_t count;
    double duration,finish,score;
    std::uint64_t quantized_score() const {
        constexpr auto cap=std::uint64_t{1}<<60;
        return static_cast<std::uint64_t>(std::min(score*1024.0,static_cast<double>(cap)));
    }
};
}

Plan plan_critical_path(const Engine& engine,const Program& program,const Options& options){
    program.validate();
    if(!options.tile_words||options.tile_words>(1u<<24)||!options.max_live_bytes||
       options.max_live_bytes>(std::size_t{1}<<30))
        throw std::invalid_argument("invalid execution limits");
    if(options.synth_selection&&options.choose)
        throw std::invalid_argument("script policy conflicts with verified minimum selection");
    auto remaining_bytes=options.max_live_bytes;
    for(const auto& node:program.nodes){
        if(node.count>remaining_bytes/sizeof(Word))
            throw std::invalid_argument("graph exceeds host buffer budget");
        remaining_bytes-=node.count*sizeof(Word);
    }

    std::map<std::string,std::size_t> domains;
    std::vector<std::size_t> resource_domains;
    for(std::size_t i=0;i<engine.resource_count();++i)
        resource_domains.push_back(domains.try_emplace(engine.resource(i).domain,domains.size()).first->second);
    std::vector<double> queue_end(options.parallel?domains.size():1);

    std::vector<ScheduleNode> graph(program.nodes.size());
    for(std::size_t i=0;i<graph.size();++i){
        const auto& node=program.nodes[i];
        if(node.op==AC_INPUT)continue;
        auto& current=graph[i];
        current.inputs.push_back(node.left);
        if(node.op!=AC_SUM&&node.right!=node.left)current.inputs.push_back(node.right);
        for(auto input:current.inputs){
            if(program.nodes[input].op==AC_INPUT)continue;
            graph[input].users.push_back(i);
            ++current.pending;
        }
        auto shortest=std::numeric_limits<double>::infinity();
        const auto words=program.nodes[node.left].count;
        for(std::size_t j=0;j<engine.resource_count();++j){
            const auto& resource=engine.resource(j);
            if((!options.only_resource.empty()&&resource.id!=options.only_resource)||
               !supports(resource,node.type,node.op))continue;
            const auto cap=std::min(options.tile_words,capacity(resource,node.op));
            if(!cap)continue;
            const auto cost=compute_cost(engine,resource,node,options);
            current.eligible.push_back({&resource,resource_domains[j],cap,cost});
            shortest=std::min(shortest,cost.estimate_node(words,cap));
        }
        if(current.eligible.empty())throw std::invalid_argument("no eligible compute resource");
        current.rank=shortest;
    }

    // Bottom-level rank: stand-alone node time plus its longest successor path.
    // A ready node with a longer remaining path reserves queues first.
    for(std::size_t i=graph.size();i-- > 0;){
        double tail=0;
        for(auto user:graph[i].users)tail=std::max(tail,graph[user].rank);
        graph[i].rank+=tail;
    }
    auto lower_priority=[&](std::size_t left,std::size_t right){
        if(graph[left].rank!=graph[right].rank)return graph[left].rank<graph[right].rank;
        return left>right;
    };
    std::priority_queue<std::size_t,std::vector<std::size_t>,decltype(lower_priority)> ready(lower_priority);
    for(std::size_t i=0;i<graph.size();++i)
        if(program.nodes[i].op!=AC_INPUT&&!graph[i].pending)ready.push(i);

    const auto queue=[&](std::size_t domain)->double&{return queue_end[options.parallel?domain:0];};
    std::size_t tile_count=0;
    std::vector<ProjectedTile> candidates;
    candidates.reserve(engine.resource_count());
    while(!ready.empty()){
        const auto i=ready.top();
        ready.pop();
        const auto& node=program.nodes[i];
        auto& current=graph[i];
        double inputs_ready=0;
        for(auto input:current.inputs)inputs_ready=std::max(inputs_ready,graph[input].finish);
        const auto total=program.nodes[node.left].count;
        for(std::size_t offset=0;offset<total;){
            if(tile_count>=65536||(options.integer_proofs&&tile_count>=2048)||
               (options.synth_selection&&tile_count>=256))
                throw std::invalid_argument("excessive plan size");
            auto first_queue=std::numeric_limits<double>::infinity();
            for(const auto& eligible:current.eligible)first_queue=std::min(first_queue,queue(eligible.domain));
            const auto earliest=std::max(inputs_ready,first_queue);

            // Compare finish times relative to the earliest feasible start.
            // Normalize by covered words when providers have different caps.
            candidates.clear();
            for(const auto& eligible:current.eligible){
                const auto count=std::min(total-offset,eligible.cap);
                auto duration=eligible.cost.estimate(count);
                for(auto input:current.inputs)
                    duration+=graph[input].output.transfer(eligible.domain,offset,count,
                                                           eligible.resource->transfer_ns_per_word);
                const auto start=std::max(inputs_ready,queue(eligible.domain));
                const auto score=(start-earliest+duration)/static_cast<double>(count);
                candidates.push_back({&eligible,count,duration,start+duration,score});
            }

            const auto by_id=[](const auto& a,const auto& b){return a.eligible->resource->id<b.eligible->resource->id;};
            const ProjectedTile* selected=nullptr;
            Tile tile;
            if(options.choose){
                std::vector<PlacementCandidate> offered;
                for(const auto& candidate:candidates)
                    offered.push_back({candidate.eligible->resource->id,candidate.count,candidate.quantized_score()});
                const auto choice=options.choose(i,offset,node.type,node.op,offered);
                if(choice>=candidates.size())throw std::invalid_argument("placement policy selected ineligible candidate");
                selected=&candidates[choice];
            }else if(options.synth_selection){
                std::vector<std::uint64_t> scores;
                for(const auto& candidate:candidates){
                    const auto score=candidate.quantized_score();
                    scores.push_back(score);
                    tile.candidate_scores.emplace_back(candidate.eligible->resource->id,score);
                }
                auto choice=synthesize_minimum(scores);
                for(const auto& candidate:candidates)
                    if(candidate.quantized_score()==choice.minimum&&(!selected||by_id(candidate,*selected)))selected=&candidate;
                if(!selected)throw std::logic_error("synthesis selected absent score");
                tile.selection_proof=std::move(choice.proof);
            }else{
                selected=&*std::min_element(candidates.begin(),candidates.end(),[&](const auto& a,const auto& b){
                    if(a.score!=b.score)return a.score<b.score;
                    return by_id(a,b);
                });
            }

            const auto& eligible=*selected->eligible;
            tile.node=i;
            tile.offset=offset;
            tile.count=selected->count;
            tile.resource=eligible.resource->id;
            tile.estimated_ns=selected->duration;
            if(options.integer_proofs)
                tile.proof=certify_tile(offset,tile.count,total,capacity(*eligible.resource,node.op));
            queue(eligible.domain)=selected->finish;
            current.finish=std::max(current.finish,selected->finish);
            if(node.op!=AC_SUM)
                current.output.add(eligible.domain,offset,tile.count,eligible.resource->transfer_ns_per_word);
            offset+=tile.count;
            ++tile_count;
            current.tiles.push_back(std::move(tile));
        }
        for(auto user:current.users)
            if(--graph[user].pending==0)ready.push(user);
    }

    Plan plan;
    plan.tiles.reserve(tile_count);
    // The projected dispatch order only guides placement. v1 consumes tiles
    // in the program's order, with increasing offsets within each node.
    for(auto& node:graph)
        for(auto& tile:node.tiles)plan.tiles.push_back(std::move(tile));
    engine.verify(program,plan,options);
    return plan;
}
}
