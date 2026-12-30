#pragma once
#include <libproof/LibProof.hpp>

namespace henpeck::solvers {
namespace fp = Firestone::proof;

// A bounded constructive backward search with forward left-rule saturation.
// Every successful branch emits ordinary LibProof natural-deduction nodes.
// This is neither a complete first-order prover nor a new trusted rule.
class FocusedSearch {
    using Facts = std::map<fp::Term, fp::ProofId>;
    fp::Theory theory_;
    fp::Budget budget_;
    std::vector<fp::Term> witnesses_;
    std::vector<fp::ProofNode> nodes_;
    bool classical_=false;
    std::set<fp::Term> eliminating_exists_;
    std::set<std::pair<fp::Context,fp::Term>> active_;
    fp::ProofId add(fp::ProofNode n) {
        budget_.tick();
        fp::bounded(nodes_.size() < budget_.limits().nodes,"focused proof node limit");
        nodes_.push_back(std::move(n)); return nodes_.size()-1;
    }
    void assume(Facts& f, const fp::Term& t) {
        if (!f.count(t)) f.emplace(t,add({fp::Rule::Assume,{}, {t}}));
    }
    fp::Context context(const Facts& f) const {
        fp::Context c; for(const auto& item:f)c.insert(item.first); return c;
    }
    void collect(const fp::Term& t, std::set<fp::Term>& result) {
        budget_.tick();
        // Descending under a binder could create ill-scoped candidate witnesses.
        if(fp::is_binder(t.op())) return;
        if(t.op()!=fp::Op::Bound && t.type().kind()!=fp::Sort::Arrow)
            result.insert(t);
        for(const auto& child:t.args())collect(child,result);
    }
    std::set<fp::Term> terms(const Facts& f, const fp::Term& g) {
        std::set<fp::Term> out(witnesses_.begin(),witnesses_.end());
        collect(g,out); for(const auto& item:f)collect(item.first,out);
        fp::bounded(out.size()<=budget_.limits().nodes,"witness pool limit"); return out;
    }
    fp::Term fresh(const Facts& f,const fp::Term& g,const fp::Type& type) {
        auto ctx=context(f);
        // Witnesses supplied by clients are also excluded from eigenvariables.
        std::set<fp::Term> avoid;
        for(const auto& t: witnesses_)fp::collect_free(t,avoid,budget_);
        for(const auto& t:ctx)fp::collect_free(t,avoid,budget_);
        fp::collect_free(g,avoid,budget_);
        for(std::size_t n=0;;++n){budget_.tick();auto t=fp::Term::free("$hen"+std::to_string(n),type);if(!avoid.count(t))return t;}
    }
    void close(Facts& f,const fp::Term& g) {
        // Fixed witness pool per saturation call avoids unbounded construction
        // of function terms from an axiom like forall x. P(f(x)).
        const auto pool=terms(f,g);
        bool changed=true;
        while(changed&&!f.count(g)&&!f.count(fp::Term::truth(false))) {
            changed=false;
            const auto snapshot=f;
            auto derive=[&](const fp::Term& term,fp::ProofNode node){
                budget_.tick();if(!f.count(term)){f.emplace(term,add(std::move(node)));changed=true;}
            };
            for(const auto& entry:snapshot) {
                budget_.tick();const auto& t=entry.first;auto id=entry.second;
                switch(t.op()) {
                case fp::Op::And:
                    derive(t.args()[0],{fp::Rule::AndLeft,{id}});
                    derive(t.args()[1],{fp::Rule::AndRight,{id}});break;
                case fp::Op::Imp:
                    if(f.count(t.args()[0]))derive(t.args()[1],{fp::Rule::ImpElim,{id,f.at(t.args()[0])}});
                    break;
                case fp::Op::Not:
                    if(f.count(t.args()[0]))derive(fp::Term::truth(false),{fp::Rule::NotElim,{id,f.at(t.args()[0])}});
                    break;
                case fp::Op::Forall:
                    for(const auto& value:pool) {
                        budget_.tick();if(value.type()!=t.binder_type())continue;
                        derive(fp::instantiate(t,value,budget_),{fp::Rule::ForallElim,{id},{value}});
                    }
                    break;
                case fp::Op::Equal:
                    derive(fp::equal(t.args()[1],t.args()[0]),{fp::Rule::Sym,{id}});break;
                default:break;
                }
            }
        }
    }
    static bool affine_fact(const fp::Term& t) {
        return (t.op()==fp::Op::Le||t.op()==fp::Op::Lt||t.op()==fp::Op::Equal)&&t.args()[0].type()==fp::Type::integer();
    }
    std::optional<fp::ProofId> linear_leaf(const Facts& f,const fp::Term& g) {
        if(!classical_||(g.op()!=fp::Op::False&&(!affine_fact(g)||g.op()==fp::Op::Equal)))return {};
        fp::Judgment j{{},g};
        for(const auto& item:f)if(affine_fact(item.first)){
            try{for(const auto& a:item.first.args())(void)fp::affine(a,budget_);j.assumptions.insert(item.first);}
            catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)throw;}
        }
        try {
            auto weights=fp::find_linear_weights(j,budget_);if(!weights)return {};
            auto proof=add({fp::Rule::Linear,{},fp::certificate_terms(j),{},{},std::move(*weights)});
            // Linear receives only positive affine facts. Discharge its
            // assumptions and reapply the actual proof of each fact; a fact
            // derived by conjunction elimination is not a new hypothesis.
            for(const auto& a:j.assumptions)proof=add({fp::Rule::ImpIntro,{proof},{a}});
            for(auto i=j.assumptions.rbegin();i!=j.assumptions.rend();++i)proof=add({fp::Rule::ImpElim,{proof,f.at(*i)}});
            return proof;
        }catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)throw;return {};}
    }
    std::optional<fp::ProofId> solve(Facts f,const fp::Term& g,std::size_t depth) {
        budget_.tick();if(depth>budget_.limits().depth)return {};
        if(f.count(g))return f.at(g);
        close(f,g);
        if(f.count(g))return f.at(g);
        auto key=std::make_pair(context(f),g);
        if(!active_.insert(key).second)return {};
        struct Guard {decltype(active_)& set;decltype(key) item;~Guard(){set.erase(item);}} guard{active_,key};
        if(g.op()==fp::Op::True)return add({fp::Rule::Truth});
        if(f.count(fp::Term::truth(false)))return add({fp::Rule::FalseElim,{f.at(fp::Term::truth(false))},{g}});
        if(g.op()==fp::Op::Equal&&fp::definitionally_equal(theory_,g.args()[0],g.args()[1],budget_))
            return add({fp::Rule::Convert,{},g.args()});
        switch(g.op()) {
        case fp::Op::Imp:case fp::Op::Not:{
            auto child=f;assume(child,g.args()[0]);
            auto p=solve(std::move(child),g.op()==fp::Op::Imp?g.args()[1]:fp::Term::truth(false),depth+1);
            if(p)return add({g.op()==fp::Op::Imp?fp::Rule::ImpIntro:fp::Rule::NotIntro,{*p},{g.args()[0]}});
            break;
        }
        case fp::Op::And:{
            auto l=solve(f,g.args()[0],depth+1);if(l){auto r=solve(f,g.args()[1],depth+1);if(r)return add({fp::Rule::AndIntro,{*l,*r}});}break;
        }
        case fp::Op::Or:{
            if(auto l=solve(f,g.args()[0],depth+1))return add({fp::Rule::OrLeft,{*l},{g.args()[1]}});
            if(auto r=solve(f,g.args()[1],depth+1))return add({fp::Rule::OrRight,{*r},{g.args()[0]}});
            break;
        }
        case fp::Op::Forall:{
            auto v=fresh(f,g,g.binder_type());
            if(auto p=solve(f,fp::instantiate(g,v,budget_),depth+1))return add({fp::Rule::ForallIntro,{*p},{v}});
            break;
        }
        case fp::Op::Exists:{
            for(const auto& v:terms(f,g))if(v.type()==g.binder_type()) {
                if(auto p=solve(f,fp::instantiate(g,v,budget_),depth+1))return add({fp::Rule::ExistsIntro,{*p},{g,v}});
            }
            break;
        }
        default:break;
        }
        if(auto p=linear_leaf(f,g))return p;
        // Left rules and modus ponens. For a disjunction we retain its
        // actual proof (which need not be a hypothesis) and discharge branch
        // assumptions in OrElim. Branch budgets are shared.
        for(const auto& entry:f) {
            budget_.tick();const auto& t=entry.first;auto id=entry.second;
            if(t.op()==fp::Op::Imp&& !f.count(t.args()[1])){
                if(auto p=solve(f,t.args()[0],depth+1)){
                    auto child=f;child.emplace(t.args()[1],add({fp::Rule::ImpElim,{id,*p}}));
                    if(auto r=solve(std::move(child),g,depth+1))return r;
                }
            }else if(t.op()==fp::Op::Not&&!f.count(t.args()[0])){
                if(auto p=solve(f,t.args()[0],depth+1)){
                    auto contradiction=add({fp::Rule::NotElim,{id,*p}});
                    return g.op()==fp::Op::False?contradiction:add({fp::Rule::FalseElim,{contradiction},{g}});
                }
            }else if(t.op()==fp::Op::Exists&&!eliminating_exists_.count(t)){
                auto v=fresh(f,g,t.binder_type());auto child=f;assume(child,fp::instantiate(t,v,budget_));
                eliminating_exists_.insert(t);
                struct Release{std::set<fp::Term>& active;fp::Term t;~Release(){active.erase(t);}} release{eliminating_exists_,t};
                if(auto proof=solve(std::move(child),g,depth+1))return add({fp::Rule::ExistsElim,{id,*proof},{v}});
            }else if(t.op()==fp::Op::Or&&!f.count(t.args()[0])&&!f.count(t.args()[1])){
                auto l=f,r=f;assume(l,t.args()[0]);assume(r,t.args()[1]);
                if(auto p=solve(std::move(l),g,depth+1))if(auto q=solve(std::move(r),g,depth+1))return add({fp::Rule::OrElim,{id,*p,*q}});
            }
        }
        return {};
    }
