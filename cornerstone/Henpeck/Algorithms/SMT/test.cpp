#include "SMT.hpp"
#include <iostream>
#include <random>
#include <stdexcept>
namespace s=henpeck::algorithms::smt;
namespace fp=Firestone::proof;
static void check(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
static fp::Term le(fp::Term a,fp::Term b){return fp::binary(fp::Op::Le,a,b);}
static fp::Term lt(fp::Term a,fp::Term b){return fp::binary(fp::Op::Lt,a,b);}
static fp::Term or_(fp::Term a,fp::Term b){return fp::disjunction(a,b);}
int main(){
    fp::Theory theory;fp::Limits caps;caps.steps=12000000;
    s::Options options;options.theory_steps=1000000;
    auto prover=s::Solver(options);
    unsigned count=0,total_lemmas=0;
    auto expect=[&](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& policy=fp::Policy{},bool require_learning=true){
        auto r=prover.solve(t,j,policy,caps);
        if(!r.certificate)std::cerr<<"status "<<static_cast<int>(r.status)<<": "<<r.diagnostic<<" rounds "<<r.stats.rounds<<'\n';
        check(bool(r.certificate),"SMT proof absent");
        auto checked=fp::Kernel().check(t,*r.certificate,policy,caps);
        check(bool(checked),"SMT proof replay");
        check(r.certificate->claim==j,"exact SMT claim");
        if(require_learning)check(r.stats.theory_lemmas>0,"expected lazy learned theory lemma");
        total_lemmas+=static_cast<unsigned>(r.stats.theory_lemmas);
        ++count;return r;
    };
    auto x=fp::Term::free("x",fp::Type::integer());
    auto y=fp::Term::free("y",fp::Type::integer());
    auto z=fp::Term::free("z",fp::Type::integer());
    auto p=fp::Term::free("p",fp::Type::boolean());
    expect(theory,{{p},p},{},false);
    auto a=le(x,fp::integer(4)),b=lt(fp::integer(4),x);
    expect(theory,{{a,b},fp::Term::truth(false)});
    expect(theory,{{or_(a,p),or_(b,p)},p});
    expect(theory,{{le(x,y),le(y,z)},le(x,z)});
    auto both=fp::conjunction(a,b);
    auto c=le(y,fp::integer(1)),d=lt(fp::integer(1),y);
    auto multi=expect(theory,{{or_(both,fp::conjunction(c,d))},fp::Term::truth(false)});
    check(multi.stats.theory_lemmas>1,"SMT lazy refinement did not exercise multiple conflicts");
    // EUF and congruence of curried functions.
    auto f=fp::Term::free("f",fp::Type::arrow(x.type(),x.type()));
    auto fx=fp::apply(f,x),fy=fp::apply(f,y);
    expect(theory,{{fp::equal(x,y)},fp::equal(fx,fy)});
    // EUF -> arithmetic exchange communicates a proved integer equality.
    expect(theory,{{fp::equal(x,y),le(fx,fp::integer(0)),lt(fp::integer(0),fy)},fp::Term::truth(false)});
    auto pred=fp::Term::free("P",fp::Type::arrow(x.type(),fp::Type::boolean()));
    expect(theory,{{fp::equal(x,y),fp::apply(pred,x)},fp::apply(pred,y)});
    // Bitvectors and propositional cases; non-tautological opaque equalities
    // are linked by the bitblast theory plugin.
    auto bv=fp::Term::free("bv",fp::Type::bits(4));
    auto xor_=fp::binary(fp::Op::BvXor,bv,bv);
    expect(theory,{{},fp::equal(xor_,fp::bits(0,4))});
    auto bit_goal=fp::equal(fp::binary(fp::Op::Add,bv,fp::bits(1,4)),bv);
    auto bit_unsat=prover.solve(theory,{{},bit_goal},{},caps);
    check(!bit_unsat.certificate&&bit_unsat.status==fp::Status::Counterexample,"concrete bitvector counterexample");
    // Explicit order-complement and antisymmetry schemas let negative
    // affine constraints and LIA-generated equalities participate in EUF.
    s::IntegerOrderSignature order{"integers"};
    auto with_order=order.extend(theory);
    s::Options oo=options;oo.integer_order=order;s::Solver op(oo);
    fp::Policy order_policy;for(auto law:{s::IntegerOrderSignature::Law::NotLe,s::IntegerOrderSignature::Law::NotLt,s::IntegerOrderSignature::Law::Antisymmetry})
        order_policy.allowed_axioms.insert(order.name(law));
    const std::vector<fp::Judgment> ordered_goals{
        {{fp::negate(le(x,y)),fp::negate(lt(y,x))},fp::Term::truth(false)},
        {{le(x,y),le(y,x)},fp::equal(fx,fy)}
    };
    for(const auto& g:ordered_goals){
        auto r=op.solve(with_order,g,order_policy,caps);
        if(!r.certificate)std::cerr<<"order: "<<r.diagnostic<<'\n';
        check(r.certificate&&r.status==fp::Status::AxiomDependent,"order/theory exchange evidence");
        check(bool(fp::Kernel().check(with_order,*r.certificate,order_policy,caps)),"order replay");
        check(!fp::Kernel().check(with_order,*r.certificate,{},caps),"order axiom denial");
        ++count;
    }
    // Opaque arithmetic SAT assignments do not constitute a real HOL model.
    auto unknown=prover.solve(theory,{{},le(x,fp::integer(3))},{},caps);
    check(!unknown.certificate&&unknown.status!=fp::Status::Counterexample,"unverified integer model reported");
    // Explicit, named read-over-write schemas, exact provenance and policy.
    s::ArraySignature arrays{"array",fp::Type::integer(),fp::Type::integer()};
    auto with_arrays=arrays.extend(theory);
    s::Options ao=options;ao.arrays.push_back(arrays);
    s::Solver ap(ao);
    fp::Policy allowed;allowed.allowed_axioms.insert(arrays.same_name());allowed.allowed_axioms.insert(arrays.different_name());
    auto store=fp::Term::free("A",arrays.array_type()),i=fp::Term::free("i",arrays.index),j=fp::Term::free("j",arrays.index),v=fp::Term::free("v",arrays.element);
    auto updated=arrays.store(store,i,v);
    auto same_goal=fp::Judgment{{},fp::equal(arrays.read(updated,i),v)};
    auto different=fp::Judgment{{fp::negate(fp::equal(i,j))},fp::equal(arrays.read(updated,j),arrays.read(store,j))};
    for(const auto& g:{same_goal,different,fp::Judgment{{fp::equal(i,j)},fp::equal(arrays.read(updated,j),v)}}){
        auto r=ap.solve(with_arrays,g,allowed,caps);
        if(!r.certificate)std::cerr<<"array: "<<r.diagnostic<<'\n';
        check(r.certificate&&r.status==fp::Status::AxiomDependent,"array evidence/provenance");
        auto checked=fp::Kernel().check(with_arrays,*r.certificate,allowed,caps);
        check(checked&&checked.theorem->status()==fp::Status::AxiomDependent,"array replay and dependencies");
        check(!fp::Kernel().check(with_arrays,*r.certificate,{},caps),"array axiom policy bypass");
        ++count;
    }
    auto denied=ap.solve(with_arrays,same_goal,{},caps);
    check(!denied.certificate,"array theorem without declared axiom permission");
    // Arithmetic exchange involving a read-over-write equality.
    auto array_arith=ap.solve(with_arrays,{{le(v,fp::integer(0)),lt(fp::integer(0),arrays.read(updated,i))},fp::Term::truth(false)},allowed,caps);
    check(array_arith.certificate&&fp::Kernel().check(with_arrays,*array_arith.certificate,allowed,caps),"array/LIA combination");
    ++count;
    // Adversarial plugin returns a false certificate for a satisfiable trail.
    s::Solver forged(options);
    forged.add_provider("forger",[](const fp::Theory& t,const fp::Context& c,const fp::Policy&,fp::Limits l){
        fp::Judgment j{c,fp::Term::truth(false)};
        return std::optional<fp::Certificate>(fp::certificate(t,{{fp::Rule::Truth}},0,j,l));
    });
    check(!forged.solve(theory,{{},p},{},caps).certificate,"forged theory plugin admitted");
    auto tiny=caps;tiny.steps=1;
    check(prover.solve(theory,{{a,b},fp::Term::truth(false)},{},tiny).status==fp::Status::ResourceLimit,"resource status");
    // A finite exhaustive oracle on small independent generated arithmetic
    // contradictions: interval upper/lower bounds with conflicting endpoints.
    std::mt19937 rng(9811);
    for(unsigned n=0;n<40;++n){
        int k=static_cast<int>(rng()%31)-15,d=1+static_cast<int>(rng()%5);
        auto low=le(fp::integer(k+d),x),high=le(x,fp::integer(k));
        for(int val=-25;val<=25;++val)check(!(k+d<=val&&val<=k),"independent interval contradiction");
        expect(theory,{{or_(low,p),or_(high,p)},p});
    }
    std::cout<<count<<" checked SMT cases; "<<total_lemmas<<" lazy theory lemmas\n";
}
