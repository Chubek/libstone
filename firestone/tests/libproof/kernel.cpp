#include "Test.hpp"
#include <type_traits>
static_assert(!std::is_default_constructible_v<Theorem>);
static_assert(!std::is_constructible_v<Theorem,Judgment,std::string,std::set<std::string>>);
static_assert(!std::is_default_constructible_v<Term>);

int main(){
    Theory t;Budget b;auto p=bvar("p"),q=bvar("q"),r=bvar("r"),f=Term::truth(false),truth=Term::truth(true);
    verified(t,{{Rule::Assume,{}, {p}},{Rule::ImpIntro,{0},{p}}},{{},implies(p,p)});
    verified(t,{{Rule::Assume,{}, {p}},{Rule::Weaken,{0},{q}}},{{p,q},p});
    verified(t,{{Rule::Truth}},{{},truth});
    verified(t,{{Rule::Assume,{}, {f}},{Rule::FalseElim,{0},{p}}},{{f},p});
    auto pq=implies(p,q);
    verified(t,{{Rule::Assume,{}, {pq}},{Rule::Assume,{}, {p}},{Rule::ImpElim,{0,1}}},{{p,pq},q});
    rejects(t,{{Rule::Assume,{}, {pq}},{Rule::Assume,{}, {r}},{Rule::ImpElim,{0,1}}},{{pq,r},q});
    auto pandq=conjunction(p,q);
    verified(t,{{Rule::Assume,{}, {p}},{Rule::Assume,{}, {q}},{Rule::AndIntro,{0,1}}},{{p,q},pandq});
    verified(t,{{Rule::Assume,{}, {pandq}},{Rule::AndLeft,{0}}},{{pandq},p});
    verified(t,{{Rule::Assume,{}, {pandq}},{Rule::AndRight,{0}}},{{pandq},q});
    auto porq=disjunction(p,q);
    verified(t,{{Rule::Assume,{}, {p}},{Rule::OrLeft,{0},{q}}},{{p},porq});
    verified(t,{{Rule::Assume,{}, {q}},{Rule::OrRight,{0},{p}}},{{q},porq});
    verified(t,{{Rule::Assume,{}, {porq}},{Rule::Assume,{}, {p}},{Rule::OrLeft,{1},{q}},
                {Rule::Assume,{}, {q}},{Rule::OrRight,{3},{p}},{Rule::OrElim,{0,2,4}}},{{porq},porq});
    auto np=negate(p);
    verified(t,{{Rule::Assume,{}, {np}},{Rule::Assume,{}, {p}},{Rule::NotElim,{0,1}},{Rule::NotIntro,{2},{p}}},{{np},np});
    verified(t,{{Rule::ExcludedMiddle,{}, {p}}},{{},disjunction(p,np)});
    rejects(Theory(Logic::IntuitionisticHOL),{{Rule::ExcludedMiddle,{}, {p}}},{{},disjunction(p,np)});
    Policy no_classical;no_classical.allow_classical=false;
    rejects(t,{{Rule::ExcludedMiddle,{}, {p}}},{{},disjunction(p,np)},no_classical);
    auto x=ivar("x"),y=ivar("y"),z=ivar("z"),xy=equal(x,y),yz=equal(y,z),xz=equal(x,z);
    verified(t,{{Rule::Refl,{}, {x}}},{{},equal(x,x)});
    verified(t,{{Rule::Assume,{}, {xy}},{Rule::Sym,{0}}},{{xy},equal(y,x)});
    verified(t,{{Rule::Assume,{}, {xy}},{Rule::Assume,{}, {yz}},{Rule::Trans,{0,1}}},{{xy,yz},xz});
    rejects(t,{{Rule::Assume,{}, {xy}},{Rule::Assume,{}, {xz}},{Rule::Trans,{0,1}}},{{xy,xz},xz});
    auto ft=Type::arrow(Type::integer(),Type::boolean());auto F=Term::free("F",ft),G=Term::free("G",ft);
    auto fg=equal(F,G),fx=apply(F,x),gy=apply(G,y),gx=apply(G,x);
    verified(t,{{Rule::Assume,{}, {fg}},{Rule::Assume,{}, {xy}},{Rule::AppCong,{0,1}}},{{fg,xy},equal(fx,gy)});
    auto lx=lambda(x,x,b);
    verified(t,{{Rule::Refl,{}, {x}},{Rule::AbsCong,{0},{x}}},{{},equal(lx,lx)});
    rejects(t,{{Rule::Assume,{}, {xy}},{Rule::AbsCong,{0},{x}}},{{xy},equal(lx,lambda(x,y,b))});
    auto bool_eq=equal(p,q);
    verified(t,{{Rule::Assume,{}, {bool_eq}},{Rule::Assume,{}, {p}},{Rule::EqMp,{0,1}}},{{bool_eq,p},q});
    auto pred=lambda(x,apply(F,x),b),fy=apply(F,y);
    verified(t,{{Rule::Assume,{}, {xy}},{Rule::Assume,{}, {fx}},{Rule::EqSubst,{0,1},{pred}}},{{xy,fx},fy});
    auto sx=binary(Op::Add,x,integer(1)),sy=binary(Op::Add,y,integer(1));
    verified(t,{{Rule::Assume,{}, {xy}},{Rule::Refl,{}, {integer(1)}},{Rule::Congruence,{0,1},{sx,sy}}},{{xy},equal(sx,sy)});
    rejects(t,{{Rule::Assume,{}, {xy}},{Rule::Refl,{}, {integer(0)}},{Rule::Congruence,{0,1},{sx,sy}}},{{xy},equal(sx,sy)});
    auto redex=apply(lx,y);
    verified(t,{{Rule::Beta,{}, {redex}}},{{},equal(redex,y)});
    verified(t,{{Rule::Eta,{}, {x,F}}},{{},equal(pred,F)});
    rejects(t,{{Rule::Eta,{}, {x,lambda(y,x,b)}}},{{},equal(lambda(x,apply(lambda(y,x,b),x),b),lambda(y,x,b))});
    verified(t,{{Rule::Convert,{}, {redex,y}}},{{},equal(redex,y)});
    auto reflall=forall(x,equal(x,x),b);
    verified(t,{{Rule::Refl,{}, {x}},{Rule::ForallIntro,{0},{x}}},{{},reflall});
    verified(t,{{Rule::Assume,{}, {reflall}},{Rule::ForallElim,{0},{y}}},{{reflall},equal(y,y)});
    rejects(t,{{Rule::Assume,{}, {fx}},{Rule::ForallIntro,{0},{x}}},{{fx},forall(x,fx,b)});
    auto existential=exists(x,fx,b);
    verified(t,{{Rule::Assume,{}, {fy}},{Rule::ExistsIntro,{0},{existential,y}}},{{fy},existential});
    auto witness_case=implies(fx,p);
    // A genuine existential elimination where the branch derives P using a universal premise.
    auto all=forall(x,witness_case,b);
    verified(t,{{Rule::Assume,{}, {existential}},{Rule::Assume,{}, {all}},{Rule::ForallElim,{1},{x}},
                {Rule::Assume,{}, {fx}},{Rule::ImpElim,{2,3}},{Rule::ExistsElim,{0,4},{x}}},{{existential,all},p});
    rejects(t,{{Rule::Assume,{}, {existential}},{Rule::Assume,{}, {fx}},{Rule::ExistsElim,{0,1},{x}}},{{existential},fx});
    verified(t,{{Rule::Assume,{}, {fx}},{Rule::Substitute,{0},{x,y}}},{{fy},fy});
    auto eqfg=forall(x,equal(fx,gx),b);
    verified(t,{{Rule::Assume,{}, {eqfg}},{Rule::FunExt,{0},{x,F,G}}},{{eqfg},fg});
    auto qp=implies(q,p);
    verified(t,{{Rule::Assume,{}, {pq}},{Rule::Assume,{}, {qp}},{Rule::BoolExt,{0,1}}},{{pq,qp},bool_eq});
    auto quantified=forall(x,fx,b);
    verified(t,{{Rule::Refl,{}, {fx}},{Rule::QuantCong,{0},{x,quantified,quantified}}},{{},equal(quantified,quantified)});
    // Capture-avoidance under a nested binder; alpha-equivalent terms use the same key.
    auto nested=lambda(x,lambda(y,x,b),b);
    auto subst=instantiate(nested,y,b);CHECK(subst==lambda(z,y,b));
    CHECK(lambda(x,x,b)==lambda(z,z,b));
    throws_error([&]{t.validate(Term::bound(0,Type::boolean()),b);});
    throws_error([&]{t.validate(Term::bind(Op::Lambda,Type::integer(),Term::bound(0,Type::boolean())),b);});
    throws_error([&]{(void)equal(x,p);});
    auto n=nvar("n"),predicate=lambda(n,equal(n,n),b),s=unary(Op::Succ,n);
    auto step=forall(n,implies(equal(n,n),equal(s,s)),b);
    auto base=equal(natural(0),natural(0));
    verified(t,{{Rule::Refl,{}, {natural(0)}},{Rule::Refl,{}, {s}},{Rule::ImpIntro,{1},{equal(n,n)}},
                {Rule::ForallIntro,{2},{n}},{Rule::NatInduction,{0,3},{predicate,n}}},{{},forall(n,equal(n,n),b)});
    CHECK(step.op()==Op::Forall&&base.op()==Op::Equal);
    auto ty=t.with_sort("Obj").with_constant("c",Type::named("Obj")).with_definition("identity",lx)
        .with_definition("id2",Term::constant("identity",lx.type())).with_axiom("A",truth);
    auto ident=Term::constant("identity",lx.type());
    verified(ty,{{Rule::Definition,{},{},"identity"}},{{},equal(ident,lx)});
    verified(ty,{{Rule::Convert,{}, {apply(ident,x),x}}},{{},equal(apply(ident,x),x)});
    rejects(ty,{{Rule::Axiom,{},{},"A"}},{{},truth});
    Policy allows;allows.allowed_axioms.insert("A");
    auto theorem=verified(ty,{{Rule::Axiom,{},{},"A"},{Rule::ImpIntro,{0},{truth}}},{{},implies(truth,truth)},allows);
    CHECK(theorem.status()==Status::AxiomDependent&&theorem.dependencies()==std::set<std::string>{"A"});
    CHECK(deserialize_theory(serialize_theory(ty)).identity()==ty.identity());
    throws_error([&]{(void)t.with_definition("recursive",Term::constant("recursive",Type::boolean()));});
    throws_error([&]{(void)t.with_definition("open",p);});
    throws_error([&]{(void)t.with_axiom("open",p);});
    auto cert=make_cert(t,{{Rule::Assume,{}, {p}},{Rule::ImpIntro,{0},{p}}},{{},implies(p,p)});
    CHECK(!Kernel().check(ty,cert));
    auto wrong=cert;wrong.claim.conclusion=q;CHECK(!Kernel().check(t,wrong));
    wrong=cert;wrong.nodes[1].premises={1};CHECK(!Kernel().check(t,wrong));
    wrong=cert;wrong.nodes[0].name="unused";CHECK(!Kernel().check(t,wrong));
    wrong=cert;wrong.nodes.push_back({Rule::Truth});CHECK(!Kernel().check(t,wrong));
    wrong=cert;wrong.version=2;CHECK(!Kernel().check(t,wrong));
    Limits low;low.steps=1;CHECK(Kernel().check(t,cert,{},low).diagnostic.status==Status::ResourceLimit);
    // In-memory certificates must respect byte limits too, not only deserialized input.
    auto large=Term::free(std::string(200,'a'),Type::boolean());
    auto large_cert=make_cert(t,{{Rule::Assume,{}, {large}}},{{large},large});
    Limits small_bytes;small_bytes.bytes=128;
    CHECK(Kernel().check(t,large_cert,{},small_bytes).diagnostic.status==Status::ResourceLimit);
    auto long_sort=Theory().with_sort(std::string(200,'s'));
    auto large_type=Type::named(std::string(200,'s'));
    Budget small_budget(small_bytes);
    bool type_limited=false;
    try { long_sort.validate_type(large_type,small_budget); }
    catch(const Error& e) { type_limited=e.status()==Status::ResourceLimit; }
    CHECK(type_limited);
    const auto bytes=serialize(cert);
    for(std::size_t nbytes=0;nbytes<bytes.size();++nbytes)CHECK(!check_serialized(t,std::string_view(bytes).substr(0,nbytes)));
    CHECK(!check_serialized(t,bytes+"junk"));
    std::cout<<"HOL primitive rules, adversarial replay, scope, provenance and serialization passed\n";
}
