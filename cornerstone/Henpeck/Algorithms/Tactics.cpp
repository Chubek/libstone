#include "Tactics.hpp"
#include "Sequent/Sequent.hpp"
#include "Sequent/ClassicalLK.hpp"
#include "Resolution/Resolution.hpp"
#include "Congruence/Congruence.hpp"
#include "Rewriting/Rewriting.hpp"
#include "EGraph/EGraph.hpp"
#include "Induction/Induction.hpp"
#include "CDCL/CDCL.hpp"
#include "SMT/SMT.hpp"
#include "Presburger/Presburger.hpp"

namespace henpeck::algorithms {
const std::vector<Family>& families(){
    static const std::vector<Family> catalog{
        {"Natural deduction","NaturalDeduction/NaturalDeduction.hpp","","FSP1"},
        {"Focused sequent calculus","Sequent/Sequent.hpp","sequent,sequent_classical,lk","sequent DAG + FSP1"},
        {"First-order resolution and superposition","Resolution/Resolution.hpp","resolution","clausal derivation + supported FSP1"},
        {"Higher-order pattern unification","PatternUnification/PatternUnification.hpp","","typed substitutions/equation replay"},
        {"Congruence closure","Congruence/Congruence.hpp","congruence_closure","FSP1"},
        {"Term rewriting and completion","Rewriting/Rewriting.hpp","rewrite","FSP1"},
        {"E-graphs and equality saturation","EGraph/EGraph.hpp","egraph","FSP1"},
        {"Structural and well-founded induction","Induction/Induction.hpp","nat_induction","FSP1/FHI1 and ranked obligations"},
        {"CDCL SAT and bit-blasting","CDCL/CDCL.hpp","cdcl,cdcl_bv","RUP/model replay + FSP1"},
        {"DPLL(T) SMT","SMT/SMT.hpp","dpllt","checked theory lemmas + FSP1"},
        {"Presburger arithmetic","Presburger/Presburger.hpp","presburger","Cooper/linear/divisibility evidence"},
        {"Groebner bases","Groebner/Groebner.hpp","","exact polynomial identity and ideal membership"},
        {"Model checking and IC3/PDR","ModelChecking/ModelChecking.hpp","","finite transition invariant/trace + CTL evidence"},
        {"Symbolic execution and weakest preconditions","SymbolicExecution/SymbolicExecution.hpp","","path/VC/witness evidence + FSP1"},
        {"CEGIS and SyGuS-style synthesis","Synthesis/Synthesis.hpp","","grammar candidate/counterexample + FSP1"}
    };
    return catalog;
}
void register_tactics(Session& session){
    auto copy=session;
    sequent::Options classical;classical.classical=true;
    std::vector<std::pair<std::string,lp::Tactic>> tactics{
        {"sequent",sequent::tactic()},
        {"sequent_classical",sequent::tactic(classical)},
        {"lk",sequent::lk::tactic()},
        {"resolution",Henpeck::algorithms::resolution::tactic()},
        {"congruence_closure",congruence::tactic()},
        {"rewrite",rewriting::tactic()},
        {"egraph",egraph::tactic()},
        {"nat_induction",induction::natural()},
        {"cdcl",cdcl::tactic(false)},
        {"cdcl_bv",cdcl::tactic(true)},
        {"dpllt",smt::tactic()},
        {"presburger",Henpeck::Presburger::tactic()}
    };
    solvers::Engine engine;
    for(const auto& item:tactics){
        copy.register_tactic(item.first,item.second);
        engine.add(item.first,item.second);
    }
    copy.register_tactic("algorithm_solve",[engine=std::move(engine)](const lp::Theory& t,const lp::Judgment& j,const lp::Policy& p,lp::Limits l){
        auto result=engine.solve(t,j,p,l);
        lp::bounded(result.status!=lp::Status::ResourceLimit,"algorithm portfolio exhausted its limits");
        return std::move(result.certificate);
    });
    session=std::move(copy);
}
}
