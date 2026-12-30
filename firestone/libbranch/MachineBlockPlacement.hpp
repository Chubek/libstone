#pragma once
#include "BlockFrequencyAnalysis.hpp"
namespace libstone::firestone::libbranch {
struct PlacementResult {
    std::vector<BlockID> order;
    std::map<BlockID,EdgeID> fallthrough; // candidate edge; backend must encode it
};
class MachineBlockPlacement {
public:
    // Greedy frequency-weighted traces, with deterministic tie breaking.
    // Order is semantic-neutral; the backend may invert a conditional branch
    // or omit an unconditional jump if the selected edge can fall through.
    PlacementResult run(CFG& cfg,const BlockFrequencies& f) const {
        f.validate(cfg);PlacementResult r;
        std::set<BlockID> pending;
        for(const auto& [id,b]:cfg.blocks) pending.insert(id);
        auto current=cfg.entry;
        while(!pending.empty()) {
            r.order.push_back(current);pending.erase(current);
            if(pending.empty()) break;
            std::optional<EdgeID> best;
            for(unsigned s=0;s<cfg.at(current).term.degree();++s) {
                EdgeID e{current,s};
                if(!pending.count(cfg.target(e))||f.edges.at(e)==0) continue;
                if(!best||f.edges.at(e)>f.edges.at(*best)) best=e;
            }
            if(best) {r.fallthrough[current]=*best;current=cfg.target(*best);}
            else {
                current=*pending.begin();
                for(auto id:pending) if(f.at(id)>f.at(current)) current=id;
            }
        }
        cfg.layout=r.order;cfg.validate();return r;
    }
};
} // namespace
