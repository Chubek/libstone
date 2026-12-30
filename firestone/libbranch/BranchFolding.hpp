#pragma once
#include "BranchIR.hpp"
namespace libstone::firestone::libbranch {
struct FoldingResult { std::size_t folded_branches{},threaded_edges{},removed_blocks{}; };
class BranchFolding {
    static BlockID through(const CFG& cfg,BlockID original) {
        std::set<BlockID> seen;
        auto id=original;
        while(true) {
            if(!seen.insert(id).second) return original; // keep cyclic empty chains intact
            const auto& b=cfg.at(id);
            if(!b.instructions.empty()||b.term.kind!=TermKind::Jump) return id;
            id=b.term.targets[0];
        }
    }
public:
    FoldingResult run(CFG& cfg,bool remove_unreachable=true) const {
        cfg.validate();FoldingResult result;
        bool changed;
        do {
            changed=false;
            for(auto& [id,b]:cfg.blocks) {
                auto& t=b.term;
                if(t.kind==TermKind::Branch && (t.value.is_constant()||t.targets[0]==t.targets[1])) {
                    auto target=t.targets[t.value.is_constant()&&!t.value.value?1:0];
                    t=Terminator::jump(target);++result.folded_branches;changed=true;
                }
                for(unsigned i=0;i<t.degree();++i) {
                    auto target=through(cfg,t.targets[i]);
                    if(target!=t.targets[i]) {t.targets[i]=target;++result.threaded_edges;changed=true;}
                }
            }
        }while(changed);
        if(remove_unreachable) {
            auto before=cfg.blocks.size();cfg.erase_unreachable();result.removed_blocks=before-cfg.blocks.size();
        }
        cfg.validate();return result;
    }
};
} // namespace
