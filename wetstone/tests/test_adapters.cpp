#include "integration/Shiba30.hpp"
#include "integration/Dynamo.hpp"
#include "integration/KernIR.hpp"
#include "integration/SequentIR.hpp"
#include <cassert>
#include <iostream>
using namespace wetstone;
int main(){
    shiba30::control_flow_graph cfg;
    cfg.entry=0;cfg.blocks={{0,shiba30::terminator::branch,{1,2}},{1,shiba30::terminator::return_,{}},{2,shiba30::terminator::exit,{}}};
    auto sh=integration::shiba::analyze(cfg,"f");
    assert(sh.facts.get<query::Result>("reachability").facts.at("reachable").contains({"0","2"}));
    assert(!sh.results.at("reachability").complete);
    firestone::ir::SimpleSSAGraph source;
    auto b0=source.cfg().create_block("entry");
    auto arg=source.parameter(firestone::ir::Type::integer(32));
    auto sum=source.define(b0,firestone::ir::Opcode::Add,firestone::ir::Type::integer(32),
        {firestone::ir::Operand::ref(arg),firestone::ir::Operand::constant(1)});
    source.cfg().return_value(b0,firestone::ir::Operand::ref(sum));
    auto typed=integration::shiba::import_ssa(source,"add");
    assert(typed.function.body.parameters.size()==1&&typed.function.types.at(sum).bits==32&&!typed.exact);
    assert(!semantic::legacy_compatible(typed.function));
    using namespace dynamo::sem;
    auto expr=e_bin(Op::And,e_var("x",8),e_const(15,8));
    auto dynamo=integration::dynamo_adapter::analyze(expr);
    assert(dynamo.complete&&dynamo.value.bits.zero==240);
    auto wrap=integration::dynamo_adapter::analyze(e_bin(Op::Add,e_const(255,8),e_const(2,8)));
    assert(wrap.complete&&wrap.value.range.low==1&&wrap.value.range.high==1);
    auto trap=integration::dynamo_adapter::analyze(e_bin(Op::UDiv,e_const(1,8),e_const(0,8)));
    assert(trap.may_trap&&!trap.complete);
    am8::kernir::Module m;m.name="fixture";m.filename="fixture.h";
    am8::kernir::Node a;a.kind="function";
    am8::kernir::Node ref;ref.kind="identifier";ref.declaration=0;
    am8::kernir::Node b;b.kind="function";b.children={1};
    am8::kernir::Node root;root.kind="translation-unit";root.children={0,2};
    m.nodes={a,ref,b,root};m.root=3;
    am8::kernir::Export ea;ea.name="a";ea.symbol="a";ea.declaration="int a(void)";ea.result="int";ea.node=0;
    am8::kernir::Export eb=ea;eb.name="b";eb.symbol="b";eb.node=2;m.exports={ea,eb};
    auto k=integration::kernir_adapter::analyze(m);assert(k.complete&&k.database.at("references_export").contains({"b","a"}));
    sequentir::Function f;f.name="f";sequentir::Join j;j.name="entry";j.exit.kind=sequentir::Transfer::Kind::jump;j.exit.yes.target="exit";
    sequentir::Join e;e.name="exit";f.joins={j,e};
    auto seq=integration::sequent::analyze(f);
    assert(seq.facts.get<query::Result>("reachability").facts.at("reachable").contains({"0","1"}));
    std::cout<<"Wetstone compiler adapter tests passed\n";
}
