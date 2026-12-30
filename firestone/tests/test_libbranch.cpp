#include "LibBranch.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
using namespace libstone::firestone::libbranch;
static Operand V(const char* x){return Operand::variable(x);}
static Operand C(Word w){return Operand::constant(w);}
static bool near(long double x,long double y){return std::abs(x-y)<1e-8L;}
template<class Fn> static void rejects(Fn fn) {bool rejected=false;try{fn();}catch(const std::exception&){rejected=true;}assert(rejected);}
static CFG diamond() {
    CFG g;g.entry=0;g.parameters={"c","x"};
    g.blocks[0]={{},Terminator::branch(V("c"),1,2),false};
    g.blocks[1]={{Instruction::binary(Op::Add,"x",V("x"),C(1))},Terminator::jump(3),false};
    g.blocks[2]={{Instruction::binary(Op::Mul,"x",V("x"),C(2))},Terminator::jump(3),false};
    g.blocks[3]={{},Terminator::ret(V("x")),false};
    g.layout={0,1,2,3};g.validate();return g;
}
static void probability_and_frequency() {
    auto g=diamond();
    auto p=BranchProbabilityAnalysis{}.run(g);
    assert(near(p.at({0,0}),0.5));assert(near(p.at({1,0}),1));
    auto f=BlockFrequencyAnalysis{}.run(g,p);
    assert(near(f.at(0),1)&&near(f.at(1),0.5)&&near(f.at(2),0.5)&&near(f.at(3),1));
    g.blocks[2].cold_hint=true;p=BranchProbabilityAnalysis{}.run(g);
    assert(p.edges.at({0,0}).source==PredictionSource::ColdHint&&near(p.at({0,0}),0.95));
    g.at(0).term.hint=Hint::LikelyFalse;p=BranchProbabilityAnalysis{}.run(g);
    assert(near(p.at({0,0}),0.1));
    g.at(0).term.value=C(1);p=BranchProbabilityAnalysis{}.run(g);
    assert(p.at({0,0})==1&&p.at({0,1})==0);
    f=BlockFrequencyAnalysis{}.run(g,p);assert(f.at(2)==0);
    g.at(0).term.value=C(0);rejects([&]{BlockFrequencyAnalysis{}.run(g,p);});
    CFG loop;loop.parameters={"c"};loop.blocks[0]={{},Terminator::branch(V("c"),0,1),false};
    loop.blocks[1]={{},Terminator::ret(),false};
    p=BranchProbabilityAnalysis{}.run(loop);assert(near(p.at({0,0}),0.9));
    f=BlockFrequencyAnalysis{}.run(loop,p);assert(near(f.at(0),10)&&near(f.at(1),1));
    // A reachable closed class does not make upstream visits infinite.
    loop.at(0).term=Terminator::branch(V("c"),1,2);
    loop.at(1).term=Terminator::jump(1);
    loop.blocks[2]={{},Terminator::ret(),false};
    loop.blocks[3]={{},Terminator::jump(3),false};
    p=BranchProbabilityAnalysis{}.run(loop);f=BlockFrequencyAnalysis{}.run(loop,p);
    assert(near(f.at(0),1)&&std::isinf(f.at(1))&&near(f.at(2),.5)&&f.at(3)==0);
    CFG irreducible;irreducible.parameters={"a","b"};
    irreducible.blocks[0]={{},Terminator::branch(V("a"),1,2),false};
    irreducible.blocks[1]={{},Terminator::branch(V("b"),2,3),false};
    irreducible.blocks[2]={{},Terminator::branch(V("b"),1,3),false};
    irreducible.blocks[3]={{},Terminator::ret(),false};
    p=BranchProbabilityAnalysis(ProbabilityOptions{.9,.75,.95,.5}).run(irreducible);
    f=BlockFrequencyAnalysis{}.run(irreducible,p);
    assert(near(f.at(1),2)&&near(f.at(2),2)&&near(f.at(3),1));
    rejects([&]{BlockFrequencyAnalysis{1}.run(irreducible,p);});
}
static void profiling() {
    auto g=diamond();
    auto instrumented=ProfileInstrumentation{}.run(g);
    auto a=instrumented.make_counters(),b=instrumented.make_counters();
    for(unsigned i=0;i<100;++i) {
        auto args=std::map<std::string,Word>{{"c",i<90},{"x",i}};
        auto want=ReferenceExecutor::run(g,args);
        assert(ReferenceExecutor::run(instrumented.cfg,args,i<50?&a:&b)==want);
    }
    ProfileInstrumentation::merge(a,b);
    auto p=instrumented.collect(a);
    p.validate(g);
    assert(p.counts.at({0,0})==90&&p.counts.at({0,1})==10&&p.counts.at({1,0})==90);
    std::stringstream s;ProfileReader::write(s,p);auto r=ProfileReader::read(s,g);
    assert(r.counts==p.counts);
    assert(ProfileReader::merge(p,r).counts.at({0,0})==180);
    auto probs=BranchProbabilityAnalysis{}.run(g,&r);
    assert(probs.edges.at({0,0}).source==PredictionSource::Profile);
    assert(near(probs.at({0,0}),90.5/101));
    auto zero=instrumented.collect(instrumented.make_counters());
    assert(near(BranchProbabilityAnalysis{}.run(g,&zero).at({0,0}),.5));
    r.fingerprint++;rejects([&]{r.validate(g);});
    for(auto invalid:{"LIBBRANCH 1 4 1 0 0 -1","LIBBRANCH 1 4 2 0 1 2 0 1 3","LIBBRANCH 1 4 0 trailing","LIBBRANCH 2 4 0","LIBBRANCH 1 4 1 0 2 1","LIBBRANCH 1 4 1 0 0"}) {
        std::istringstream bad(invalid);rejects([&]{ProfileReader::read(bad);});
    }
    std::istringstream too_long("LIBBRANCH 1 4 2");rejects([&]{ProfileReader::read(too_long,1);});
    auto max=std::numeric_limits<Word>::max();std::vector<Word> x{max},y{1};
    rejects([&]{ProfileInstrumentation::merge(x,y);});assert(x[0]==max);
    rejects([&]{ProfileInstrumentation::hit(x,0);});
    // Distinct true and false edges to an identical target must keep separate counters.
    CFG same;same.parameters={"c"};same.blocks[0]={{},Terminator::branch(V("c"),1,1),false};same.blocks[1]={{},Terminator::ret(),false};
    auto si=ProfileInstrumentation{}.run(same);auto sc=si.make_counters();
    ReferenceExecutor::run(si.cfg,{{"c",0}},&sc);ReferenceExecutor::run(si.cfg,{{"c",1}},&sc);
    auto sp=si.collect(sc);assert(sp.counts.at({0,0})==1&&sp.counts.at({0,1})==1);
}
static void folding_conversion() {
    auto g=diamond(),original=g;
    auto p=BranchProbabilityAnalysis{}.run(g);
    auto conversion=IfConversion{}.run(g,p);
    assert(conversion.converted==1&&g.blocks.size()==2);
    for(Word c=0;c<2;++c) for(Word x:{Word{0},Word{1},Word{7},std::numeric_limits<Word>::max()}) {
        std::map<std::string,Word> input{{"c",c},{"x",x}};
        assert(ReferenceExecutor::run(original,input)==ReferenceExecutor::run(g,input));
    }
    g=original;g.at(2).instructions[0]=Instruction::copy("x",V("undefined"));
    p=BranchProbabilityAnalysis{}.run(g);
    assert(IfConversion{}.run(g,p,BranchCostModel{},true).rejected_safety==1);
    g=original;g.at(0).term.hint=Hint::LikelyTrue;
    p=BranchProbabilityAnalysis{}.run(g);
    assert(IfConversion{}.run(g,p,BranchCostModel(BranchCosts{1,1,10,0,1,3,.25})).rejected_cost==1);
    g=original;g.at(0).term.value=C(0);
    auto folding=BranchFolding{}.run(g);
    assert(folding.folded_branches==1&&folding.removed_blocks==1);
    assert(ReferenceExecutor::run(g,{{"x",9},{"c",0}})==18);
    CFG chain;chain.blocks[0]={{},Terminator::jump(1),false};
    chain.blocks[1]={{},Terminator::jump(2),false};chain.blocks[2]={{},Terminator::ret(C(17)),false};
    assert(BranchFolding{}.run(chain).threaded_edges==1);
    assert(chain.blocks.size()==2&&ReferenceExecutor::run(chain,{})==17);
    CFG cycle;cycle.blocks[0]={{},Terminator::jump(1),false};cycle.blocks[1]={{},Terminator::jump(0),false};
    assert(BranchFolding{}.run(cycle).threaded_edges==0);
    rejects([&]{ReferenceExecutor::run(cycle,{},nullptr,10);});
}
static void cost_layout() {
    BranchCostModel model;
    assert(model.compare(.5,0,0).prefer_branchless());
    assert(!model.compare(.999,0,0).prefer_branchless());
    assert(near(model.compare(.5,0,0,0,.2).branchy,4));
    rejects([&]{model.compare(-1,0,0);});
    auto g=diamond();g.at(0).term.hint=Hint::LikelyFalse;
    auto p=BranchProbabilityAnalysis{}.run(g);auto f=BlockFrequencyAnalysis{}.run(g,p);
    auto layout=MachineBlockPlacement{}.run(g,f);
    assert((layout.order==std::vector<BlockID>{0,2,3,1}));
    assert(layout.fallthrough.at(0).slot==1);
    auto split=HotColdSplitting{}.run(g,f,.2);
    assert((split.hot==std::vector<BlockID>{0,2,3}));
    assert((split.cold==std::vector<BlockID>{1}));
    assert(split.cross_section_edges.size()==2);
    p.validate(g);f.validate(g); // reordering is not a semantic CFG mutation
    assert(ReferenceExecutor::run(g,{{"x",5},{"c",1}})==6);
    auto bad=g;bad.layout={3,0,1,2};rejects([&]{bad.validate();});
}
int main() {
    probability_and_frequency();profiling();folding_conversion();cost_layout();
    std::cout<<"All libbranch regression tests passed\n";
}
