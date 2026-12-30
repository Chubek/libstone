#pragma once
#include "BranchIR.hpp"
namespace libstone::firestone::libbranch {
struct CounterDescriptor { EdgeID edge; BlockID original_target; BlockID trampoline; };
struct InstrumentedCFG {
    CFG cfg;
    Word original_fingerprint{};
    std::vector<CounterDescriptor> counters;
    std::vector<Word> make_counters() const { return std::vector<Word>(counters.size()); }
    Profile collect(const std::vector<Word>& values) const {
        if(values.size()!=counters.size()) throw std::invalid_argument("counter vector size mismatch");
        Profile p{original_fingerprint,{}};
        for(std::size_t i=0;i<values.size();++i)
            if(!p.counts.emplace(counters[i].edge,values[i]).second) throw std::invalid_argument("duplicate instrumentation edge");
        return p;
    }
};
class ProfileInstrumentation {
public:
    InstrumentedCFG run(const CFG& original) const {
        original.validate();
        for(const auto& [id,b]:original.blocks) for(const auto& i:b.instructions)
            if(i.op==Op::Counter) throw std::invalid_argument("CFG already contains counters");
        InstrumentedCFG r{original,original.fingerprint(),{}};
        for(auto e:original.edges()) {
            auto target=original.target(e);
            auto fresh=r.cfg.fresh_block();
            auto index=r.counters.size();
            r.counters.push_back({e,target,fresh});
            r.cfg.blocks.emplace(fresh,Block{{Instruction::count(index)},Terminator::jump(target),false});
            r.cfg.at(e.source).term.targets[e.slot]=fresh;
            if(!r.cfg.layout.empty()) r.cfg.layout.push_back(fresh);
        }
        r.cfg.validate();return r;
    }
    // Thread-local vector recommended. Merge only after all writers stop.
    static void hit(std::vector<Word>& counters,std::size_t i) {
        auto& c=counters.at(i); c=checked_add(c,1);
    }
    static void merge(std::vector<Word>& into,const std::vector<Word>& from) {
        if(into.size()!=from.size()) throw std::invalid_argument("counter vector size mismatch");
        auto copy=into;
        for(std::size_t i=0;i<copy.size();++i) copy[i]=checked_add(copy[i],from[i]);
        into.swap(copy);
    }
};
} // namespace
