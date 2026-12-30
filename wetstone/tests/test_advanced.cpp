#include "Wetstone.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace wetstone;
using namespace wetstone::ir;
using namespace wetstone::symbolic;
using A=Operand;
struct Ground:Solver{
    CheckReport check(const PathCondition& path)override{
        bool unknown=false;for(const auto& e:path){auto v=evaluate(e);if(v&&!*v)return {CheckResult::Unsat,{}};if(!v)unknown=true;}
        return {unknown?CheckResult::Unknown:CheckResult::Sat,{}};
    }
};
static void polyhedron(){
    using namespace ai::poly;
    ai::poly::Budget budget;Polyhedron p;
    p.add({{{0,1},{1,1}},5});p.add({{{1,-1}},-2});
    auto projection=p.project(1,budget);assert(projection&&projection->entails({{{0,1}},3},budget)==true);
    assert(projection->entails({{{0,1}},2},budget)==false);
    auto assigned=projection->assign(0,{{0,1}},2,budget);assert(assigned&&assigned->entails({{{0,1}},5},budget)==true);
    Polyhedron a,b;a.equal({{0,1}},0);b.equal({{0,1}},2);
    auto hull=a.hull(b,budget);assert(hull&&a.subset(*hull,budget)==true&&b.subset(*hull,budget)==true);
    assert(hull->entails({{{0,1}},2},budget)==true&&hull->entails({{{0,-1}},0},budget)==true);
    Polyhedron point;point.equal({{0,1}},1);assert(point.subset(*hull,budget)==true);
    Polyhedron strict;strict.add({{{0,1}},0,true});strict.add({{{0,-1}},0,false});assert(strict.empty(budget)==true);
    Polyhedron huge;Rational big("123456789012345678901234567890/7");huge.equal({{1,big}},big);assert(huge.entails({{{1,1}},1},budget)==true);
    ai::poly::Budget zero{0};assert(!p.project(0,zero));
    auto wide=a.widen(b,budget);assert(a.subset(wide,budget)==true&&b.subset(wide,budget)==true);
    Function f{"diamond",0,{0},{{0,{{Opcode::Lt,1,{A::ref(0),A::constant(5)}},{Opcode::Branch,{}, {A::ref(1)},{1,2}}}},
        {1,{{Opcode::Add,2,{A::ref(0),A::constant(1)}},{Opcode::Jump,{},{},{3}}}},
        {2,{{Opcode::Constant,3,{A::constant(5)}},{Opcode::Jump,{},{},{3}}}},
        {3,{{Opcode::Phi,4,{A::ref(2),A::ref(3)},{},{1,2}},{Opcode::Return,{}, {A::ref(4)}}}}}};
    auto dataflow=analyze(semantic::lift(f));assert(dataflow.complete&&!dataflow.approximate);
    assert(dataflow.in.at(1).entails({{{0,1}},5,true},budget)==true);
    assert(dataflow.in.at(3).entails({{{4,1}},6},budget)==true);
}
static void recursive(){
    using namespace interprocedural;
    // 0 enters recursive body, 1 can recurse indefinitely, 2 exits.
    std::map<unsigned,std::vector<Edge>> graph{{0,{{1,Edge::Call,10}}},
        {1,{{1,Edge::Call,20},{2,Edge::Normal,0}}},
        {2,{{2,Edge::Return,20},{3,Edge::Return,10},{4,Edge::Return,99}}}};
    auto flow=[](unsigned,const Edge&,unsigned f){return std::set<unsigned>{f};};
    auto r=tabulate(graph,{0,1},{{0,1}},flow);
    assert(r.complete&&r.reachable.contains({3,1})&&!r.reachable.contains({4,1}));
    assert(r.balanced.contains({{0,1},{3,1}}));
    assert(!tabulate(graph,{1},{{0,1}},flow,1).complete);
    auto ide=tabulate_ide(graph,{1},{0,1,2},{{0,1,0}},
        [](unsigned,const Edge& e,IDEFact f){if(e.kind==Edge::Call)f.value=std::min(2u,f.value+1);return std::set<IDEFact>{f};},
        [](unsigned a,unsigned b){return std::max(a,b);});
    assert(ide.complete&&ide.values.at({3,1})==2);
}
static void symbolic_memory_tests(){
    namespace H=symbolic::memory;
    Function f{"heapexec",0,{},{{0,{{Opcode::Alloc,1,{A::constant(2)}},
        {Opcode::Input,2,{}},{Opcode::Store,{}, {A::ref(1),A::constant(9),A::ref(2)}},
        {Opcode::Load,3,{A::ref(1),A::ref(2)}},{Opcode::Eq,4,{A::ref(3),A::constant(9)}},
        {Opcode::Assert,{}, {A::ref(4)}},{Opcode::Free,{}, {A::ref(1)}},{Opcode::Load,5,{A::ref(1)}},{Opcode::Return,{},{}}}}}};
    auto r=H::execute(f);assert(r.complete&&!r.failures.empty());
    bool bounds=false,dead=false;
    for(const auto& x:r.failures){bounds|=x.fault==H::Fault::Bounds;dead|=x.fault==H::Fault::Dangling;}
    assert(bounds&&dead);
    Function g{"pointer_store",0,{},{{0,{{Opcode::Alloc,1,{A::constant(1)}},{Opcode::Alloc,2,{A::constant(1)}},
        {Opcode::Store,{}, {A::ref(1),A::ref(2)}},{Opcode::Load,3,{A::ref(1)}},{Opcode::Store,{}, {A::ref(3),A::constant(42)}},
        {Opcode::Load,4,{A::ref(2)}},{Opcode::Return,{}, {A::ref(4)}}}}}};
    auto result=H::execute(g);assert(result.complete&&result.failures.empty()&&result.completed.size()==1);
    assert(evaluate(H::integer(*result.completed[0].returned))==42);
    Function leak{"uninit",0,{},{{0,{{Opcode::Alloc,1,{A::constant(1)}},{Opcode::Load,2,{A::ref(1)}},{Opcode::Return,{},{}}}}}};
    auto u=H::execute(leak);Ground solver;
    assert(H::check(u,solver).has_counterexample&&u.failures[0].fault==H::Fault::Uninitialized);
    Function addr{"global",0,{},{{0,{{Opcode::AddressOf,1,{},{},{},"g"},{Opcode::Add,2,{A::ref(1),A::constant(1)}},
        {Opcode::Store,{}, {A::ref(2),A::constant(17)}},{Opcode::Load,3,{A::ref(1),A::constant(1)}},{Opcode::Return,{}, {A::ref(3)}}}}}};
    H::ExecutionState initial;initial.globals["g"]=initial.memory.allocate(2);
    auto global=H::execute(addr,initial);assert(global.complete&&global.failures.empty()&&evaluate(H::integer(*global.completed[0].returned))==17);
    // A billion cells require one sparse record, not a dense allocation.
    Function large{"large",0,{},{{0,{{Opcode::Alloc,1,{A::constant(1000000000)}},
        {Opcode::Store,{}, {A::ref(1),A::constant(7),A::constant(999999999)}},
        {Opcode::Load,2,{A::ref(1),A::constant(999999999)}},{Opcode::Return,{}, {A::ref(2)}}}}}};
    auto big=H::execute(large);assert(big.complete&&big.failures.empty()&&big.completed.size()==1);
    assert(big.completed[0].memory.objects().begin()->second.writes.size()==1&&evaluate(H::integer(*big.completed[0].returned))==7);
    // Guarded writes alias only on equal index; latest write wins.
    H::Heap sparse;auto ptr=sparse.allocate_symbolic(Expr::variable("n"));
    auto i=Expr::variable("i"),j=Expr::variable("j");
    sparse.store(ptr.object,i,Expr::integer(9));sparse.store(ptr.object,j,Expr::integer(8));
    auto cases=H::read_cases(sparse,{ptr.object,i});
    assert(cases.size()==2&&evaluate(H::integer(*cases[0].value))==8&&evaluate(H::integer(*cases[1].value))==9);
    assert(evaluate(cases[0].guard[0],{{"i",2},{"j",2}})==1);
    assert(evaluate(cases[1].guard[0],{{"i",2},{"j",3}})==1);
    // Invalid allocation sizes and allocation failure are separate paths.
    Function bad_alloc{"bad_alloc",0,{},{{0,{{Opcode::Alloc,1,{A::constant(0)}},{Opcode::Return,{}, {A::ref(1)}}}}}};
    auto bad=H::execute(bad_alloc);assert(bad.complete&&bad.failures.size()==1&&bad.failures[0].fault==H::Fault::InvalidAllocation);
    H::Limits may_fail;may_fail.allocation_may_fail=true;
    auto allocation_paths=H::execute(large,{},nullptr,may_fail);
    assert(allocation_paths.complete&&allocation_paths.completed.size()==1&&allocation_paths.failures.size()==1&&allocation_paths.failures[0].fault==H::Fault::Null);
    Function free_global{"free_global",0,{},{{0,{{Opcode::AddressOf,1,{},{},{},"g"},{Opcode::Free,{}, {A::ref(1)}},{Opcode::Return,{},{}}}}}};
    auto bad_free=H::execute(free_global,initial);assert(bad_free.complete&&bad_free.failures.size()==1&&bad_free.failures[0].fault==H::Fault::InvalidFree);
    // Defined calls share object identity and heap state, while SSA IDs
    // are scoped to the current frame. The callee writes through the pointer.
    Function writer{"writer",0,{0},{{0,{{Opcode::Store,{}, {A::ref(0),A::constant(51)}},{Opcode::Return,{},{}}}}}};
    Function caller{"caller",0,{},{{0,{{Opcode::Alloc,0,{A::constant(1)}},
        {Opcode::Call,{}, {A::ref(0)},{},{},"writer"},
        {Opcode::Load,1,{A::ref(0)}},{Opcode::Return,{}, {A::ref(1)}}}}}};
    H::Functions program{{"writer",writer},{"caller",caller}};
    auto called=H::execute_program(program,"caller");
    assert(called.complete&&called.failures.empty()&&called.completed.size()==1&&
        evaluate(H::integer(*called.completed[0].returned))==51&&called.completed[0].calls.empty());
    // Direct recursion respects frame-local values and propagates returns.
    Function countdown{"countdown",0,{0},{{0,{{Opcode::Eq,1,{A::ref(0),A::constant(0)}},
        {Opcode::Branch,{}, {A::ref(1)},{1,2}}}},
        {1,{{Opcode::Return,{}, {A::constant(0)}}}},
        {2,{{Opcode::Sub,2,{A::ref(0),A::constant(1)}},{Opcode::Call,3,{A::ref(2)},{},{},"countdown"},
            {Opcode::Add,4,{A::ref(3),A::constant(1)}},{Opcode::Return,{}, {A::ref(4)}}}}}};
    H::ExecutionState args;args.values[0]=Expr::integer(5);
    auto rec=H::execute(countdown,args);assert(rec.complete&&rec.completed.size()==1&&
        evaluate(H::integer(*rec.completed[0].returned))==5);
    H::Limits depth;depth.call_depth=2;assert(!H::execute(countdown,args,nullptr,depth).complete);
    // Caller-provided symbols must not alias new executor inputs.
    Function fresh{"fresh",0,{0},{{0,{{Opcode::Input,1,{}},{Opcode::Return,{}, {A::ref(1)}}}}}};
    H::ExecutionState vars;vars.values[0]=Expr::variable("input1_0");
    auto new_input=H::execute(fresh,vars);
    assert(H::integer(*new_input.completed[0].returned).symbol!="input1_0");
    // Identical states at a loop header are a safety fixpoint, even
    // though the loop does not terminate. Trace-enumeration clients opt out.
    Function spin{"spin",0,{},{{0,{{Opcode::Jump,{},{},{1}}}},{1,{{Opcode::Jump,{},{},{1}}}}}};
    H::Limits spinning;spinning.steps=5;
    auto loop=H::execute(spin,{},nullptr,spinning);
    assert(loop.complete&&loop.subsumed==1&&loop.completed.empty()&&loop.failures.empty());
    spinning.memoize_states=false;assert(!H::execute(spin,{},nullptr,spinning).complete);
    H::Limits limit;limit.steps=1;assert(!H::execute(g,{},nullptr,limit).complete);
}
static void memory_model(){
    namespace M=concurrency::model;using K=M::Kind;using O=semantic::Ordering;
    M::Program p{{{0,"x",K::AtomicWrite,O::Relaxed,1},{0,"y",K::AtomicRead,O::Relaxed},
                   {1,"y",K::AtomicWrite,O::Relaxed,1},{1,"x",K::AtomicRead,O::Relaxed}},{{"x",0},{"y",0}}};
    auto relaxed=M::enumerate(p);assert(relaxed.complete);
    auto zeros=[](const M::Result& r){for(auto& x:r.executions)if(x.observations.at(1)==0&&x.observations.at(3)==0)return true;return false;};
    assert(zeros(relaxed));for(auto& e:p.events)e.order=O::SeqCst;
    auto sc=M::enumerate(p);assert(sc.complete&&!zeros(sc));
    M::Program message{{{0,"data",K::PlainWrite,O::None,42},{0,"flag",K::AtomicWrite,O::Release,1},
        {1,"flag",K::AtomicRead,O::Acquire},{1,"data",K::PlainRead,O::None}},{{"data",0},{"flag",0}}};
    auto ra=M::enumerate(message);bool synchronized=false,racy=false;
    for(auto& e:ra.executions)if(e.observations.at(2)==1){assert(e.races.empty());synchronized=true;}else{assert(!e.races.empty());racy=true;}
    assert(ra.complete&&synchronized&&racy);assert(!M::enumerate(message,1).complete);
    // Release/acquire fences publish plain data through a relaxed flag.
    M::Program fenced{{{0,"data",K::PlainWrite,O::None,42},{0,"",K::Fence,O::Release},
        {0,"flag",K::AtomicWrite,O::Relaxed,1},{1,"flag",K::AtomicRead,O::Relaxed},
        {1,"",K::Fence,O::Acquire},{1,"data",K::PlainRead,O::None}},{{"data",0},{"flag",0}}};
    auto fences=M::enumerate(fenced);bool published=false;
    for(const auto& e:fences.executions)if(e.observations.at(3)==1){
        assert(e.races.empty()&&e.observations.at(5)==42);published=true;
    }else assert(!e.races.empty()&&!e.observations.contains(5));
    assert(fences.complete&&published);
    // SC fences constrain the SC order even when all accesses are relaxed.
    M::Program sc_fences{{{0,"x",K::AtomicWrite,O::Relaxed,1},{0,"",K::Fence,O::SeqCst},
        {0,"y",K::AtomicRead,O::Relaxed},{1,"y",K::AtomicWrite,O::Relaxed,1},
        {1,"",K::Fence,O::SeqCst},{1,"x",K::AtomicRead,O::Relaxed}},{{"x",0},{"y",0}}};
    auto sf=M::enumerate(sc_fences);assert(sf.complete&&!sf.executions.empty());
    for(const auto& e:sf.executions){
        assert(e.observations.at(2)||e.observations.at(5));
        assert(e.sequential_order.size()==2);
    }
    // Both stores and reads SC on x, but weak on y. The SC order contains
    // only the two SC operations and both-zero remains admissible here.
    p.events[1].order=O::Relaxed;p.events[2].order=O::Relaxed;
    auto mixed=M::enumerate(p);assert(mixed.complete&&zeros(mixed));
    for(const auto& e:mixed.executions)assert(e.sequential_order.size()==2);
    M::Program exchange{{{0,"x",K::AtomicExchange,O::AcqRel,1},{1,"x",K::AtomicExchange,O::AcqRel,2}},{{"x",0}}};
    auto ex=M::enumerate(exchange);assert(ex.complete&&ex.executions.size()==2);
    for(const auto& e:ex.executions)assert((e.observations.at(0)==0&&e.observations.at(1)==1)||(e.observations.at(0)==2&&e.observations.at(1)==0));
    // Strong compare-exchange succeeds exactly on its expected value. A
    // failed CAS is read-only and carries its declared failure ordering.
    M::Event cas{0,"x",K::AtomicCompareExchange,O::AcqRel,9,0,O::Acquire};
    M::Program compare{{cas,{0,"x",K::AtomicRead,O::Relaxed}},{{"x",0}}};
    auto cx=M::enumerate(compare);
    assert(cx.complete&&cx.executions.size()==1&&cx.executions[0].compare_exchange_success.at(0)&&
        cx.executions[0].observations.at(1)==9);
    compare.events[0].expected=1;auto failed=M::enumerate(compare);
    assert(failed.complete&&failed.executions.size()==1&&!failed.executions[0].compare_exchange_success.at(0)&&
        failed.executions[0].observations.at(1)==0);
    compare.events[0].expected=0;compare.events[0].weak=true;
    auto weak=M::enumerate(compare);assert(weak.complete&&weak.executions.size()==2);
    for(const auto& e:weak.executions)assert(e.observations.at(1)==(e.compare_exchange_success.at(0)?9:0));
    assert(!M::enumerate(compare,1).complete);
    bool invalid=false;compare.events[0].failure_order=O::Release;
    try{(void)M::enumerate(compare);}catch(const std::invalid_argument&){invalid=true;}
    assert(invalid);

}
static void sdk_features(const char* plugin,const std::filesystem::path& directory){
    Function f{"cache",0,{},{{0,{{Opcode::Return,{}, {A::constant(9)}}}}}};
    auto typed=semantic::lift(f);semantic::Metadata m;m.file="a.c";m.line=5;m.atomic=semantic::Ordering::SeqCst;m.expansion={"macro"};
    typed.metadata[{0,0}]=m;
    auto wire=semantic::typed_wire(typed);assert(semantic::typed_wire(semantic::read_typed(wire))==wire);
    bool rejected=false;try{(void)semantic::read_typed(wire+"!");
    }catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    rejected=false;try{(void)semantic::read_typed(wire,4);}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected); // body and metadata consume the same budget
    auto unique=directory / std::to_string(static_cast<unsigned long>(::getpid()));
    std::filesystem::remove_all(unique);sdk::PersistentCache cache(unique);sdk::CacheKey key{"fixture","1","x",{"dep1"},100};
    int calls=0;auto compute=[&](){++calls;return std::pair<std::string,bool>{"value",true};};
    assert(!cache.get_or_compute(key,typed,compute).second);
    sdk::PersistentCache reopened(unique);assert(reopened.get_or_compute(key,typed,compute).second&&calls==1);
    typed.metadata[{0,0}].line=6;assert(!reopened.get_or_compute(key,typed,compute).second&&calls==2);
    key.dependencies={"dep2"};assert(!reopened.get_or_compute(key,typed,compute).second&&calls==3);
    sdk::IncrementalRegistry incremental;int base_calls=0,dependent_calls=0;
    incremental.add({"base","1",{},[&](const auto&,const auto&,auto){++base_calls;return sdk::Product{"base-value",true,false};}});
    incremental.add({"dependent","1",{"base"},[&](const auto&,const auto& deps,auto){++dependent_calls;return sdk::Product{deps.at("base").payload+"!",true,false};}});
    auto first=incremental.analyze(cache,typed,{"dependent"});
    assert(first.at("dependent").payload=="base-value!"&&!first.at("dependent").cached);
    assert(incremental.analyze(reopened,typed,{"dependent"}).at("dependent").cached&&base_calls==1&&dependent_calls==1);
    // Diamond DAG: a shared ancestor appears once; changing its version
    // invalidates descendants even when its payload stays unchanged.
    auto diamond=[&](std::string ver){
        sdk::IncrementalRegistry r;
        r.add({"seed",std::move(ver),{},[](const auto&,const auto&,auto){return sdk::Product{"same",true,false};}});
        r.add({"left","1",{"seed"},[](const auto&,const auto&,auto){return sdk::Product{"L",true,false};}});
        r.add({"right","1",{"seed"},[](const auto&,const auto&,auto){return sdk::Product{"R",true,false};}});
        r.add({"root","1",{"left","right"},[](const auto&,const auto&,auto){return sdk::Product{"LR",true,false};}});
        return r;
    };
    assert(!diamond("1").analyze(cache,typed,{"root"}).at("root").cached);
    assert(diamond("1").analyze(cache,typed,{"root"}).at("root").cached);
    assert(!diamond("2").analyze(cache,typed,{"root"}).at("root").cached);
    auto registry=sdk::standard_registry();
    {sdk::DynamicPlugin lib(plugin);assert(lib.version()=="1");lib.attach(registry);}
    auto r=registry.analyze(typed,{"fixture"});assert(r.results.at("fixture").complete&&r.results.at("fixture").status==sdk::Status::Unknown);
    assert(r.facts.get<std::string>("fixture/wire")=="typed");
    auto parallel=sdk::analyze_parallel(registry,{typed,typed,typed},{"fixture"},100,2);
    assert(parallel.size()==3&&parallel[2].facts.get<std::string>("fixture/wire")=="typed");
    std::filesystem::remove_all(unique);
}
int main(int argc,char** argv){
    assert(argc==3);
    polyhedron();recursive();symbolic_memory_tests();memory_model();sdk_features(argv[1],argv[2]);
    std::cout<<"Wetstone advanced tests passed\n";
}
