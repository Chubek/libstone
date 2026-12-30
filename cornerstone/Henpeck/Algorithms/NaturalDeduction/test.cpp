#include "NaturalDeduction.hpp"
#include <iostream>
using namespace henpeck::algorithms::natural_deduction;
static unsigned checks=0;
#define CHECK(x) do{++checks;if(!(x)){std::cerr<<"failed: "<<#x<<" line "<<__LINE__<<"\n";return 1;}}while(false)
template<class F>static bool rejects(F f){try{f();}catch(const fp::Error&){return true;}return false;}
template<class F>static bool hits_limit(F f){
    try{f();}catch(const fp::Error& e){return e.status()==fp::Status::ResourceLimit;}return false;
}
int main(){
    auto t=fp::Theory{};
    auto p=fp::Term::free("p",fp::Type::boolean()),q=fp::Term::free("q",fp::Type::boolean());
    auto n=fp::Term::free("n",fp::Type::natural());
    Arena a(t);
    auto h=a.assume(p),k=a.assume(q);
    auto pair=a.and_intro(h,k);
    CHECK(a.judgment(pair)==(fp::Judgment{{p,q},fp::conjunction(p,q)}));
    auto qi=a.and_elim(pair,false);
    auto intro=a.imp_intro(qi,p);
    CHECK(a.judgment(intro)==(fp::Judgment{{q},fp::implies(p,q)}));
    auto use=a.imp_elim(intro,h);
    CHECK(a.judgment(use)==(fp::Judgment{{p,q},q}));
    auto id=a.imp_intro(h,p);
    CHECK(fp::Kernel().check(t,a.certificate(id)));
    CHECK(a.certificate(id).nodes.size()==2);
    auto before=a.node_count();CHECK(rejects([&]{a.imp_elim(id,k);}));
    CHECK(a.node_count()==before);
    CHECK(rejects([&]{a.derive({fp::Rule::Truth},{{},fp::Term::truth(false)});}));
    CHECK(a.node_count()==before);
    CHECK(rejects([&]{a.weaken(h,{});}));
    auto orp=a.or_intro(h,q,true);
    auto left=a.or_intro(h,p,false),right=a.or_intro(k,p,true);
    // Construct p\/p in both branches of a separate identical disjunction.
    auto pp=a.or_intro(h,p,true);
    auto eliminated=a.or_elim(pp,left,left);
    CHECK(fp::Kernel().check(t,a.certificate(eliminated)));
    CHECK(rejects([&]{a.or_elim(orp,left,right);}));
    auto eq=a.refl(n);auto all=a.forall_intro(eq,n);
    auto inst=a.forall_elim(all,fp::natural(42));
    CHECK(a.judgment(inst).conclusion==fp::equal(fp::natural(42),fp::natural(42)));
    auto ex=fp::Term::bind(fp::Op::Exists,fp::Type::natural(),fp::equal(fp::Term::bound(0,fp::Type::natural()),fp::Term::bound(0,fp::Type::natural())));
    auto witness=a.exists_intro(eq,ex,n);
    auto branch=a.weaken(a.truth(),{fp::equal(n,n)});
    CHECK(a.judgment(a.exists_elim(witness,branch,n)).conclusion==fp::Term::truth(true));
    CHECK(rejects([&]{a.exists_elim(witness,eq,n);}));
    CHECK(rejects([&]{a.forall_intro(a.assume(fp::equal(n,n)),n);}));
    auto saved=a.certificate(id);Arena b(t);
    CHECK(b.import(saved,saved.claim)==saved.root);
    CHECK(rejects([&]{b.import(saved,{{},p});}));
    auto forged=saved;forged.claim={{},fp::Term::truth(false)};
    CHECK(rejects([&]{b.import(forged,forged.claim);}));
    auto with=t.with_axiom("A",p.op()==fp::Op::Free?fp::Term::truth(false):p);
    Arena denied(with);CHECK(rejects([&]{denied.axiom("A");}));
    Arena permitted(with,fp::Policy{{"A"},true});
    auto ax=permitted.axiom("A");auto cert=permitted.certificate(ax);
    CHECK(fp::Kernel().check(with,cert,fp::Policy{{"A"},true}).theorem->status()==fp::Status::AxiomDependent);
    Arena ih{fp::Theory(fp::Logic::IntuitionisticHOL)};CHECK(rejects([&]{ih.excluded_middle(p);}));
    CHECK(fp::Kernel().check(t,a.certificate(a.excluded_middle(p))));
    fp::Limits small;small.nodes=1;Arena limited(t,{},small);limited.assume(p);
    CHECK(rejects([&]{limited.assume(q);}));
    // Compare closed proof identities independent of irrelevant arena history.
    Arena c(t);auto cp=c.assume(p),ci=c.imp_intro(cp,p);
    CHECK(fp::serialize(c.certificate(ci))==fp::serialize(saved));

    Arena cuts(t);
    auto lemma=cuts.and_elim(cuts.assume(fp::conjunction(p,q)),true);
    auto branch_pair=cuts.and_intro(cuts.assume(p),cuts.assume(q));
    auto cut=cuts.cut(lemma,branch_pair);
    auto evidence=cuts.certificate(cut);
    CHECK(evidence.claim==(fp::Judgment{{q,fp::conjunction(p,q)},fp::conjunction(p,q)}));
    CHECK(fp::Kernel().check(t,evidence));
    auto count=cuts.node_count();
    CHECK(rejects([&]{cuts.cut(lemma,count);}));
    CHECK(rejects([&]{cuts.cut(lemma,cut);}));
    CHECK(cuts.node_count()==count&&cuts.checked_count()==count);

    auto ax_cut=permitted.cut(ax,permitted.assume(fp::Term::truth(false)));
    auto ax_evidence=permitted.certificate(ax_cut);
    CHECK(fp::Kernel().check(with,ax_evidence,fp::Policy{{"A"},true}).theorem->status()==fp::Status::AxiomDependent);
    CHECK(!fp::Kernel().check(with,ax_evidence));

    // Let implication introduction finish before the cut exhausts its steps.
    Arena probe(t);
    auto probe_p=probe.assume(p);
    probe.imp_intro(probe_p,p);
    fp::Limits cut_steps;cut_steps.steps=probe.used_steps();
    Arena interrupted(t,{},cut_steps);
    auto interrupted_p=interrupted.assume(p);
    CHECK(hits_limit([&]{interrupted.cut(interrupted_p,interrupted_p);}));
    CHECK(interrupted.used_steps()==probe.used_steps());
    CHECK(interrupted.node_count()==1&&interrupted.checked_count()==1);
    CHECK(rejects([&]{interrupted.judgment(1);}));
    std::cout<<checks<<" checked natural deduction assertions\n";
}
