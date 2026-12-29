#include "Sequent.hpp"
#include <iostream>
using namespace henpeck::algorithms::sequent;
static unsigned checks=0;
#define CHECK(x) do{++checks;if(!(x)){std::cerr<<"failed: "<<#x<<" line "<<__LINE__<<"\n";return 1;}}while(false)
template<class F>static bool rejects(F f){try{f();}catch(const fp::Error&){return true;}return false;}
template<class F>static bool limited(F f){
    try{f();}catch(const fp::Error& e){return e.status()==fp::Status::ResourceLimit;}return false;
}
int main(){
    fp::Theory ih(fp::Logic::IntuitionisticHOL);
    auto p=fp::Term::free("p",fp::Type::boolean()),q=fp::Term::free("q",fp::Type::boolean()),r=fp::Term::free("r",fp::Type::boolean());
    auto imp=fp::implies;auto con=fp::conjunction;auto dis=fp::disjunction;auto neg=fp::negate;
    std::vector<fp::Judgment> goals{
        {{},imp(p,p)},{{},imp(con(p,q),con(q,p))},{{},imp(dis(p,q),dis(q,p))},
        {{imp(p,q),imp(q,r),p},r},{{p,neg(p)},q},
        {{},imp(con(p,p),p)},{{p,con(p,q)},q},{{},imp(neg(p),imp(p,r))},
        {{imp(p,q),imp(r,p),r},q}};
    for(const auto& j:goals){
        auto res=Search(ih).prove(j);
        if(!res.certificate)std::cerr<<res.detail<<" "<<fp::print(j)<<"\n";
        CHECK(res.certificate&&res.derivation&&res.status==fp::Status::Checked);
        CHECK(fp::Kernel().check(ih,*res.certificate));
        auto cert=replay(ih,j,*res.derivation);CHECK(cert.claim==j);
    }
    auto ty=fp::Type::natural();
    auto n=fp::Term::free("n",ty);
    auto pred=fp::Term::free("P",fp::Type::arrow(ty,fp::Type::boolean()));
    auto pred2=fp::Term::free("Q",fp::Type::arrow(ty,fp::Type::boolean()));
    fp::Budget b;
    auto pn=fp::apply(pred,n),qn=fp::apply(pred2,n);
    auto all=fp::abstract(fp::Op::Forall,n,imp(pn,qn),b);
    auto ex1=fp::abstract(fp::Op::Exists,n,pn,b),ex2=fp::abstract(fp::Op::Exists,n,qn,b);
    fp::Judgment j{{all,ex1},ex2};
    auto res=Search(ih).prove(j);
    if(!res.certificate)std::cerr<<res.detail<<" "<<fp::print(j)<<"\n";
    CHECK(res.certificate&&fp::Kernel().check(ih,*res.certificate));
    CHECK(res.stats.invertible>0&&res.stats.focused>0);
    auto mutated=*res.derivation;
    mutated.nodes[mutated.root].judgment.conclusion=fp::Term::truth(false);
    CHECK(rejects([&]{replay(ih,j,mutated);}));
    mutated=*res.derivation;mutated.nodes[0].premises={0};
    CHECK(rejects([&]{replay(ih,j,mutated);}));
    CHECK(!Search(ih).prove({{},dis(p,neg(p))}).certificate);
    fp::Theory hol;Options classical;classical.classical=true;
    auto em=Search(hol,{}, {},classical).prove({{},dis(p,neg(p))});
    CHECK(em.certificate&&fp::Kernel().check(hol,*em.certificate));
    CHECK(rejects([&]{replay(hol,{{},dis(p,neg(p))},*em.derivation,fp::Policy{{},false});}));
    CHECK(rejects([&]{replay(ih,{{},dis(p,neg(p))},*em.derivation);}));
    CHECK(!Search(hol,fp::Policy{{},false},{},classical).prove({{},dis(p,neg(p))}).certificate);
    CHECK(!Search(hol).prove({{},p}).certificate);
    fp::Limits low;low.steps=1;
    CHECK(Search(ih,{},low).prove(j).status==fp::Status::ResourceLimit);

    // A hand-written cut reuses a proved lemma in both conjuncts.
    auto lemma=imp(p,p);
    auto pair=con(lemma,lemma);
    fp::Judgment cut_goal{{},pair};
    Derivation cut{{
        {Rule::Initial,{{p},p},{},{},{}},
        {Rule::ImpR,{{},lemma},{0},{},{}},
        {Rule::Initial,{{lemma},lemma},{},{},{}},
        {Rule::AndR,{{lemma},pair},{2,2},{},{}},
        {Rule::Cut,cut_goal,{1,3},lemma,{}}
    },4};
    auto cut_proof=replay(ih,cut_goal,cut,fp::Policy{{},false});
    CHECK(fp::Kernel().check(ih,cut_proof,fp::Policy{{},false}));
    CHECK(cut_proof.claim==cut_goal&&cut_proof.nodes.back().rule==fp::Rule::ImpElim);
    CHECK(fp::serialize(cut_proof)==fp::serialize(replay(ih,cut_goal,cut)));
    auto bad_cut=cut;bad_cut.nodes[4].premises={3,1};
    CHECK(rejects([&]{replay(ih,cut_goal,bad_cut);}));
    bad_cut=cut;bad_cut.nodes[4].principal=q;
    CHECK(rejects([&]{replay(ih,cut_goal,bad_cut);}));
    bad_cut=cut;bad_cut.nodes[4].witness=n;
    CHECK(rejects([&]{replay(ih,cut_goal,bad_cut);}));
    bad_cut=cut;bad_cut.nodes[3].judgment.assumptions.insert(q);
    CHECK(rejects([&]{replay(ih,cut_goal,bad_cut);}));
    fp::Limits cut_nodes;cut_nodes.nodes=cut.nodes.size();
    CHECK(limited([&]{replay(ih,cut_goal,cut,{},cut_nodes);}));
    CHECK(limited([&]{replay(ih,cut_goal,cut,{},low);}));

    // The instance is already present, so the witness would otherwise never
    // reach the kernel. A vacuous binder must not hide an invalid term.
    auto every_p=fp::Term::bind(fp::Op::Forall,ty,p);
    fp::Judgment redundant{{p,every_p},p};
    Derivation forall_left{{
        {Rule::Initial,redundant,{},{},{}},
        {Rule::ForallL,redundant,{0},every_p,n}
    },1};
    CHECK(fp::Kernel().check(ih,replay(ih,redundant,forall_left)));
    auto local=fp::Elaborator(ih).push("witness",ty);
    for(const auto& invalid:{fp::Term::bound(0,ty),fp::Term::constant("undeclared",ty),local,p}){
        forall_left.nodes[1].witness=invalid;
        CHECK(rejects([&]{replay(ih,redundant,forall_left);}));
    }
    Options bad_witness;bad_witness.witnesses={local};
    CHECK(Search(ih,{},{},bad_witness).prove(redundant).status==fp::Status::Error);

    // Independent truth tables for small propositional formulae.
    auto eval=[&](auto&& self,const fp::Term& t,bool pv,bool qv)->bool{
        if(t==p)return pv;
        if(t==q)return qv;
        switch(t.op()){
        case fp::Op::True:return true;case fp::Op::False:return false;
        case fp::Op::Not:return !self(self,t.args()[0],pv,qv);
        case fp::Op::And:return self(self,t.args()[0],pv,qv)&&self(self,t.args()[1],pv,qv);
        case fp::Op::Or:return self(self,t.args()[0],pv,qv)||self(self,t.args()[1],pv,qv);
        case fp::Op::Imp:return !self(self,t.args()[0],pv,qv)||self(self,t.args()[1],pv,qv);
        default:throw std::runtime_error("unexpected atom");
        }
    };
    const std::vector<fp::Term> smalls{p,q,neg(p),neg(q),imp(p,q),con(p,q),dis(p,q),fp::Term::truth(false)};
    for(const auto& l:smalls)for(const auto& right:smalls){
        for(const auto& f:{imp(l,right),con(l,right),dis(l,right)}){
            bool valid=true;
            for(bool pv:{false,true})for(bool qv:{false,true})valid&=eval(eval,f,pv,qv);
            fp::Limits bound;bound.depth=24;
            auto checked=Search(hol,{},bound,classical).prove({{},f});
            CHECK(bool(checked.certificate)==valid);
            if(valid)CHECK(fp::Kernel().check(hol,*checked.certificate));
        }
    }
    std::cout<<checks<<" sequent replay and focused search checks\n";
}
