#pragma once
#include <libproof/LibProof.hpp>
#include "../Solvers/Engine.hpp"
#include "../Solvers/SatProof.hpp"
#include <map>
#include <string>
#include <vector>

namespace henpeck {
namespace lp = Firestone::proof;

// Session is a value: a transaction can build a new snapshot without mutating
// the previous one. Only checked certificates are installed in its registry.
struct CheckedProof {
    lp::Theory theory;
    lp::Certificate certificate;
    lp::Theorem theorem;
};
class Session {
    lp::Theory theory_;
    lp::Policy policy_;
    lp::Limits limits_;
    std::map<std::string, CheckedProof> proofs_;
    std::map<std::string, lp::Tactic> tactics_;
    std::size_t revision_ = 0;
    void changed() {
        lp::bounded(revision_ != std::numeric_limits<std::size_t>::max(), "session revision exhausted");
        ++revision_;
    }
public:
    explicit Session(lp::Logic logic = lp::Logic::ClassicalHOL,
                     lp::Policy policy = {}, lp::Limits limits = {})
        : theory_(logic), policy_(std::move(policy)), limits_(limits) {
        tactics_.emplace("auto", lp::auto_tactic());
        tactics_.emplace("finite", lp::finite_tactic());
        tactics_.emplace("bv_decide", solvers::sat::bv_decide());
        tactics_.emplace("linarith", lp::linarith());
        tactics_.emplace("simp", lp::auto_tactic());
        tactics_.emplace("focused",solvers::focused());
        tactics_.emplace("dpll",solvers::dpll());
        tactics_.emplace("ground_resolution",solvers::ground_resolution());
        tactics_.emplace("equality",solvers::equality());
        tactics_.emplace("affine_smt",solvers::affine_smt());
        lp::Tactic portfolio=[](const lp::Theory& t,const lp::Judgment& j,const lp::Policy& p,lp::Limits l)->std::optional<lp::Certificate>{
            auto result=solvers::Engine::standard().solve(t,j,p,l);
            return result.certificate;
        };
        tactics_.emplace("solve",portfolio);
        tactics_.emplace("smt",std::move(portfolio));
    }
    explicit Session(lp::Theory theory,lp::Policy policy={},lp::Limits limits={})
        : Session(theory.logic(),std::move(policy),limits) {
        (void)theory.identity(limits);
        theory_=std::move(theory);
    }
    const lp::Theory& theory() const noexcept { return theory_; }
    const lp::Policy& policy() const noexcept { return policy_; }
    lp::Limits limits() const noexcept { return limits_; }
    const auto& proofs() const noexcept { return proofs_; }
    std::size_t revision() const noexcept { return revision_; }
    void sort(const std::string& name) { theory_ = theory_.with_sort(name); changed(); }
    void constant(const std::string& name, lp::Type t) { theory_ = theory_.with_constant(name,t,limits_); changed(); }
    void definition(const std::string& name, lp::Term t) { theory_ = theory_.with_definition(name,t,limits_); changed(); }
    void axiom(const std::string& name, lp::Term t) {
        theory_ = theory_.with_axiom(name,t,limits_); changed();
    }
    void register_tactic(const std::string& name, lp::Tactic tactic) {
        lp::check_name(name);
        lp::require(tactic && tactics_.emplace(name,std::move(tactic)).second,"duplicate or empty tactic");
        changed();
    }
    const lp::Tactic& tactic(const std::string& name) const {
        auto i=tactics_.find(name);
        if(i==tactics_.end()) throw lp::Error("unknown tactic: "+name);
        return i->second;
    }
    void admit(const std::string& name, const lp::Judgment& expected, lp::Certificate candidate) {
        lp::check_name(name);
        if(proofs_.count(name)) throw lp::Error("duplicate theorem: "+name);
        lp::require(candidate.claim==expected,"proof claim mismatch");
        auto checked=lp::Kernel().check(theory_,candidate,policy_,limits_);
        if(!checked)throw lp::Error(checked.diagnostic.message,checked.diagnostic.status);
        proofs_.emplace(name,CheckedProof{theory_,std::move(candidate),*checked.theorem}); changed();
    }
    // A prior proof is not blindly reused in a new signature. Replay the
    // original inferences with the current exact theory identity and policy.
    std::optional<lp::Certificate> use(const std::string& name, const lp::Judgment& goal) const {
        auto found=proofs_.find(name);
        if(found==proofs_.end()) return {};
        const auto& original=found->second.certificate;
        if(original.claim.conclusion!=goal.conclusion)return {};
        lp::bounded(goal.assumptions.size()<=limits_.nodes,"proof reuse context limit");
        if(!std::includes(goal.assumptions.begin(),goal.assumptions.end(),
                          original.claim.assumptions.begin(),original.claim.assumptions.end())) return {};
        auto c=original;
        c.theory_identity=theory_.identity(limits_);
        if(c.claim.assumptions!=goal.assumptions){
            lp::bounded(c.nodes.size()<limits_.nodes,"proof reuse node limit");
            c.nodes.emplace_back(lp::Rule::Weaken,std::vector<lp::ProofId>{c.root},
                                 std::vector<lp::Term>(goal.assumptions.begin(),goal.assumptions.end()));
            c.root=c.nodes.size()-1;c.claim=goal;
        }
        auto checked=lp::Kernel().check(theory_,c,policy_,limits_);
        if(checked.diagnostic.status==lp::Status::ResourceLimit)
            throw lp::Error(checked.diagnostic.message,checked.diagnostic.status);
        if(!checked) return {};
        return c;
    }
    lp::ProofState open(const lp::Judgment& goal) const {
        return lp::ProofState(theory_,goal,policy_,limits_);
    }
};
}