public:
    FocusedSearch(fp::Theory t,fp::Limits limits,std::vector<fp::Term> witnesses):theory_(std::move(t)),budget_(limits),witnesses_(std::move(witnesses)){}
    std::optional<fp::Certificate> prove(const fp::Judgment& j,const fp::Policy& policy) {
        budget_=fp::Budget(budget_.limits());nodes_.clear();active_.clear();eliminating_exists_.clear();
        classical_=policy.allow_classical&&theory_.logic()==fp::Logic::ClassicalHOL;
        theory_.validate(j,budget_);
        for(const auto& w:witnesses_)theory_.validate(w,budget_);
        Facts f;for(const auto& a:j.assumptions)assume(f,a);
        auto r=solve(std::move(f),j.conclusion,1);if(!r)return {};
        auto root=add({fp::Rule::Weaken,{*r},std::vector<fp::Term>(j.assumptions.begin(),j.assumptions.end())});
        auto cert=fp::compact_certificate(theory_,nodes_,root,j,budget_.limits());
        if(!fp::Kernel().check(theory_,cert,policy,budget_.limits()))return {};
        return cert;
    }
};
inline fp::Tactic focused(std::vector<fp::Term> witnesses={}) {
    return [witnesses=std::move(witnesses)](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l){return FocusedSearch(t,l,witnesses).prove(j,p);};
}
}
