#include "Wetstone.hpp"
#include "sdk/wetstone.h"
#include <cassert>
#include <sstream>
#include <iostream>
using namespace wetstone;
using namespace wetstone::ir;
using namespace wetstone::symbolic;
struct Ground:Solver{
    CheckReport check(const PathCondition& path)override{
        bool unknown=false;
        for(const auto& e:path){auto v=evaluate(e);if(v&&!*v)return {CheckResult::Unsat,{}};if(!v)unknown=true;}
        return {unknown?CheckResult::Unknown:CheckResult::Sat,{}};
    }
};
int main(){
    Ground solver;
    Function f{"assertion",0,{},{{0,{{Opcode::Assert,{},{Operand::constant(0)}},{Opcode::Assume,{},{Operand::constant(0)}},{Opcode::Return,{},{}}}}}};
    auto bmc=symbolic::check_assertions(f,solver);
    assert(bmc.has_counterexample&&!bmc.inconclusive&&bmc.paths_checked==1);
    auto before=f;before.blocks[0].instructions[0].opcode=Opcode::Assume;before.blocks[0].instructions[1].opcode=Opcode::Assert;
    assert(!symbolic::check_assertions(before,solver).has_counterexample);
    Function loop{"loop",0,{},{{0,{{Opcode::Assert,{},{Operand::constant(0)}},{Opcode::Jump,{},{},{0}}}}}};
    auto bounded=symbolic::check_assertions(loop,solver,3);assert(bounded.has_counterexample&&bounded.inconclusive);
    Function h{"heap",0,{},{{0,{{Opcode::Alloc,1,{}},{Opcode::Free,{},{Operand::ref(1)}},{Opcode::Jump,{},{},{1}}}},
                             {1,{{Opcode::Copy,2,{Operand::ref(1)}},{Opcode::Free,{},{Operand::ref(2)}},{Opcode::Return,{},{}}}}}};
    auto lifetime=heap::analyze(h);assert(lifetime.complete&&lifetime.findings.size()==1);
    assert(resource::instruction_count(h).maximum==6);
    auto mem=semantic::memory_ssa(h);assert(mem.phis.at(1).inputs.at(0)==mem.exits.at(0));
    assert(mem.accesses.at({0,0}).output==mem.accesses.at({0,1}).input);
    assert(!resource::instruction_count(loop).maximum);
    auto t=semantic::lift(h);assert(semantic::legacy_compatible(t));t.metadata[{0,0}].atomic=semantic::Ordering::SeqCst;assert(!semantic::legacy_compatible(t));
    auto registry=sdk::standard_registry();auto report=registry.analyze(semantic::lift(h),{"reachability","lifetime","resources"});
    assert(report.facts.get<query::Result>("reachability").facts.at("reachable").contains({"0","1"}));
    assert(report.facts.get<heap::Result>("lifetime").findings.size()==1);
    std::stringstream wire;semantic::write(wire,h);auto encoded=wire.str();auto decoded=semantic::read(wire);assert(decoded.blocks.size()==2);
    char* output=nullptr;assert(wetstone_abi_version()==1);assert(wetstone_analyze(encoded.data(),encoded.size(),100000,&output)==0);
    assert(std::string(output).find("possible double release")!=std::string::npos);wetstone_free(output);
    assert(wetstone_analyze("bad",3,100,&output)!=0&&output==nullptr);
    query::Database db{{"edge",{{"a","b"},{"b","c"},{"c","d"}}}};
    std::vector<query::Rule> rules={
        {{"reach",{"?x","?y"}},{{"edge",{"?x","?y"}}}},
        {{"reach",{"?x","?z"}},{{"reach",{"?x","?y"}},{"edge",{"?y","?z"}}}}
    };
    auto q=query::evaluate(db,rules);assert(q.complete&&q.facts.at("reach").contains({"a","d"}));assert(!query::evaluate(db,rules,1).complete);
    std::istringstream query_text("edge(a,b). edge(b,c). reach(?x,?y) :- edge(?x,?y). reach(?x,?z) :- reach(?x,?y), edge(?y,?z).");
    auto [parsed,parsed_rules]=query::Parser(query_text).parse();
    assert(query::evaluate(parsed,parsed_rules).facts.at("reach").contains({"a","c"}));
    using namespace interprocedural;
    std::map<unsigned,std::vector<Edge>> graph{{0,{{1,Edge::Call,7}}},{1,{{2,Edge::Return,7},{3,Edge::Return,8}}}};
    auto flow=[](unsigned,const Edge&,unsigned x){return std::set<unsigned>{x};};
    auto ifds=solve_ifds(graph,{{0,42,{}}},flow);
    assert(ifds.complete&&ifds.reachable.contains({2,42,{}})&&!ifds.reachable.contains({3,42,{}}));
    assert(!solve_ifds(graph,{{0,42,{}}},flow,100,0).complete);
    using termination::Change;
    assert(termination::check({{0,0,1,1,{Change::Decreasing}}}).terminates);
    assert(!termination::check({{0,0,1,1,{Change::NonIncreasing}}}).terminates);
    assert(termination::check({{0,1,1,1,{Change::Decreasing}},{1,0,1,1,{Change::NonIncreasing}}}).terminates);
    temporal::Protocol protocol{"closed",{"closed"},{{{"closed","open"},"open"},{{"open","close"},"closed"}},{"open","close"}};
    Function p{"protocol",0,{},{{0,{{Opcode::Call,{}, {},{},{},"open"},{Opcode::Return,{},{}}}}}};
    assert(temporal::check(p,protocol).violations.size()==1);
    p.blocks[0].instructions.insert(p.blocks[0].instructions.begin()+1,{Opcode::Call,{},{},{},{},"close"});
    assert(temporal::check(p,protocol).violations.empty());
    temporal::CTL ctl({{0,{1,2}},{1,{1}},{2,{2}}});
    assert(ctl.ef({1}).contains(0)&&!ctl.af({1}).contains(0));
    using E=concurrency::Event;
    auto concurrent=concurrency::analyze({{1,"a",E::Acquire},{1,"b",E::Acquire},{1,"x",E::Write},{1,"b",E::Release},{1,"a",E::Release},
        {2,"b",E::Acquire},{2,"a",E::Acquire},{2,"a",E::Release},{2,"b",E::Release},{2,"x",E::Read}});
    assert(concurrent.balanced&&concurrent.cycles.size()==2&&concurrent.possible_races.contains("x"));
    auto x=Expr::variable("x");auto e=Expr::binary(Kind::Add,x,Expr::integer(1));
    auto same=Expr::binary(Kind::Sub,e,Expr::integer(1));proof::Domain domain{{"x",{-1,0,1,2}}};
    assert(relational::equivalent(x,same,domain).status==sdk::Status::Verified);
    auto different=relational::equivalent(x,e,domain);assert(different.status==sdk::Status::Refuted);
    assert(relational::equivalent(x,same,domain,1).status==sdk::Status::Unknown);
    assert(proof::replay(Expr::binary(Kind::Eq,x,e),different.witness));
    contracts::Contract contract;contract.writes.insert({0,0,8});assert(contracts::frame_preserved(contract,{{0,2,4}}));assert(!contracts::frame_preserved(contract,{{0,4,8}}));
    auto houdini=invariants::houdini(solver,{}, {},{{Expr::boolean(true),Expr::boolean(true)},{Expr::boolean(true),Expr::boolean(false)}});
    assert(houdini.complete&&houdini.retained==std::vector<std::size_t>{0});
    ai::LinearForm form{{1,2},{2,-3}};auto range=ai::linear_range(form,{{1,{0,4}},{2,{1,3}}});assert(range.lo==-9&&range.hi==5);
    assert(models::Registry::portable_defaults().lookup("realloc"));
    std::cout<<"Wetstone expansion tests passed\n";
}
