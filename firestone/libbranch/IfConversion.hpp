#pragma once
#include "BranchProbabilityAnalysis.hpp"
#include "BranchCostModel.hpp"
#include <iterator>
namespace libstone::firestone::libbranch {
struct IfConversionResult { std::size_t converted{}, rejected_shape{}, rejected_safety{}, rejected_cost{}; };
class IfConversion {
    // Must-defined variable sets at block exits. Entry always has a synthetic
    // predecessor consisting solely of the declared initial parameters.
    static std::map<BlockID,std::set<std::string>> defined_at_exit(const CFG& cfg) {
        auto reachable=cfg.reachable();auto preds=cfg.predecessors();
        std::set<std::string> universe=cfg.parameters;
        for(const auto& [id,b]:cfg.blocks) for(const auto& i:b.instructions)
            if(!i.dest.empty()) universe.insert(i.dest);
        std::map<BlockID,std::set<std::string>> out;
        for(auto id:reachable) out[id]=universe;
        bool change;
        do {
            change=false;
            for(auto id:reachable) {
                auto in=id==cfg.entry?cfg.parameters:universe;
                for(auto e:preds.at(id)) if(reachable.count(e.source)) {
                    std::set<std::string> next;
                    std::set_intersection(in.begin(),in.end(),out.at(e.source).begin(),out.at(e.source).end(),
                                          std::inserter(next,next.end()));
                    in.swap(next);
                }
                for(const auto& i:cfg.at(id).instructions) if(!i.dest.empty()) in.insert(i.dest);
                if(in!=out.at(id)) {out[id]=std::move(in);change=true;}
            }
        }while(change);
        return out;
    }
    static bool speculatable(const Instruction& i,const std::set<std::string>& defs) {
        if(i.op==Op::Counter||i.op==Op::Select) return false;
        for(unsigned j=0;j<i.arity();++j)
            if(!i.args[j].is_constant()&&!defs.count(i.args[j].name)) return false;
        return true;
    }
public:
    IfConversionResult run(CFG& cfg,const BranchProbabilities& probabilities,
                           const BranchCostModel& model=BranchCostModel{},
                           bool force=false) const {
        probabilities.validate(cfg);
        IfConversionResult result;
        auto defs=defined_at_exit(cfg);auto preds=cfg.predecessors();
        std::set<std::string> names=cfg.parameters;
        for(const auto& [id,b]:cfg.blocks) {
            if(!b.term.value.is_constant()) names.insert(b.term.value.name);
            for(const auto& i:b.instructions) {
                if(!i.dest.empty()) names.insert(i.dest);
                for(unsigned j=0;j<i.arity();++j) if(!i.args[j].is_constant()) names.insert(i.args[j].name);
            }
        }
        std::size_t serial=0;
        auto fresh=[&](){std::string n;do {n="$libbranch."+std::to_string(serial++);}while(!names.insert(n).second);return n;};
        // Only disjoint single-instruction diamonds; snapshot candidates before editing.
        struct Candidate {BlockID head,t,f,join;};
        std::vector<Candidate> plan;std::set<BlockID> consumed;
        for(const auto& [id,b]:cfg.blocks) {
            if(b.term.kind!=TermKind::Branch||!defs.count(id)) continue;
            auto t=b.term.targets[0],f=b.term.targets[1];
            if(t==f||t==id||f==id||t==cfg.entry||f==cfg.entry||
               preds.at(t).size()!=1||preds.at(f).size()!=1) {++result.rejected_shape;continue;}
            const auto& a=cfg.at(t);const auto& z=cfg.at(f);
            if(a.term.kind!=TermKind::Jump||z.term.kind!=TermKind::Jump||
               a.term.targets[0]!=z.term.targets[0]||a.instructions.size()!=1||z.instructions.size()!=1) {++result.rejected_shape;continue;}
            auto j=a.term.targets[0];
            if(j==t||j==f||consumed.count(id)||consumed.count(t)||consumed.count(f)) {++result.rejected_shape;continue;}
            const auto& ai=a.instructions[0];const auto& zi=z.instructions[0];
            if(ai.dest!=zi.dest||!speculatable(ai,defs.at(id))||!speculatable(zi,defs.at(id))||
               (!b.term.value.is_constant()&&!defs.at(id).count(b.term.value.name))) {++result.rejected_safety;continue;}
            double ca=model.instruction_cost(ai.op),cz=model.instruction_cost(zi.op);
            if(!force&&!model.compare(probabilities.at({id,0}),ca,cz).prefer_branchless()) {++result.rejected_cost;continue;}
            plan.push_back({id,t,f,j});consumed.insert(id);consumed.insert(t);consumed.insert(f);
        }
        for(const auto& c:plan) {
            auto& head=cfg.at(c.head);
            // New temporaries preserve reads of the old destination, even if an arm updates it.
            auto lower=[&](Instruction i) {
                if(i.op==Op::Copy) return i.args[0];
                auto temp=fresh();i.dest=temp;head.instructions.push_back(std::move(i));return Operand::variable(temp);
            };
            auto a=cfg.at(c.t).instructions[0],z=cfg.at(c.f).instructions[0];
            auto av=lower(a), zv=lower(z);
            head.instructions.push_back(Instruction::select(a.dest,head.term.value,av,zv));
            head.term=Terminator::jump(c.join);
            cfg.blocks.erase(c.t);cfg.blocks.erase(c.f);
            cfg.layout.erase(std::remove_if(cfg.layout.begin(),cfg.layout.end(),[&](BlockID id){return id==c.t||id==c.f;}),cfg.layout.end());
            ++result.converted;
        }
        cfg.validate();return result;
    }
};
} // namespace
