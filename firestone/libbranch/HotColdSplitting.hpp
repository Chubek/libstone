#pragma once
#include "BlockFrequencyAnalysis.hpp"
namespace libstone::firestone::libbranch {
enum class CodeSection { Hot, Cold };
struct SplitResult {
    std::vector<BlockID> hot,cold;
    std::map<BlockID,CodeSection> sections;
    std::vector<EdgeID> cross_section_edges;
};
class HotColdSplitting {
public:
    // Units: expected visits per function invocation, not relative to the
    // entry block's visit count (entry may itself be a loop header).
    SplitResult run(CFG& cfg,const BlockFrequencies& f,long double threshold=0.01L) const {
        f.validate(cfg);
        if(!std::isfinite(threshold)||threshold<0) throw std::invalid_argument("invalid cold threshold");
        SplitResult r;
        auto order=cfg.layout;
        if(order.empty()) {
            order.push_back(cfg.entry);
            for(const auto& [id,b]:cfg.blocks) if(id!=cfg.entry) order.push_back(id);
        }
        for(auto id:order) {
            bool cold=id!=cfg.entry&&(f.at(id)==0||f.at(id)<threshold);
            r.sections[id]=cold?CodeSection::Cold:CodeSection::Hot;
            (cold?r.cold:r.hot).push_back(id);
        }
        for(auto e:cfg.edges()) if(r.sections.at(e.source)!=r.sections.at(cfg.target(e))) r.cross_section_edges.push_back(e);
        cfg.layout=r.hot;cfg.layout.insert(cfg.layout.end(),r.cold.begin(),r.cold.end());
        cfg.validate();return r;
    }
};
} // namespace
