#include "Engine.hpp"
#include "../Logics/Hoare.hpp"
#include "../Logics/Temporal.hpp"
#include "../Logics/Resources.hpp"
#include "../Logics/Linear.hpp"
#include <libproof/Serialization.hpp>
#include <iostream>
#include <stdexcept>
#include <random>
namespace hs=henpeck::solvers;namespace hl=henpeck::logics;namespace fp=Firestone::proof;
static unsigned checks=0;
static void check(bool v,const char* msg){++checks;if(!v)throw std::runtime_error(msg);}
static void checked(const fp::Theory& t,const fp::Judgment& j,const std::optional<fp::Certificate>& c,fp::Policy policy={}){
    check(c.has_value(),"missing certificate");check(c->claim==j,"incorrect claim");check(bool(fp::Kernel().check(t,*c,policy)),"failed replay");
}
static void safety_replay(const hl::Kripke& model){
    const hl::States safe{0,1,2};
    auto evidence=hl::prove_safety(model,safe);
    check(evidence.status==fp::Status::Checked&&evidence.certificates.size()==3,"AG safety proof failed");
    check(hl::check_safety(model,safe,evidence).status==fp::Status::Checked,"model-bound safety replay failed");
    for(auto& cert:evidence.certificates)cert=fp::deserialize(fp::serialize(cert));
    check(hl::check_safety(model,safe,evidence).status==fp::Status::Checked,"serialized HOL proofs failed safety replay");

    auto altered=model;
    altered.successors[1]={0};
    check(hl::check_safety(altered,safe,evidence).status==fp::Status::Error,"proof replayed for a different relation");
    altered=model;
    altered.initial={1};
    check(hl::check_safety(altered,safe,evidence).status==fp::Status::Error,"proof replayed for a different initial set");
    check(hl::check_safety(model,{0,1},evidence).status==fp::Status::Error,"proof replayed for a different property");

    auto bad_proof=evidence;
    bad_proof.certificates[1].nodes.clear();
    check(hl::check_safety(model,safe,bad_proof).status==fp::Status::Error,"proof status accepted without its derivation");
    bad_proof=evidence;
    bad_proof.reachability.reachable.erase(1);
    check(hl::check_safety(model,safe,bad_proof).status==fp::Status::Error,"proof replayed for a substituted invariant");
    fp::Limits tiny;
    tiny.steps=1;
    check(hl::check_safety(model,safe,evidence,tiny).status==fp::Status::ResourceLimit,"safety replay ignored budget");

    auto unsafe=hl::prove_safety(model,{0,1});
    check(unsafe.reachability.counterexample==std::vector<hl::State>({0,1,2}),"missing counterexample path");
    check(hl::check_safety(model,{0,1},unsafe).status==fp::Status::Counterexample,"valid counterexample rejected");
    check(hl::check_safety(model,safe,unsafe).status==fp::Status::Error,"safe endpoint accepted as counterexample");
    for (const auto& invalid : std::vector<std::vector<hl::State>>{{},{1,2},{0,2},{0,1,3,2}}){
        unsafe.reachability.counterexample=invalid;
        check(hl::check_safety(model,{0,1},unsafe).status==fp::Status::Error,"invalid counterexample path accepted");
    }
    unsafe.reachability.counterexample={0};
    check(hl::check_safety(model,{},unsafe).status==fp::Status::Counterexample,"unsafe initial state rejected");
}

