#include "semantic-ir/Semantic.hpp"
#include <cassert>
#include <iostream>
using namespace wetstone;
using namespace wetstone::semantic;
using O=ir::Opcode;
using A=ir::Operand;
template<class F> void rejects(F f){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}assert(rejected);}
static Metadata policy(Overflow overflow){Metadata m;m.overflow=overflow;return m;}

static void layouts(){
    auto l=DataLayout::lp64();auto u8=integer_type(8),u16=integer_type(16),u32=integer_type(32);
    auto s=structure_type({u8,u32,array_type(u16,3),pointer_type(64,0,u8)});
    auto sl=l.layout(s);
    assert(sl.size==24&&sl.alignment==8&&sl.store_size==24);
    assert((sl.field_offsets==std::vector<std::uint64_t>{0,4,8,16}));
    auto u=l.layout(union_type({u8,pointer_type(64)}));assert(u.size==8&&u.field_offsets==std::vector<std::uint64_t>({0,0}));
    auto v=l.layout(vector_type(u16,3));assert(v.size==8&&v.store_size==6&&v.stride==2&&v.alignment==8);
    auto odd=l.layout(integer_type(24));assert(odd.store_size==3&&odd.size==4);
    l.pointers[7]={32,4};assert(l.layout(pointer_type(32,7)).size==4);
    rejects([&]{l.layout(pointer_type(64,7));});
    rejects([&]{l.layout(pointer_type(64,8));});
    rejects([&]{l.layout(array_type(array_type(integer_type(64),SIZE_MAX),SIZE_MAX));});
    rejects([&]{l.layout(void_type());});
    rejects([&]{verify_type(Type{Kind::Integer,8,false,0,0,{u8}});});
    rejects([&]{verify_type(vector_type(structure_type({u8}),3));});
    assert(type_name(s).starts_with("struct{u8,u32"));
}
static DefinitionFunction sum_function(){
    auto u=integer_type(8);FunctionBuilder b("sum",{u,{u},false});
    auto entry=b.block(),head=b.block(),body=b.block(),exit=b.block();
    auto i=b.reserve(u),acc=b.reserve(u),next_i=b.reserve(u),next_acc=b.reserve(u);
    b.position(entry);b.jump(head);
    b.position(head);b.phi(i,{{entry,A::constant(0)},{body,A::ref(next_i)}});
    b.phi(acc,{{entry,A::constant(0)},{body,A::ref(next_acc)}});
    auto cmp=b.value(O::Lt,boolean_type(),{A::ref(i),A::ref(b.parameter(0))});b.branch(A::ref(cmp),body,exit);
    b.position(body);b.define(next_acc,O::Add,{A::ref(acc),A::ref(i)},policy(Overflow::Wrap));
    b.define(next_i,O::Add,{A::ref(i),A::constant(1)},policy(Overflow::Wrap));b.jump(head);
    b.position(exit);b.ret(A::ref(acc));return b.finish();
}
static DefinitionFunction swap_function(){
    auto u=integer_type(8);FunctionBuilder b("swap",{u,{},false});
    auto entry=b.block(),head=b.block(),body=b.block(),exit=b.block();
    auto x=b.reserve(u),y=b.reserve(u),k=b.reserve(u),next=b.reserve(u);
    b.position(entry);b.jump(head);
    b.position(head);b.phi(x,{{entry,A::constant(1)},{body,A::ref(y)}});
    b.phi(y,{{entry,A::constant(2)},{body,A::ref(x)}});
    b.phi(k,{{entry,A::constant(0)},{body,A::ref(next)}});
    auto cmp=b.value(O::Lt,boolean_type(),{A::ref(k),A::constant(1)});b.branch(A::ref(cmp),body,exit);
    b.position(body);b.define(next,O::Add,{A::ref(k),A::constant(1)},policy(Overflow::Wrap));b.jump(head);
    b.position(exit);b.ret(A::ref(y));return b.finish();
}
static DefinitionFunction exception_function(){
    auto i=integer_type(8,true);FunctionBuilder b("exception",{i,{i},false});
    auto entry=b.block(),handler=b.block();
    b.position(entry);auto m=policy(Overflow::Trap);m.exceptional_target=handler;m.file="input.c";m.line=15;
    auto r=b.value(O::Div,i,{A::ref(b.parameter(0)),A::constant(0)},m);b.ret(A::ref(r));
    b.position(handler);b.ret(A::constant(-7));return b.finish();
}
static DefinitionFunction recurse_function(){
    auto u=integer_type(8);FunctionBuilder b("recurse",{u,{u},false});
    auto entry=b.block(),base=b.block(),recursive=b.block();
    b.position(entry);
    auto n=b.parameter(0);auto z=b.value(O::Eq,boolean_type(),{A::ref(n),A::constant(0)});
    b.branch(A::ref(z),base,recursive);
    b.position(base);b.ret(A::constant(0));
    b.position(recursive);auto smaller=b.value(O::Sub,u,{A::ref(n),A::constant(1)},policy(Overflow::Wrap));
    auto v=b.value(O::Call,u,{A::ref(smaller)},{},"recurse");
    auto plus=b.value(O::Add,u,{A::ref(v),A::constant(1)},policy(Overflow::Wrap));
    b.ret(A::ref(plus));return b.finish();
}
static DefinitionFunction memory_function(){
    auto u=integer_type(32),p=pointer_type(64,0,u);
    FunctionBuilder b("memory",{u,{},false});
    auto entry=b.block(),handler=b.block();b.position(entry);
    auto g=b.value(O::AddressOf,p,{},{},"g"),h=b.value(O::AddressOf,p,{},{},"h");
    Metadata release;release.atomic=Ordering::Release;
    b.emit({O::Store,{}, {A::ref(g),A::constant(1)}, {},{},{}},release);
    Metadata acquire;acquire.atomic=Ordering::Acquire;
    auto read=b.value(O::Load,u,{A::ref(h)},acquire);
    Metadata call;call.exceptional_target=handler;
    b.emit({O::Call,{}, {}, {},{},"opaque"},call);
    b.ret(A::ref(read));b.position(handler);b.ret(A::constant(0));return b.finish();
}
static DefinitionFunction caller_function(){
    FunctionBuilder b("caller",{void_type(),{},false});
    b.block();b.emit({O::Call,{}, {}, {},{},"opaque"});b.ret();return b.finish();
}
static DefinitionFunction folding_function(){
    auto u=integer_type(8);FunctionBuilder b("fold",{u,{},false});b.block();
    auto x=b.value(O::Constant,u,{A::constant(2)}),y=b.value(O::Constant,u,{A::constant(3)});
    auto m=policy(Overflow::Wrap);m.file="a.c";m.provenance="fixture";m.expansion={"MACRO"};
    auto r=b.value(O::Add,u,{A::ref(x),A::ref(y)},m);b.ret(A::ref(r));return b.finish();
}
static Module fixture(){
    Module m;m.name="typed module";m.layout=DataLayout::lp64(Endian::Big);
    m.layout.integer_alignments[32]=4;m.layout.pointers[3]={32,4};
    m.globals["g"]={integer_type(32),0,Linkage::Internal,false,Initializer::Bytes,{0,0,0,0}};
    m.globals["h"]={integer_type(32),0,Linkage::Internal,true,Initializer::ZeroFill,{}};
    m.externals["opaque"]={{void_type(),{},false},EffectSet{static_cast<std::uint32_t>(Effect::Read)}};
    for(auto definition:{sum_function(),swap_function(),exception_function(),recurse_function(),memory_function(),caller_function(),folding_function()})
        m.functions.emplace(definition.function.body.name,std::move(definition));
    verify_module(m);return m;
}

