#pragma once
#include "BranchProbabilityAnalysis.hpp"
#include <functional>
namespace libstone::firestone::libbranch {
struct BlockFrequencies {
    Word fingerprint{};
    std::map<BlockID,long double> blocks;
    std::map<EdgeID,long double> edges;
    long double at(BlockID id) const { return blocks.at(id); }
    void validate(const CFG& cfg) const {
        cfg.validate();
        if(fingerprint!=cfg.fingerprint()||blocks.size()!=cfg.blocks.size()||edges.size()!=cfg.edges().size())
            throw std::invalid_argument("stale block frequencies");
        for(const auto& [id,b]:cfg.blocks) { auto n=at(id);if(std::isnan(n)||n<0) throw std::invalid_argument("bad frequency"); }
        for(auto e:cfg.edges()) {auto n=edges.at(e);if(std::isnan(n)||n<0) throw std::invalid_argument("bad edge frequency");}
    }
};
// Expected visits per invocation of entry. Closed reachable recurrent SCCs
// have infinite expected visits; unreachable blocks have zero visits.
class BlockFrequencyAnalysis {
    std::size_t max_transient_;
public:
    explicit BlockFrequencyAnalysis(std::size_t max_transient=1024):max_transient_(max_transient) {}
    BlockFrequencies run(const CFG& cfg,const BranchProbabilities& p) const {
        p.validate(cfg);
        std::map<BlockID,std::vector<BlockID>> adj,rev;
        for(const auto& [id,b]:cfg.blocks) {adj[id];rev[id];}
        for(auto e:cfg.edges()) if(p.at(e)>0) {adj[e.source].push_back(cfg.target(e));rev[cfg.target(e)].push_back(e.source);}
        // Iterative Kosaraju on reachable positive-probability edges.
        std::set<BlockID> seen{cfg.entry};
        std::vector<BlockID> finish;
        std::vector<std::pair<BlockID,std::size_t>> todo{{cfg.entry,0}};
        while(!todo.empty()) {
            auto id=todo.back().first;
            auto& idx=todo.back().second;
            if(idx==adj[id].size()) {finish.push_back(id);todo.pop_back();continue;}
            auto n=adj[id][idx++];
            if(seen.insert(n).second) todo.push_back({n,0});
        }
        std::map<BlockID,std::size_t> component;
        std::vector<std::vector<BlockID>> members;
        for(auto it=finish.rbegin();it!=finish.rend();++it) {
            if(component.count(*it)) continue;
            auto c=members.size();members.emplace_back();
            std::vector<BlockID> stack{*it};component[*it]=c;
            while(!stack.empty()) {
                auto id=stack.back();stack.pop_back();members[c].push_back(id);
                for(auto n:rev[id]) if(seen.count(n)&&!component.count(n)) {component[n]=c;stack.push_back(n);}
            }
        }
        std::set<BlockID> recurrent;
        for(std::size_t c=0;c<members.size();++c) {
            bool closed=true;
            for(auto id:members[c]) {
                if(adj[id].empty()) closed=false; // return absorbs outside CFG
                for(auto n:adj[id]) if(component.at(n)!=c) closed=false;
            }
            if(closed) recurrent.insert(members[c].begin(),members[c].end());
        }
        BlockFrequencies out{cfg.fingerprint(),{},{}};
        std::map<BlockID,std::size_t> ix;
        for(const auto& [id,b]:cfg.blocks) {
            out.blocks[id]=recurrent.count(id)?std::numeric_limits<long double>::infinity():0;
            if(seen.count(id)&&!recurrent.count(id)) ix[id]=ix.size();
        }
        const auto n=ix.size();
        if(n>max_transient_) throw std::length_error("frequency dense solver transient-block limit exceeded");
        // Solve (I-P^T) x = entry by partial-pivoted elimination.
        std::vector<std::vector<long double>> a(n,std::vector<long double>(n+1));
        for(std::size_t j=0;j<n;++j) a[j][j]=1;
        if(ix.count(cfg.entry)) a[ix.at(cfg.entry)][n]=1;
        for(auto e:cfg.edges()) {
            auto t=cfg.target(e);
            if(ix.count(e.source)&&ix.count(t)) a[ix.at(t)][ix.at(e.source)]-=p.at(e);
        }
        for(std::size_t k=0;k<n;++k) {
            auto pivot=k;
            for(auto i=k+1;i<n;++i) if(std::abs(a[i][k])>std::abs(a[pivot][k])) pivot=i;
            if(a[pivot][k]==0) throw std::runtime_error("singular frequency system");
            std::swap(a[k],a[pivot]);
            for(auto i=k+1;i<n;++i) {
                auto f=a[i][k]/a[k][k];a[i][k]=0;
                for(auto j=k+1;j<=n;++j) a[i][j]-=f*a[k][j];
            }
        }
        std::vector<long double> x(n);
        for(auto i=n;i-- >0;) {
            auto v=a[i][n];
            for(auto j=i+1;j<n;++j) v-=a[i][j]*x[j];
            v/=a[i][i];
            if(!std::isfinite(v)||v < -1e-9L) throw std::runtime_error("unstable frequency solution");
            x[i]=std::max(0.0L,v);
        }
        for(const auto& [id,j]:ix) out.blocks[id]=x[j];
        // Verify flow conservation on finite reachable nodes.
        std::map<BlockID,long double> incoming;
        if(ix.count(cfg.entry)) incoming[cfg.entry]=1;
        for(auto e:cfg.edges()) {
            auto prob=p.at(e);
            out.edges[e]=prob==0?0:out.at(e.source)*prob;
            if(ix.count(cfg.target(e))) incoming[cfg.target(e)]+=out.edges[e];
        }
        for(const auto& [id,j]:ix) if(!std::isfinite(incoming[id]) || std::abs(incoming[id]-x[j])>1e-8L*std::max(1.0L,x[j]))
            throw std::runtime_error("frequency solution residual too large");
        out.validate(cfg);return out;
    }
};
} // namespace
