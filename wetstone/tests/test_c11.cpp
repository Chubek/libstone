#include "concurrency/MemoryModel.hpp"
#include "semantic-ir/TypedWire.hpp"
#include <cassert>
#include <iostream>
using namespace wetstone::concurrency::model;
using K=Kind;using O=Order;using V=ValueExpr;using Op=ValueOp;
static bool exists(const Result& r,const std::function<bool(const Execution&)>& f){
    assert(r.complete);return std::any_of(r.executions.begin(),r.executions.end(),f);
}
static V eq(EventId read,Word value){return V::binary(Op::Eq,V::read(read),V::constant(value));}
static void consume(){
    Program p{{{0,"data",K::PlainWrite,O::None,42},{0,"flag",K::AtomicWrite,O::Release,1},
        {1,"flag",K::AtomicRead,O::Consume},{1,"data",K::PlainRead,O::None}},{{"data",0},{"flag",0}}};
    // Merely sequencing a plain load after consume does not publish data.
    auto independent=enumerate(p);
    assert(exists(independent,[](const auto& w){return w.observations.at(2)==1&&w.races.contains({0,3})&&
        w.dependency_ordered_before.contains({1,2})&&!w.happens_before.contains({0,3});}));
    p.carries_dependency={{2,3}};
    auto dependent=enumerate(p);
    assert(exists(dependent,[](const auto& w){return w.observations.at(2)==1&&!w.undefined_behavior()&&w.observations.at(3)==42;}));
    for(auto& w:dependent.executions)if(w.observations.at(2)==1)assert(w.races.empty());
    // Address dependence carries the dependency automatically; kill_dependency
    // and a control predicate don't.
    p.carries_dependency.clear();p.initial["dummy"]=0;
    p.events[3].object="";p.events[3].address_choices={"dummy","data"};
    p.events[3].address_expr=V::read(2);
    assert(exists(enumerate(p),[](const auto& w){return w.locations.at(3)=="data"&&!w.undefined_behavior()&&w.observations.at(3)==42;}));
    p.events[3].address_expr=V::unary(Op::KillDependency,V::read(2));
    assert(exists(enumerate(p),[](const auto& w){return w.locations.at(3)=="data"&&w.undefined_behavior();}));
    p.events[3].address_expr=V::select(eq(2,1),V::constant(1),V::constant(0));
    assert(exists(enumerate(p),[](const auto& w){return w.locations.at(3)=="data"&&w.undefined_behavior();}));
    // A consume thread fence has acquire-fence semantics in C11.
    Program f{{{0,"data",K::PlainWrite,O::None,77},{0,"flag",K::AtomicWrite,O::Release,1},
        {1,"flag",K::AtomicRead,O::Relaxed},{1,"",K::Fence,O::Consume},
        {1,"data",K::PlainRead,O::None}},{{"data",0},{"flag",0}}};
    assert(exists(enumerate(f),[](const auto& w){return w.observations.at(2)==1&&w.observations.at(4)==77&&!w.undefined_behavior();}));
}
static void values(){
    // Load buffering with a constant seed is admitted, mutual value or
    // control cycles cannot manufacture values.
    Program p{{{0,"y",K::AtomicRead,O::Relaxed},{0,"x",K::AtomicWrite,O::Relaxed},
        {1,"x",K::AtomicRead,O::Relaxed},{1,"y",K::AtomicWrite,O::Relaxed,42}},{{"x",0},{"y",0}}};
    p.events[1].value_expr=V::read(0);
    assert(exists(enumerate(p),[](const auto& w){return w.observations.at(0)==42&&w.observations.at(2)==42&&w.written_values.at(1)==42;}));
    p.events[3].value_expr=V::read(2);
    auto cyclic=enumerate(p);assert(cyclic.complete&&!cyclic.executions.empty());
    for(const auto& w:cyclic.executions)assert(w.observations.at(0)==0&&w.observations.at(2)==0);
    p.events[1].value_expr.reset();p.events[3].value_expr.reset();
    p.events[1].value=1;p.events[3].value=1;
    p.events[1].guard=eq(0,1);p.events[3].guard=eq(2,1);
    auto guarded=enumerate(p);assert(guarded.complete&&guarded.executions.size()==1);
    assert(!guarded.executions[0].active_events.contains(1)&&!guarded.executions[0].active_events.contains(3));
    // RMW arithmetic is modular at the declared object width.
    Program fetch{{{0,"x",K::AtomicFetchAdd,O::AcqRel,2},{1,"x",K::AtomicFetchXor,O::Relaxed,3}},{{"x",255}}};
    fetch.widths["x"]=8;
    auto r=enumerate(fetch);assert(r.complete&&r.executions.size()==2);
    for(const auto& w:r.executions){
        Word old=255;
        for(auto event:w.modification_order.at("x")){
            assert(w.observations.at(event)==old);
            old=event==0?(old+2)%256:old^3;
            assert(w.written_values.at(event)==old);
        }
    }
    // A CAS may compute its expected/desired operands and drive a branch.
    Program cas{{{0,"x",K::AtomicRead,O::Relaxed},{0,"x",K::AtomicCompareExchange,O::AcqRel,0,0,O::Acquire},
        {0,"y",K::AtomicWrite,O::Relaxed,1}},{{"x",5},{"y",0}}};
    cas.events[1].expected_expr=V::read(0);
    cas.events[1].value_expr=V::binary(Op::Add,V::read(0),V::constant(1));
    cas.events[2].guard=V::cas(1);
    auto c=enumerate(cas);assert(c.complete&&c.executions.size()==1);
    assert(c.executions[0].compare_exchange_success.at(1)&&c.executions[0].written_values.at(1)==6&&c.executions[0].active_events.contains(2));
}
static void release_sequences(){
    Program p{{{0,"data",K::PlainWrite,O::None,18},{0,"x",K::AtomicWrite,O::Release,1},
        {1,"x",K::AtomicFetchAdd,O::Relaxed,1},{2,"x",K::AtomicRead,O::Acquire},{2,"data",K::PlainRead,O::None}},{{"data",0},{"x",0}}};
    auto r=enumerate(p);
    assert(exists(r,[](const auto& w){return w.observations.at(3)==2&&!w.undefined_behavior()&&w.observations.at(4)==18;}));
    for(auto& w:r.executions)if(w.observations.at(3)==2)assert(w.synchronizes_with.contains({1,3}));
}
static void sc_rules(){
    // C11 allows a weak source earlier in MO than the last SC write
    // when it is not happens-before that SC write. The y read forces S.
    Program p{{{0,"x",K::AtomicWrite,O::Relaxed,1},
        {1,"x",K::AtomicWrite,O::SeqCst,2},{1,"y",K::AtomicRead,O::SeqCst},
        {2,"y",K::AtomicWrite,O::SeqCst,1},{2,"x",K::AtomicRead,O::SeqCst}},{{"x",0},{"y",0}}};
    auto r=enumerate(p);
    assert(exists(r,[](const auto& w){return w.observations.at(2)==0&&w.observations.at(4)==1&&
        w.modification_order.at("x")==std::vector<EventId>{0,1}&&
        w.sequential_order==std::vector<EventId>{1,2,3,4};}));
    for(auto& w:r.executions)if(w.observations.at(2)==0)assert(w.observations.at(4)!=0);
    // Same-thread SC fences prohibit the zero-zero store-buffering outcome.
    Program sb{{{0,"x",K::AtomicWrite,O::Relaxed,1},{0,"",K::Fence,O::SeqCst},{0,"y",K::AtomicRead,O::Relaxed},
        {1,"y",K::AtomicWrite,O::Relaxed,1},{1,"",K::Fence,O::SeqCst},{1,"x",K::AtomicRead,O::Relaxed}},{{"x",0},{"y",0}}};
    auto f=enumerate(sb);assert(f.complete&&!f.executions.empty());
    for(auto& w:f.executions)assert(w.observations.at(2)||w.observations.at(5));
    assert(!enumerate(sb,1).complete);
}
static void synchronization(){
    Program mutexes{{{0,"m",K::MutexLock},{0,"x",K::PlainWrite,O::None,9},{0,"m",K::MutexUnlock},
        {1,"m",K::MutexLock},{1,"x",K::PlainRead},{1,"m",K::MutexUnlock}},{{"x",0}}};
    auto r=enumerate(mutexes);assert(r.complete&&r.executions.size()==2);
    for(auto& w:r.executions){
        assert(!w.undefined_behavior());
        if(w.mutex_order.at("m").front()==0)assert(w.observations.at(4)==9&&w.synchronizes_with.contains({2,3}));
        else assert(w.observations.at(4)==0&&w.synchronizes_with.contains({5,0}));
    }
    Program join{{{0,"x",K::PlainWrite,O::None,12},{0,"",K::Evaluation},{1,"",K::Evaluation},{1,"x",K::PlainRead}},{{"x",0}}};
    join.library_synchronizes_with={{1,2}};
    auto j=enumerate(join);assert(j.complete&&j.executions.size()==1&&!j.executions[0].undefined_behavior()&&j.executions[0].observations.at(3)==12);
    Program lifecycle{{{0,"x",K::PlainWrite,O::None,19},{0,"",K::ThreadCreate},
        {1,"x",K::PlainRead},{1,"x",K::PlainWrite,O::None,20},
        {0,"",K::ThreadJoin},{0,"x",K::PlainRead}},{{"x",0}}};
    lifecycle.events[1].peer_thread=1;lifecycle.events[4].peer_thread=1;
    auto l=enumerate(lifecycle);assert(l.complete&&l.executions.size()==1);
    assert(l.executions[0].observations.at(2)==19&&l.executions[0].observations.at(5)==20&&!l.executions[0].undefined_behavior());
    Program trylock{{{0,"m",K::MutexTryLock},{0,"x",K::PlainWrite,O::None,4},{0,"m",K::MutexUnlock}},{{"x",0}}};
    trylock.events[1].guard=V::trylock(0);trylock.events[2].guard=V::trylock(0);
    auto tr=enumerate(trylock);assert(tr.complete&&tr.executions.size()==2);
    for(const auto& w:tr.executions)assert(w.active_events.contains(1)==w.trylock_success.at(0));
    Program aliases{{{0,"x",K::PlainWrite,O::None,6},{1,"alias",K::PlainRead}},{{"x",0}}};
    aliases.aliases["alias"]="x";
    assert(exists(enumerate(aliases),[](const auto& w){return w.races.contains({0,1})&&w.locations.at(1)=="x";}));
    Program unsequenced{{{0,"x",K::PlainWrite,O::None,1},{0,"x",K::PlainRead}},{{"x",0}}};
    unsequenced.sequenced_before=Relation{};
    assert(exists(enumerate(unsequenced),[](const auto& w){return w.unsequenced_conflicts.contains({0,1})&&w.undefined_behavior();}));
}
static void sc_differential(){
    // Exhaustively compare the set of defined observations in small all-SC
    // programs against a separate, ordinary interleaving interpreter.
    // Includes same-location coherence, cross-location stores and RMWs.
    for(unsigned mask=0;mask<64;++mask){
        Program p;p.initial={{"x",0},{"y",0}};
        for(unsigned t=0;t<2;++t)for(unsigned j=0;j<2;++j){
            unsigned index=t*2+j;bool store=bool(mask&(1u<<index));
            std::string object=((mask>>(4+t))&1u)?(j?"x":"y"):(j?"y":"x");
            Kind kind=store?(j?K::AtomicFetchAdd:K::AtomicWrite):K::AtomicRead;
            p.events.push_back({t,object,kind,O::SeqCst,static_cast<Word>(index+1)});
        }
        using Obs=std::map<EventId,Word>;std::set<Obs> expected,actual;
        std::function<void(unsigned,unsigned,std::map<std::string,Word>,Obs)> interpret=
            [&](unsigned a,unsigned b,std::map<std::string,Word> mem,Obs observed){
                if(a==2&&b==2){expected.insert(std::move(observed));return;}
                for(unsigned t=0;t<2;++t){
                    unsigned pc=t?b:a;if(pc==2)continue;
                    EventId id=t*2+pc;const auto& e=p.events[id];auto m=mem;auto o=observed;
                    if(read(e))o[id]=m[e.object];
                    if(e.kind==K::AtomicWrite)m[e.object]=e.value;
                    if(e.kind==K::AtomicFetchAdd)m[e.object]+=e.value;
                    interpret(a+(t==0),b+(t==1),std::move(m),std::move(o));
                }
            };
        interpret(0,0,p.initial,{});
        auto r=enumerate(p);assert(r.complete);
        for(const auto& w:r.executions)actual.insert(w.observations);
        assert(expected==actual);
    }
}
static void codec(){
    using namespace wetstone;
    ir::Function f{"consume",0,{},{{0,{{ir::Opcode::Return,{},{}}}}}};
    auto t=semantic::lift(f);t.metadata[{0,0}].atomic=O::Consume;
    assert(semantic::read_typed(semantic::typed_wire(t)).metadata.at({0,0}).atomic==O::Consume);
    // Previous numerical WIR2 ordering identifiers are unchanged.
    static_assert(static_cast<unsigned>(O::SeqCst)==5);
}
int main(){consume();values();release_sequences();sc_rules();synchronization();sc_differential();codec();
    std::cout<<"Wetstone C11 memory-model regressions passed\n";
}
