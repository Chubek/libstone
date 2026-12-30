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
    M::Program exchange{{{0,"x",K::AtomicExchange,O::AcqRel,1},{1,"x",K::AtomicExchange,O::AcqRel,2}},{{"x",0}}};
    auto ex=M::enumerate(exchange);assert(ex.complete&&ex.executions.size()==2);
    for(const auto& e:ex.executions)assert((e.observations.at(0)==0&&e.observations.at(1)==1)||(e.observations.at(0)==2&&e.observations.at(1)==0));
}
static void sdk_features(const char* plugin,const std::filesystem::path& directory){
    Function f{"cache",0,{},{{0,{{Opcode::Return,{}, {A::constant(9)}}}}}};
    auto typed=semantic::lift(f);semantic::Metadata m;m.file="a.c";m.line=5;m.atomic=semantic::Ordering::SeqCst;m.expansion={"macro"};
    typed.metadata[{0,0}]=m;
    auto wire=semantic::typed_wire(typed);assert(semantic::typed_wire(semantic::read_typed(wire))==wire);
    bool rejected=false;try{(void)semantic::read_typed(wire+"!");
    }catch(const std::invalid_argument&){rejected=true;}assert(rejected);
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
