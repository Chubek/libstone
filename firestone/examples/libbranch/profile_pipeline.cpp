#include "LibBranch.hpp"
#include <iostream>
#include <sstream>
using namespace libstone::firestone::libbranch;
int main() {
    auto c=Operand::variable("ok");
    CFG cfg;cfg.parameters={"ok"};
    cfg.blocks[0]={{},Terminator::branch(c,1,2,Hint::LikelyTrue),false};
    cfg.blocks[1]={{},Terminator::ret(Operand::constant(0)),false};
    cfg.blocks[2]={{},Terminator::ret(Operand::constant(1)),true};
    auto instrumented=ProfileInstrumentation{}.run(cfg);
    auto counters=instrumented.make_counters();
    for(int i=0;i<1000;++i)
        ReferenceExecutor::run(instrumented.cfg,{{"ok",i<997}},&counters);
    auto profile=instrumented.collect(counters);
    std::stringstream file;ProfileReader::write(file,profile);
    auto loaded=ProfileReader::read(file,cfg);
    auto probabilities=BranchProbabilityAnalysis{}.run(cfg,&loaded);
    auto frequencies=BlockFrequencyAnalysis{}.run(cfg,probabilities);
    auto placement=MachineBlockPlacement{}.run(cfg,frequencies);
    auto sections=HotColdSplitting{}.run(cfg,frequencies);
    std::cout<<"P(success) = "<<probabilities.at({0,0})<<"\n";
    std::cout<<"Layout:";for(auto id:placement.order)std::cout<<' '<<id;
    std::cout<<"\nCold blocks:";for(auto id:sections.cold)std::cout<<' '<<id;
    std::cout<<"\n";
}