static void integer_reference(){
    // Independent small-width host arithmetic oracle (no host overflow).
    for(unsigned w=1;w<=6;++w)for(bool sign:{false,true}){
        auto mask=BitValue::mask(w),limit=std::uint64_t{1}<<(w-1);
        auto decode=[&](std::uint64_t x){return sign&&x>=limit?std::int64_t(x)-std::int64_t(mask+1):std::int64_t(x);};
        auto lo=sign?-std::int64_t(limit):0,hi=sign?std::int64_t(limit)-1:std::int64_t(mask);
        for(std::uint64_t x=0;x<=mask;++x)for(std::uint64_t y=0;y<=mask;++y){
            auto a=BitValue::raw(x,w,sign),b=BitValue::raw(y,w,sign);
            auto vx=decode(x),vy=decode(y);
            assert(a.as_int64()==vx);
            for(auto op:{O::Add,O::Sub,O::Mul,O::Div,O::Mod}){
                if((op==O::Div||op==O::Mod)&&!vy){
                    assert(evaluate_integer(op,{a,b},Overflow::Wrap).status==IntegerStatus::Undefined);
                    assert(evaluate_integer(op,{a,b},Overflow::Trap).status==IntegerStatus::Trap);continue;
                }
                auto exact=op==O::Add?vx+vy:op==O::Sub?vx-vy:op==O::Mul?vx*vy:op==O::Div?vx/vy:vx%vy;
                bool overflow=exact<lo||exact>hi||(op==O::Mod&&sign&&vx==lo&&vy==-1);
                auto wrap=evaluate_integer(op,{a,b},Overflow::Wrap);
                assert(wrap.status==IntegerStatus::Value&&wrap.value->bits==(std::uint64_t(exact)&mask));
                auto trap=evaluate_integer(op,{a,b},Overflow::Trap);
                assert(trap.status==(overflow?IntegerStatus::Trap:IntegerStatus::Value));
                auto undef=evaluate_integer(op,{a,b},Overflow::Undefined);
                assert(undef.status==(overflow?IntegerStatus::Undefined:IntegerStatus::Value));
                auto math=evaluate_integer(op,{a,b},Overflow::Mathematical);
                assert(math.status==(overflow?IntegerStatus::Unrepresentable:IntegerStatus::Value));
            }
            assert(evaluate_integer(O::Lt,{a,b}).value->bits==(vx<vy));
            assert(evaluate_integer(O::Ge,{a,b}).value->bits==(vx>=vy));
            assert(evaluate_integer(O::Eq,{a,b}).value->bits==(vx==vy));
            for(unsigned k=0;k<w;++k){
                auto count=BitValue::raw(k,8);
                auto left=evaluate_integer(O::Shl,{a,count});
                assert(left.value->bits==((x<<k)&mask));
                auto right=evaluate_integer(O::Shr,{a,count});
                // reference floor-divided arithmetic shift, including negatives
                auto divisor=std::int64_t{1}<<k;
                auto q=vx/divisor;if(vx<0&&vx%divisor) --q;
                assert(right.value->bits==(std::uint64_t(q)&mask));
            }
        }
    }
    auto min=BitValue::raw(std::uint64_t{1}<<63,64,true),minus=BitValue::raw(UINT64_MAX,64,true);
    assert(min.as_int64()==INT64_MIN);
    assert(evaluate_integer(O::Div,{min,minus},Overflow::Trap).status==IntegerStatus::Trap);
    assert(evaluate_integer(O::Div,{min,minus},Overflow::Wrap).value==min);
    assert(evaluate_integer(O::Mul,{min,minus},Overflow::Undefined).status==IntegerStatus::Undefined);
    assert(evaluate_integer(O::Neg,{min},Overflow::Mathematical).status==IntegerStatus::Unrepresentable);
    auto umax=BitValue::raw(UINT64_MAX,64),one=BitValue::raw(1,64);
    assert(evaluate_integer(O::Add,{umax,one},Overflow::Wrap).value->bits==0);
    assert(evaluate_integer(O::Shl,{one,BitValue::raw(64,8)},Overflow::Trap).status==IntegerStatus::Trap);
    assert(evaluate_integer(O::Shr,{one,BitValue::raw(255,8,true)}).status==IntegerStatus::Undefined);
}
static void graphs_and_execution(Module& m){
    auto r=execute_integer(m,"sum",{BitValue::raw(5,8)});
    assert(r.status==RunStatus::Returned&&r.value->bits==10);
    auto s=execute_integer(m,"swap");assert(s.status==RunStatus::Returned&&s.value->bits==1);
    auto t=execute_integer(m,"exception",{BitValue::raw(1,8,true)});assert(t.status==RunStatus::Returned&&t.value->as_int64()==-7);
    auto recursion=execute_integer(m,"recurse",{BitValue::raw(7,8)});assert(recursion.status==RunStatus::Returned&&recursion.value->bits==7);
    InterpreterOptions limits;limits.max_depth=2;assert(execute_integer(m,"recurse",{BitValue::raw(7,8)},limits).status==RunStatus::Limit);
    limits.max_depth=64;limits.max_steps=1;assert(execute_integer(m,"sum",{BitValue::raw(5,8)},limits).status==RunStatus::Limit);
    assert(execute_integer(m,"memory").status==RunStatus::Unsupported);
    const auto& f=m.functions.at("exception").function;ControlFlow cfg(f);
    assert(cfg.exceptional_edges().size()==1);
    const auto edge=cfg.exceptional_edges().front();
    assert((edge.from==Point{0,0}&&edge.to==Point{1,0}));
    PointDominance dom(cfg);
    assert(!dom.dominates({0,1},{1,0})&&dom.dominates({0,0},{1,0}));
    auto live=liveness(f,cfg);assert(live.complete&&live.live.at({0,0}).contains(f.body.parameters[0]));
    assert(!liveness(f,cfg,0).complete);
    auto broken=m;
    auto& bad=broken.functions.at("exception").function;
    bad.body.block(1).instructions.front().arguments={A::ref(*bad.body.block(0).instructions.front().result)};
    rejects([&]{verify_module(broken);});
    broken=m;broken.functions.at("memory").function.metadata[{0,2}].atomic=Ordering::Acquire;
    rejects([&]{verify_module(broken);});
    broken=m;broken.functions.at("fold").function.body.block(0).instructions.front().arguments={A::constant(256)};
    rejects([&]{verify_module(broken);});
    broken=m;broken.globals["sum"]=broken.globals.at("g");rejects([&]{verify_module(broken);});
    const auto& sum=m.functions.at("sum").function;ControlFlow g(sum);UseDef ud(sum,g);
    assert(std::any_of(ud.uses.begin(),ud.uses.end(),[](const auto& pair){
        return std::any_of(pair.second.begin(),pair.second.end(),[](const Use& u){return u.phi_edge;});
    }));
    assert(liveness(sum,g).complete);
}
static void memory_and_effects(const Module& m){
    const auto& f=m.functions.at("memory").function;
    PartitionPolicy p;p.partitions={"g","h"};p.may_touch[Site{0,2}]={0};p.may_touch[Site{0,3}]={1};
    auto graph=partitioned_memory_ssa(f,p);verify_memory_graph(f,p,graph);
    assert(graph.accesses.at({0,2}).size()==1&&graph.accesses.at({0,2}).at(0).normal_output);
    assert(graph.accesses.at({0,3}).size()==1&&!graph.accesses.at({0,3}).at(1).normal_output);
    assert(graph.accesses.at({0,4}).size()==2);
    auto call=graph.accesses.at({0,4}).at(1);
    assert(call.normal_output&&call.exceptional_output&&call.normal_output!=call.exceptional_output);
    auto phi=graph.phis.at({1,1});
    assert(phi.inputs.size()==1&&phi.inputs.begin()->first.kind==EdgeKind::Exceptional&&phi.inputs.begin()->second==*call.exceptional_output);
    auto tampered=graph;tampered.phis.at({1,1}).result=0;rejects([&]{verify_memory_graph(f,p,tampered);});
    rejects([&]{partitioned_memory_ssa(f,p,0);});
    auto invalid=p;invalid.may_touch[{0,4}]={0};rejects([&]{partitioned_memory_ssa(f,invalid);});
    auto e=analyze_effects(m);
    assert(e.transitive.at("memory").has(Effect::Atomic)&&e.transitive.at("memory").has(Effect::Write));
    assert(e.transitive.at("sum").has(Effect::Diverge)&&e.transitive.at("recurse").has(Effect::Diverge));
    assert(e.transitive.at("exception").has(Effect::Trap)&&e.transitive.at("exception").has(Effect::Throw));
    assert(e.transitive.at("caller").has(Effect::Write)&&e.assumed_externals.empty());
    auto assumed=analyze_effects(m,true);
    assert(assumed.transitive.at("caller").has(Effect::Read)&&!assumed.transitive.at("caller").has(Effect::Write));
    assert(assumed.assumed_externals.contains("opaque"));
}
static void serialization_and_rewrites(Module m){
    auto wire=module_wire(m);assert(wire.starts_with("WIR3 "));
    auto decoded=read_module(wire);assert(module_wire(decoded)==wire);
    assert(execute_integer(decoded,"sum",{BitValue::raw(5,8)}).value->bits==10);
    rejects([&]{read_module(wire,3);});
    rejects([&]{read_module(wire,1000000,wire.size()-1);});
    rejects([&]{read_module(wire+"extra");});
    rejects([&]{read_module(wire.substr(0,wire.size()-10));});
    auto before=execute_integer(m,"fold");assert(before.value->bits==5);
    auto unfinished=fold_integer_constants(m,"fold",0);assert(!unfinished.complete&&module_wire(m)==wire);
    auto report=fold_integer_constants(m,"fold");assert(report.complete&&report.folded==std::vector<Site>({{0,2}}));
    assert(execute_integer(m,"fold").value==before.value);
    const auto& def=m.functions.at("fold").function;
    assert(def.metadata.at({0,2}).file=="a.c"&&def.metadata.at({0,2}).provenance=="fixture"&&def.metadata.at({0,2}).overflow==Overflow::Mathematical);
    auto changed=module_wire(m);auto id=*def.body.block(0).instructions.back().arguments.begin();
    assert(!id.is_constant);auto first=*def.body.block(0).instructions.front().result;
    assert(replace_uses(m,"fold",id.value,first)==1&&execute_integer(m,"fold").value->bits==2);
    auto original=fixture();const auto& fold=original.functions.at("fold").function;
    auto x=*fold.body.block(0).instructions[0].result,r=*fold.body.block(0).instructions[2].result;
    rejects([&]{replace_uses(original,"fold",x,r);});assert(module_wire(original)==wire);
    (void)changed;
}
static void input_and_assumptions(){
    Module m;auto u=integer_type(8);
    FunctionBuilder b("input",{u,{},false});b.block();
    auto x=b.value(O::Input,u);
    auto flag=b.value(O::Eq,boolean_type(),{A::ref(x),A::constant(1)});
    b.emit({O::Assert,{}, {A::ref(flag)},{},{},{}});b.ret(A::ref(x));
    m.functions["input"]=b.finish();
    assert(execute_integer(m,"input").status==RunStatus::Unsupported);
    InterpreterOptions opts;opts.input=[](const InputRequest& r){assert(r.ordinal==0&&r.type==integer_type(8));return BitValue::raw(1,8);};
    opts.max_trace=2;auto yes=execute_integer(m,"input",{},opts);assert(yes.value->bits==1&&yes.trace.size()==2);
    opts.input=[](const InputRequest&){return BitValue::raw(0,8);};
    assert(execute_integer(m,"input",{},opts).status==RunStatus::AssertionFailed);
    m.functions.at("input").function.body.block(0).instructions[2].opcode=O::Assume;
    assert(execute_integer(m,"input",{},opts).status==RunStatus::Infeasible);
}
int main(){
    layouts();integer_reference();
    auto m=fixture();graphs_and_execution(m);memory_and_effects(m);serialization_and_rewrites(m);input_and_assumptions();
    std::cout<<"Wetstone strict semantic IR regressions passed\n";
}
