#include "CDCL.hpp"
#include <iostream>
#include <random>
#include <stdexcept>
namespace c=henpeck::algorithms::cdcl;
namespace fp=Firestone::proof;
static void check(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
static bool brute(const fp::CNF& cnf,unsigned n){
    for(unsigned a=0;a<(1u<<n);++a){
        bool sat=true;
        for(const auto& row:cnf){
            bool yes=false;
            for(auto l:row){ bool v=(a>>(fp::variable(l)-1))&1u;if(v==(l>0))yes=true;}
            if(!yes){sat=false;break;}
        }
        if(sat)return true;
    }
    return false;
}
int main(){
    std::size_t checks=0;
    auto compare=[&](const fp::CNF& rows,unsigned n){
        auto r=c::solve(rows,n);
        bool expected=brute(rows,n);
        check(r.verdict==(expected?c::Verdict::Satisfiable:c::Verdict::Unsatisfiable),"SAT status differs from oracle");
        if(expected)check(c::verify_model(rows,n,r.model),"SAT model replay");
        else check(c::verify_refutation(rows,n,r.additions),"UNSAT trace replay");
        ++checks;
    };
    compare({},0);compare({{}},0);compare({{1},{-1}},1);
    compare({{1,1},{-1,2},{-2}},2);
    compare({{1,-1},{2,2}},2);
    // Enumerate all conjunctions of the eight 3-variable maxterms.
    for(unsigned mask=0;mask<256;++mask){
        fp::CNF cnf;
        for(unsigned v=0;v<8;++v)if((mask>>v)&1u){
            fp::Clause cl;
            for(unsigned k=0;k<3;++k)cl.push_back((v>>k)&1u?static_cast<fp::Literal>(k+1):-static_cast<fp::Literal>(k+1));
            cnf.push_back(cl);
        }
        compare(cnf,3);
    }
    std::mt19937 rng(5214);
    std::size_t conflicts=0,learned=0,jumps=0,watch_moves=0;
    for(unsigned i=0;i<2000;++i){
        unsigned n=1+rng()%7;
        fp::CNF cnf;
        unsigned m=rng()%30;
        for(unsigned j=0;j<m;++j){
            fp::Clause row;
            unsigned width=1+rng()%5;
            for(unsigned k=0;k<width;++k){auto v=static_cast<fp::Literal>(1+rng()%n);row.push_back(rng()%2?v:-v);}
            cnf.push_back(row);
        }
        compare(cnf,n);
        auto r=c::solve(cnf,n);
        conflicts+=r.stats.conflicts;learned+=r.stats.learned;
        jumps+=r.stats.nonchronological;watch_moves+=r.stats.watch_moves;
    }
    check(conflicts&&learned&&jumps&&watch_moves,"conflict analysis/backjump/watches not exercised");
    check(c::solve({{}, {0}},1).verdict==c::Verdict::Invalid,"malformed CNF before early conflict");
    check(c::solve({{std::numeric_limits<fp::Literal>::min()}},1).verdict==c::Verdict::Invalid,"invalid literal");
    check(!c::verify_refutation({{1}},1,{{}}),"forged UNSAT");
    check(!c::verify_model({{1}},1,{0,-1}),"forged model");
    check(!c::verify_refutation({{}, {2}},1,{{}}),"malformed input under empty clause");
    auto tiny=fp::Limits{};tiny.steps=1;
    auto limited=c::solve({{1},{-1}},1,tiny);
    check(limited.verdict==c::Verdict::ResourceLimit&&limited.additions.empty(),"resource limit not a proof");

    // The default and the explicit legacy solver use different decision
    // polarities for a free variable; both assignments must replay.
    const auto default_model=c::Solver({},1).solve();
    const auto legacy_model=c::solve_legacy({},1);
    check(default_model.verdict==c::Verdict::Satisfiable&&default_model.model[1]==-1,
          "default CDCL did not use SMTLIB2 decision order");
    check(legacy_model.verdict==c::Verdict::Satisfiable&&legacy_model.model[1]==1,
          "legacy CDCL no longer available");
    fp::Limits depth;
    depth.depth=0;
    check(c::solve({},1,depth).verdict==c::Verdict::ResourceLimit,"decision-depth limit ignored");
    const fp::CNF exact{{1,1,2},{1,-2},{-1,2},{-1,-2},{3,-3}};
    const auto raw=smtlib2::solve_cnf_cdcl(exact,4);
    const auto replayed=c::solve(exact,4);
    check(raw.status==smtlib2::CnfCdclStatus::unsat&&raw.additions==replayed.additions,
          "default CDCL did not retain the exact-CNF learned trace");
    check(c::verify_refutation(exact,4,replayed.additions)&&replayed.stats.steps>raw.stats.steps,
          "independent replay not charged to search budget");
    auto replay_limit=fp::Limits{};
    replay_limit.steps=raw.stats.steps;
    const auto no_replay=c::solve(exact,4,replay_limit);
    check(no_replay.verdict==c::Verdict::ResourceLimit&&no_replay.additions.empty(),
          "UNSAT evidence escaped an exhausted replay budget");

    fp::Theory theory;
    auto p=fp::Term::free("p",fp::Type::boolean()),q=fp::Term::free("q",fp::Type::boolean());
    fp::Judgment j{{fp::implies(p,q),p},q};
    auto cert=c::prove(theory,j);
    check(cert&&fp::Kernel().check(theory,*cert),"HOL RUP replay");
    auto altered=*cert;altered.claim.conclusion=p;
    check(!fp::Kernel().check(theory,altered),"exact-claim binding");
    check(!c::prove(theory,{{p},q}),"invalid Boolean theorem");
    auto intu=fp::Theory(fp::Logic::IntuitionisticHOL);
    check(!c::prove(intu,j),"classical inference escaped policy");
    // All supported widths/representative gate combinations, plus actual
    // wrapping arithmetic and variable-shift semantics. Small counterexamples
    // checked independently by the reflective evaluator.
    for(unsigned width=1;width<=5;++width){
        auto a=fp::Term::free("a",fp::Type::bits(width));
        auto b=fp::Term::free("b",fp::Type::bits(width));
        auto zero=fp::bits(0,width);
        auto add=fp::binary(fp::Op::Add,a,b);
        auto sub=fp::binary(fp::Op::Sub,add,b);
        auto xx=fp::binary(fp::Op::BvXor,a,a);
        auto goals=std::vector<fp::Judgment>{{{},fp::equal(sub,a)},{{},fp::equal(xx,zero)},
            {{},fp::equal(fp::binary(fp::Op::BvShl,a,zero),a)},
            {{},fp::equal(fp::binary(fp::Op::BvAnd,a,b),fp::binary(fp::Op::BvAnd,b,a))},
            {{},fp::equal(fp::binary(fp::Op::Mul,a,zero),zero)}};
        for(const auto& g:goals){
            fp::Limits generous;generous.steps=25000000;
            auto got=c::prove(theory,g,true,{},generous);
            check(got&&fp::Kernel().check(theory,*got,{},generous),"bitblast proof");
            fp::Budget oracle(generous);
            check(fp::finite_decide(theory,g,oracle).status==fp::Status::Checked,"bitblast independent finite oracle");
            ++checks;
        }
        if(width>1)check(!c::prove(theory,{{},fp::equal(a,zero)},true),"invalid BV identity");
    }
    std::cout<<checks<<" oracle comparisons; "<<conflicts<<" conflicts, "<<jumps<<" nonchronological backjumps, "<<watch_moves<<" watch moves\n";
}