int main(){
    fp::Theory classical, construct(fp::Logic::IntuitionisticHOL);
    auto B=fp::Type::boolean(),I=fp::Type::integer();
    auto p=fp::Term::free("p",B),q=fp::Term::free("q",B),r=fp::Term::free("r",B),s=fp::Term::free("s",B);
    // Closure requires both elimination from an introduced conjunct and a
    // forward implication chain; the resulting context must be exact.
    fp::Judgment chain{{fp::conjunction(p,q),fp::implies(p,r),fp::implies(r,s)},s};
    checked(construct,chain,fp::run_tactic(hs::focused(),construct,chain));
    fp::Judgment branching{{fp::disjunction(p,q),fp::implies(p,r),fp::implies(q,r)},r};
    checked(construct,branching,fp::run_tactic(hs::focused(),construct,branching));
    fp::Judgment demorgan{{fp::negate(fp::disjunction(p,q))},fp::conjunction(fp::negate(p),fp::negate(q))};
    checked(construct,demorgan,fp::run_tactic(hs::focused(),construct,demorgan));
    fp::Judgment contr{{p,fp::negate(p)},q};checked(construct,contr,fp::run_tactic(hs::focused(),construct,contr));
    fp::Judgment excluded{{},fp::disjunction(p,fp::negate(p))};
    check(!hs::Engine::standard().solve(construct,excluded).theorem,"excluded middle accepted constructively");
    checked(classical,excluded,fp::run_tactic(hs::dpll(),classical,excluded));
    fp::Policy nonclassical;nonclassical.allow_classical=false;
    check(!hs::Engine::standard().solve(classical,excluded,nonclassical).theorem,"policy bypassed");
    auto falsifiable=hs::Engine::standard().solve(classical,{{},p});check(falsifiable.status==fp::Status::Counterexample&&falsifiable.counterexample.at(p)==fp::Integer(0),"missing finite countermodel");
    fp::Judgment opaque{{},fp::binary(fp::Op::Le,fp::Term::free("i",I),fp::Term::free("j",I))};
    check(hs::Engine::standard().solve(classical,opaque).status!=fp::Status::Counterexample,"opaque SAT assignment reported as actual integer model");
    // Quantified Horn elimination at a concrete witness, then universal intro.
    auto U=fp::Type::named("U");auto arrow=fp::Type::arrow(U,B);
    auto fol=construct.with_sort("U").with_constant("P",arrow).with_constant("Q",arrow).with_constant("R",arrow);
    auto P=fp::Term::constant("P",arrow),Q=fp::Term::constant("Q",arrow),R=fp::Term::constant("R",arrow),t=fp::Term::free("x",U);
    auto P_t=fp::apply(P,t),Q_t=fp::apply(Q,t),R_t=fp::apply(R,t);
    fp::Budget b;auto all1=fp::forall(t,fp::implies(P_t,Q_t),b),all2=fp::forall(t,fp::implies(Q_t,R_t),b),all3=fp::forall(t,fp::implies(P_t,R_t),b);
    fp::Judgment horn{{all1,all2},all3};checked(fol,horn,fp::run_tactic(hs::focused(),fol,horn));
    fp::Judgment ex{{P_t},fp::exists(t,P_t,b)};checked(fol,ex,fp::run_tactic(hs::focused(),fol,ex));
    fp::Judgment elim{{fp::exists(t,P_t,b),all1},fp::exists(t,Q_t,b)};
    checked(fol,elim,fp::run_tactic(hs::focused(),fol,elim));
    auto u=fp::Term::free("u",U);fp::Judgment transport{{fp::equal(t,u),P_t},fp::apply(P,u)};
    checked(fol,transport,fp::run_tactic(hs::equality(),fol,transport));
    auto cfol=classical.with_sort("U").with_constant("P",arrow).with_constant("Q",arrow).with_constant("R",arrow);
    fp::Judgment quantified{{fp::forall(t,fp::disjunction(P_t,Q_t),b),fp::forall(t,fp::disjunction(fp::negate(P_t),Q_t),b)},fp::forall(t,Q_t,b)};
    checked(cfol,quantified,fp::run_tactic(hs::ground_resolution(),cfol,quantified));
    // A DPLL formula with no top-level assumption contradiction: pigeonhole
    // two pigeons, one hole; independently replay RUP proof.
    fp::Judgment sat{{fp::disjunction(p,q),fp::disjunction(fp::negate(p),q),fp::disjunction(p,fp::negate(q)),fp::disjunction(fp::negate(p),fp::negate(q))},fp::Term::truth(false)};
    auto satproof=fp::run_tactic(hs::dpll(),classical,sat);checked(classical,sat,satproof);check(satproof->nodes.front().clauses.size()>1,"DPLL split not exercised");
    const fp::CNF split{{1,2},{1,-2},{-1,2},{-1,-2}};
    hs::DPLL once(split,2,{});
    const auto trace=once.prove();
    const auto shared=hs::sat::solve(split,2);
    check(trace&&*trace==shared.additions,"DPLL did not use the shared exact-CNF search");
    const auto legacy=hs::LegacyDPLL(split,2,{}).prove();
    check(legacy&&*legacy!=*trace&&hs::sat::verify_refutation(split,2,*legacy),"legacy DPLL unavailable");
    try {
        (void)once.prove();
        check(false,"DPLL session reused");
    } catch (const fp::Error& e) {
        check(e.status()==fp::Status::Error,"DPLL reuse misclassified");
    }
    // A malicious provider supplies a valid proof of a different theorem.
    hs::Engine registry;registry.add("wrong",[&](const auto&,const auto&,const auto&,auto){return satproof;});
    auto wrong=registry.solve(classical,excluded);check(!wrong.theorem,"accepted different claim");
    auto nd=fp::run_tactic(hs::focused(),construct,chain);
    check(bool(nd),"missing replay budget fixture");
    hs::Engine replay_only;
    replay_only.add("fixture",[&](const auto&,const auto&,const auto&,auto){return nd;});
    fp::Limits replay_limit;
    replay_limit.steps=fp::Kernel().check(construct,*nd).steps-1;
    auto limited=replay_only.solve(construct,chain,{},replay_limit);
    check(!limited.theorem&&limited.status==fp::Status::ResourceLimit,"kernel replay budget reported as unknown");
    check(limited.attempts.size()==1&&limited.attempts[0].provider=="fixture"&&
          limited.attempts[0].status==fp::Status::ResourceLimit,"kernel replay diagnostic lost");
    fp::Limits tight;tight.steps=1;check(hs::Engine::standard().solve(classical,excluded,{},tight).status==fp::Status::ResourceLimit,"budget not reported");
    // Exact arithmetic/bitvector proofs.
    auto x=fp::Term::free("x",I),y=fp::Term::free("y",I),z=fp::Term::free("z",I);
    auto le=[](fp::Term a,fp::Term c){return fp::binary(fp::Op::Le,std::move(a),std::move(c));};
    auto add=[](fp::Term a,fp::Term c){return fp::binary(fp::Op::Add,std::move(a),std::move(c));};
    fp::Judgment linear{{fp::conjunction(le(x,y),le(y,z))},le(x,z)};
    checked(classical,linear,fp::run_tactic(hs::focused(),classical,linear));
    // Propositional choices combined with learned linear contradiction
    // lemmas, independently replayed as one certificate.
    fp::Judgment smt{{fp::disjunction(le(x,fp::integer(0)),le(fp::integer(10),x)),le(fp::integer(3),x),le(x,fp::integer(5))},fp::Term::truth(false)};
    checked(classical,smt,fp::run_tactic(hs::affine_smt(),classical,smt));
    auto bv=fp::Term::free("bits",fp::Type::bits(8));fp::Judgment bvj{{},fp::equal(fp::binary(fp::Op::BvXor,bv,bv),fp::bits(0,8))};
    checked(classical,bvj,hs::Engine::standard().solve(classical,bvj).certificate);
    auto guard=fp::binary(fp::Op::Lt,x,fp::integer(3)),inv=le(fp::integer(0),x);
    auto increment=hl::Command::assign(x,add(x,fp::integer(1)));
    auto loop=hl::Command::loop(guard,inv,increment);
    auto h=hl::verify_partial(classical,loop,inv,fp::negate(guard));check(h.conditions.size()==3&&h.all_obligations_checked,"loop VC proof failed");
    for(auto& vc:h.conditions)checked(classical,vc.goal.judgment,vc.result.certificate);
    auto bad=hl::verify_partial(classical,hl::Command::check(p),fp::Term::truth(true),fp::Term::truth(true));check(!bad.all_obligations_checked,"unsafe assertion verified");
    // Explicit, finite CTL model: one nonterminating choice at state zero.
    hl::Kripke model{{{0,1},{2},{2}},{0},{{"done",{2}},{"safe",{0,1,2}}}};
    using K=hl::CTL::Kind;auto done=hl::CTL::atom("done");hl::ModelChecker mc(model);
    check(mc.satisfying(hl::CTL::unary(K::EF,done))==hl::States({0,1,2}),"EF mismatch");
    check(mc.satisfying(hl::CTL::unary(K::AF,done))==hl::States({1,2}),"AF mismatch");
    check(mc.satisfying(hl::CTL::unary(K::EG,hl::CTL::unary(K::Not,done)))==hl::States({0}),"EG mismatch");
    check(mc.satisfying(hl::CTL::binary(K::AU,hl::CTL::truth(),done))==hl::States({1,2}),"AU mismatch");
    safety_replay(model);
    hl::Kripke invalid{{{}},{0},{}};check(hl::prove_safety(invalid,{0}).status==fp::Status::Error,"dead end not rejected");
    check(hl::prove_safety({},{}).status==fp::Status::Error,"empty graph reported as resource limit");
    // Exact resource accounting; no weakening of the balance requirement.
    auto obligations=hl::resource_obligations({le(fp::integer(0),x),le(x,fp::integer(7))},{{"bytes",fp::integer(7),x,fp::binary(fp::Op::Sub,fp::integer(7),x)}});
    check(obligations.size()==6,"bad obligation shape");for(auto& j:obligations)checked(classical,j,hs::Engine::standard().solve(classical,j).certificate);
    auto regions=hl::region_obligations({},{{fp::integer(0),fp::integer(8)},{fp::integer(8),fp::integer(2)}});
    for(auto& j:regions)checked(classical,j,hs::Engine::standard().solve(classical,j).certificate);
    // Independent cut-free linear sequent checker: resources are multisets,
    // not HOL sets. Neither weakening nor contraction is admitted.
    namespace ll=hl::linear;using LK=ll::Formula::Kind;auto a=ll::Formula::atom("A"),c=ll::Formula::atom("C");
    auto tensor=ll::Formula::binary(LK::Tensor,a,c),dup=ll::Formula::binary(LK::Tensor,a,a),arrow2=ll::Formula::binary(LK::Lolli,a,c);
    ll::Sequent swap{{tensor},ll::Formula::binary(LK::Tensor,c,a)};
    auto lc=ll::Search().prove(swap);check(lc.has_value()&&ll::Checker::replay(*lc,swap),"linear tensor proof failed");
    ll::Sequent appl{{a,arrow2},c};lc=ll::Search().prove(appl);check(lc.has_value()&&ll::Checker::replay(*lc,appl),"linear implication proof failed");
    ll::Sequent contraction{{a},dup};check(!ll::Search().prove(contraction),"linear contraction admitted");
    ll::Sequent weakening{{a,c},a};check(!ll::Search().prove(weakening),"linear weakening admitted");
    ll::Sequent duplicate{{a,a},dup};lc=ll::Search().prove(duplicate);check(lc.has_value()&&ll::Checker::replay(*lc,duplicate),"same resource occurrence not counted twice");
    lc->nodes[lc->root].premises[1]=lc->root;check(!ll::Checker::replay(*lc,duplicate),"linear forward proof accepted");
    auto plus=ll::Formula::binary(LK::Plus,a,c),with=ll::Formula::binary(LK::With,a,c);
    ll::Sequent with_left{{with},a};lc=ll::Search().prove(with_left);check(lc.has_value()&&ll::Checker::replay(*lc,with_left),"linear additive left proof failed");
    ll::Sequent plus_right{{c},plus};lc=ll::Search().prove(plus_right);check(lc.has_value()&&ll::Checker::replay(*lc,plus_right),"linear additive right proof failed");
    // Independent truth-assignment oracle over 256 small formulas. DPLL's
    // UNSAT certificates are replayed against the original judgment.
    std::vector<fp::Term> basis{p,q,fp::negate(p),fp::negate(q),fp::disjunction(p,q),fp::disjunction(fp::negate(p),q),fp::disjunction(p,fp::negate(q)),fp::disjunction(fp::negate(p),fp::negate(q))};
    for(unsigned mask=0;mask<256;++mask){
        fp::Judgment j{{},fp::Term::truth(false)};for(unsigned i=0;i<8;++i)if(mask&(1u<<i))j.assumptions.insert(basis[i]);
        bool possible=false;
        for(int pval=0;pval<2;++pval)for(int qval=0;qval<2;++qval){
            // Direct Boolean interpretation, no use of solver's CNF encoding.
            const bool vals[]={bool(pval),bool(qval),!pval,!qval,bool(pval||qval),bool(!pval||qval),bool(pval||!qval),bool(!pval||!qval)};
            bool all=true;for(unsigned i=0;i<8;++i)if((mask&(1u<<i))&&!vals[i])all=false;possible|=all;
        }
        auto cert=fp::run_tactic(hs::dpll(),classical,j);check(bool(cert)==!possible,"DPLL differential mismatch");if(cert)check(bool(fp::Kernel().check(classical,*cert)),"DPLL differential replay");
    }
    std::mt19937 rng(0x48454e);for(unsigned n=0;n<128;++n){
        fp::CNF cnf;for(unsigned i=0,rows=rng()%10;i<rows;++i){fp::Clause row;for(unsigned k=0,ls=rng()%5;k<ls;++k){auto v=static_cast<int>(rng()%4+1);row.push_back(rng()%2?v:-v);}cnf.push_back(std::move(row));}
        bool possible=false;for(unsigned assignment=0;assignment<16;++assignment){bool all=true;for(const auto& row:cnf){bool sat=false;for(auto literal:row){bool bit=(assignment>>(static_cast<unsigned>(literal<0?-literal:literal)-1))&1u;sat|=literal>0?bit:!bit;}all&=sat;}possible|=all;}
        auto proof=hs::DPLL(cnf,4,{}).prove();check(bool(proof)==!possible,"random CNF oracle mismatch");if(proof){fp::Budget verify;check(fp::verify_rup_encoding(cnf,4,*proof,verify),"random CNF RUP replay");}
    }
    std::cout<<checks<<" checks passed\n";
}
