#pragma once
#include "../Congruence/Congruence.hpp"
#include <functional>
namespace henpeck::algorithms::rewriting {
namespace fp=Firestone::proof;
using congruence::ProofArena;
using Position=fp::Position;
using Subst=fp::Substitution;

inline void variables(const fp::Term& t,const std::set<fp::Term>& parameters,
                      std::map<fp::Term,std::size_t>& counts,fp::Budget& b){
    b.tick(); b.depth(t.depth());
    if(parameters.count(t)){++counts[t];return;}
    fp::require(!fp::is_binder(t.op())&&t.op()!=fp::Op::Bound,"unsupported binder in rewrite rule");
    for(const auto& a:t.args())variables(a,parameters,counts,b);
}
inline std::size_t size(const fp::Term& t,fp::Budget& b){
    b.tick();std::size_t n=1;
    if(!fp::is_binder(t.op()))for(const auto& a:t.args()){auto s=size(a,b);fp::bounded(n<=b.limits().nodes&&s<=b.limits().nodes-n,"rewrite size limit");n+=s;}
    return n;
}
// A unit-weight Knuth--Bendix reduction order with fixed symbol
// precedence and lexicographic argument status. All symbols have positive
// weight; on the finite signature of a rewrite system plus its input this
// is a well-founded simplification order. Binders are opaque rigid symbols.
inline void occurrences(const fp::Term& t,const std::set<fp::Term>& parameters,
                        std::map<fp::Term,std::size_t>& counts,fp::Budget& b){
    b.tick();
    if(parameters.count(t)){++counts[t];return;}
    if(!fp::is_binder(t.op()))for(const auto& child:t.args())occurrences(child,parameters,counts,b);
}
inline std::tuple<fp::Op,fp::Type,std::string> precedence(const fp::Term& t){
    return {t.op(),t.type(),t.args().empty()||fp::is_binder(t.op())?t.key():std::string{}};
}
inline bool greater(const fp::Term& from,const fp::Term& to,const std::set<fp::Term>& params,fp::Budget& b){
    b.tick();
    if(from==to||params.count(from))return false;
    std::map<fp::Term,std::size_t> l,r;
    occurrences(from,params,l,b);occurrences(to,params,r,b);
    for(const auto& p:r)if(l[p.first]<p.second)return false;
    auto lw=size(from,b),rw=size(to,b);
    if(lw!=rw)return lw>rw;
    if(params.count(to))return false;
    auto a=precedence(from),d=precedence(to);
    if(a!=d)return d<a;
    if(fp::is_binder(from.op()))return false;
    for(std::size_t i=0;i<from.args().size();++i)
        if(from.args()[i]!=to.args()[i])return greater(from.args()[i],to.args()[i],params,b);
    return false;
}
inline bool decreases(const fp::Term& from,const fp::Term& to,const std::set<fp::Term>& params,fp::Budget& b){
    std::map<fp::Term,std::size_t> l,r;
    // Validate the schematic profile, rather than permitting captures
    // inside binder terms. Every universal parameter must be matched.
    variables(from,params,l,b);variables(to,params,r,b);
    for(const auto& p:params)if(!l.count(p)||r[p]>l[p])return false;
    return greater(from,to,params,b);
}
inline fp::Term fresh(const fp::Type& type,std::set<fp::Term>& used,fp::Budget& b){
    for(std::size_t i=0;;++i){b.tick();auto t=fp::Term::free("$rw"+std::to_string(i),type);if(used.insert(t).second)return t;}
}
inline bool match(const fp::Term& pattern,const fp::Term& target,const std::set<fp::Term>& parameters,
                  Subst& env,fp::Budget& b){
    b.tick();
    if(pattern.type()!=target.type())return false;
    if(parameters.count(pattern)){
        auto i=env.find(pattern);
        if(i==env.end()){env.emplace(pattern,target);return true;}
        return i->second==target;
    }
    if(pattern.args().empty()||fp::is_binder(pattern.op()))return pattern==target;
    if(pattern.op()!=target.op()||
       pattern.args().size()!=target.args().size())return false;
    for(std::size_t i=0;i<pattern.args().size();++i)
        if(!match(pattern.args()[i],target.args()[i],parameters,env,b))return false;
    return true;
}

class Rule {
    fp::Term left_,right_;
    std::vector<fp::Term> params_;
    fp::Certificate evidence_;
    bool reverse_;
    Rule(fp::Term a,fp::Term b,std::vector<fp::Term> params,fp::Certificate evidence,bool reverse)
        :left_(std::move(a)),right_(std::move(b)),params_(std::move(params)),evidence_(std::move(evidence)),reverse_(reverse){}
public:
    const auto& left()const{return left_;}const auto& right()const{return right_;}
    const auto& parameters()const{return params_;}const auto& evidence()const{return evidence_;}
    bool reversed()const{return reverse_;}
    std::set<fp::Term> parameter_set()const{return {params_.begin(),params_.end()};}
    // Instantiate outer universal binders into explicitly fresh pattern variables.
    // Free symbols in a schema are rigid. Arbitrary free assumptions may not be
    // substituted (that would change the context).
    static std::optional<Rule> orient(const fp::Theory& t,fp::Certificate evidence,const fp::Context& context,
                                      fp::Budget& b,const fp::Policy& policy={}){
        fp::require(std::includes(context.begin(),context.end(),evidence.claim.assumptions.begin(),evidence.claim.assumptions.end()),"rewrite rule scope mismatch");
        auto checked=fp::Kernel().check(t,evidence,policy,b.limits());
        if(!checked)throw fp::Error(checked.diagnostic.message,checked.diagnostic.status);
        b.tick(checked.steps);
        auto term=evidence.claim.conclusion;
        std::set<fp::Term> used;
        fp::collect_free(term,used,b);
        for(const auto& a:context)fp::collect_free(a,used,b);
        std::vector<fp::Term> params;
        while(term.op()==fp::Op::Forall){
            auto v=fresh(term.binder_type(),used,b);
            term=fp::instantiate(term,v,b);params.push_back(v);
        }
        fp::require(term.op()==fp::Op::Equal,"rewrite rule is not an equation");
        auto a=term.args()[0],d=term.args()[1];
        std::set<fp::Term> vars(params.begin(),params.end());
        if(decreases(a,d,vars,b))return Rule(a,d,std::move(params),std::move(evidence),false);
        if(decreases(d,a,vars,b))return Rule(d,a,std::move(params),std::move(evidence),true);
        return {};
    }
    static std::optional<Rule> assumption(const fp::Theory& t,const fp::Term& eq,
                                            const fp::Context& context,fp::Budget& b,const fp::Policy& p={}){
        fp::require(context.count(eq)!=0,"rewrite assumption not present");
        auto cert=fp::certificate(t,{{fp::Rule::Assume,{}, {eq}}},0,{{eq},eq},b.limits());
        return orient(t,std::move(cert),context,b,p);
    }
    fp::ProofId instantiate(ProofArena& arena,fp::ProofId rule,const Subst& env)const{
        for(const auto& p:params_){
            auto i=env.find(p);fp::require(i!=env.end(),"missing rule parameter");
            rule=arena.add({fp::Rule::ForallElim,{rule},{i->second}});
        }
        if(reverse_)rule=arena.add({fp::Rule::Sym,{rule}});
        return rule;
    }
};

struct NormalForm {fp::Term term;fp::Certificate proof;std::size_t steps,work;};
class Rewriter {
    fp::Theory theory_;fp::Context context_;fp::Policy policy_;fp::Limits limits_;
    std::vector<Rule> rules_;
    struct Search {
        const Rewriter& owner;
        fp::Budget budget;
        ProofArena arena;
        std::vector<fp::ProofId> evidence;
        std::size_t steps=0;
        Search(const Rewriter& r):owner(r),budget(r.limits_),arena(r.theory_,budget,r.policy_){
            for(const auto& rule:r.rules_)evidence.push_back(arena.import(rule.evidence(),r.context_));
        }
        std::pair<fp::Term,fp::ProofId> rewrite(const fp::Term& input,std::size_t depth){
            budget.tick();budget.depth(depth);
            auto current=input;
            auto proof=arena.add({fp::Rule::Refl,{}, {input}});
            for(;;){
                if(!fp::is_binder(current.op())&&!current.args().empty()){
                    std::vector<fp::Term> children;std::vector<fp::ProofId> premises;
                    for(const auto& child:current.args()){
                        auto result=rewrite(child,depth+1);
                        children.push_back(result.first);premises.push_back(result.second);
                    }
                    auto next=fp::rebuild(current,std::move(children));
                    if(next!=current){auto p=arena.add({fp::Rule::Congruence,std::move(premises),{current,next}});
                        proof=arena.add({fp::Rule::Trans,{proof,p}});current=next;}
                }
                bool changed=false;
                for(std::size_t i=0;i<owner.rules_.size();++i){
                    const auto& r=owner.rules_[i];Subst env;
                    if(!match(r.left(),current,r.parameter_set(),env,budget))continue;
                    auto next=fp::substitute(r.right(),env,budget);
                    fp::require(greater(current,next,{},budget),"nondecreasing rewrite instance");
                    auto p=r.instantiate(arena,evidence[i],env);
                    proof=arena.add({fp::Rule::Trans,{proof,p}});current=next;++steps;changed=true;break;
                }
                if(!changed)return {current,proof};
            }
        }
    };
public:
    explicit Rewriter(fp::Theory theory,fp::Context context={},fp::Policy policy={},fp::Limits limits={})
        :theory_(std::move(theory)),context_(std::move(context)),policy_(std::move(policy)),limits_(limits){}
    void add(Rule rule){
        fp::Budget b(limits_);auto checked=Rule::orient(theory_,rule.evidence(),context_,b,policy_);
        fp::require(bool(checked),"unorientable rewrite rule");
        fp::bounded(rules_.size()<limits_.nodes,"rewrite rule limit");
        rules_.push_back(std::move(*checked));
    }
    const auto& rules()const{return rules_;}
    NormalForm normalize(const fp::Term& input)const{
        Search s(*this);theory_.validate(input,s.budget);
        auto [term,root]=s.rewrite(input,1);
        auto proof=s.arena.finish(root,{context_,fp::equal(input,term)});
        return {std::move(term),std::move(proof),s.steps,s.budget.used()};
    }
};

inline fp::Term resolve(const fp::Term& t,const Subst& env,fp::Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);
    auto i=env.find(t);if(i!=env.end()&&i->second!=t)return resolve(i->second,env,b,depth+1);
    if(fp::is_binder(t.op())||t.args().empty())return t;
    std::vector<fp::Term> a;
    for(const auto& c:t.args())a.push_back(resolve(c,env,b,depth+1));
    return fp::rebuild(t,std::move(a));
}
inline bool unify(const fp::Term& a,const fp::Term& d,const std::set<fp::Term>& variables,Subst& env,fp::Budget& b){
    b.tick();auto x=resolve(a,env,b),y=resolve(d,env,b);
    if(x==y)return true;
    if(x.type()!=y.type())return false;
    if(variables.count(y)&&!variables.count(x))std::swap(x,y);
    if(variables.count(x)){
        if(fp::occurs_free(y,x,b))return false;
        env.insert_or_assign(x,y);return true;
    }
    if(x.op()!=y.op()||fp::is_binder(x.op())||x.args().empty()||x.args().size()!=y.args().size())return false;
    for(std::size_t i=0;i<x.args().size();++i)
        if(!unify(x.args()[i],y.args()[i],variables,env,b))return false;
    return true;
}
inline fp::ProofId lift(ProofArena& arena,const fp::Term& old,const fp::Term& next,
                        const Position& position,std::size_t depth,fp::ProofId equality){
    if(depth==position.size())return equality;
    fp::require(!fp::is_binder(old.op())&&position[depth]<old.args().size(),"invalid rewrite path");
    std::vector<fp::ProofId> premises;
    for(std::size_t i=0;i<old.args().size();++i)
        premises.push_back(i==position[depth]?lift(arena,old.args()[i],next.args()[i],position,depth+1,equality):
                           arena.add({fp::Rule::Refl,{}, {old.args()[i]}}));
    return arena.add({fp::Rule::Congruence,std::move(premises),{old,next}});
}

struct CompletionResult {
    enum class Status {Saturated,Incomplete,ResourceLimit};
    Status status;
    std::vector<Rule> rules;
    std::vector<fp::Certificate> unresolved;
    std::size_t overlaps=0;
};
struct CompletionLimits {std::size_t passes=8,rules=64,overlaps=1024;};
class Completion {
    fp::Theory theory_;fp::Context context_;fp::Policy policy_;fp::Limits limits_;CompletionLimits cap_;
    struct Renamed {
        fp::Term left,right;
        std::vector<fp::Term> vars;
        Subst renaming;
    };
    static Renamed rename(const Rule& rule,std::set<fp::Term>& used,fp::Budget& b){
        Subst env;std::vector<fp::Term> vs;
        for(const auto& v:rule.parameters()){auto n=fresh(v.type(),used,b);env.emplace(v,n);vs.push_back(n);}
        return {fp::substitute(rule.left(),env,b),fp::substitute(rule.right(),env,b),std::move(vs),std::move(env)};
    }
    static std::vector<std::pair<Position,fp::Term>> positions(const fp::Term& t,const std::set<fp::Term>& vars,fp::Budget& budget){
        std::vector<std::pair<Position,fp::Term>> out;Position path;
        std::function<void(const fp::Term&)> walk=[&](const fp::Term& n){
            budget.tick();budget.depth(path.size()+1);
            if(vars.count(n)||fp::is_binder(n.op()))return;
            out.emplace_back(path,n);
            for(std::size_t i=0;i<n.args().size();++i){path.push_back(i);walk(n.args()[i]);path.pop_back();}
        };
        walk(t);return out;
    }
public:
    explicit Completion(fp::Theory theory,fp::Context context={},fp::Policy policy={},fp::Limits limits={},CompletionLimits cap={})
        :theory_(std::move(theory)),context_(std::move(context)),policy_(std::move(policy)),limits_(limits),cap_(cap){}
    CompletionResult run(const std::vector<fp::Certificate>& equations)const{
        CompletionResult out{CompletionResult::Status::Incomplete,{},{},0};
        fp::Budget budget(limits_);
        std::vector<fp::Certificate> pending;
        try{
            for(const auto& eq:equations){
                auto rule=Rule::orient(theory_,eq,context_,budget,policy_);
                if(rule){
                    fp::bounded(out.rules.size()<cap_.rules,"completion rule limit");
                    out.rules.push_back(std::move(*rule));
                }else{
                    // Orientation already checked the certificate. An
                    // identical fork needs neither a rule nor further work.
                    auto equality=eq.claim.conclusion;
                    while(equality.op()==fp::Op::Forall)equality=equality.args()[0];
                    if(equality.args()[0]!=equality.args()[1])out.unresolved.push_back(eq);
                }
            }
            // Recompute critical overlaps after adding new rules. Termination
            // of each rule follows from the reduction order, but bounded
            // saturation itself is not a trusted confluence theorem.
            for(std::size_t pass=0;pass<cap_.passes;++pass){
                pending.clear();
                Rewriter normal(theory_,context_,policy_,limits_);
                for(const auto& r:out.rules)normal.add(r);
                const auto old_count=out.rules.size();bool added=false;
                for(std::size_t i=0;i<old_count&&!added;++i)for(std::size_t j=0;j<old_count&&!added;++j){
                    const auto &outer=out.rules[i],&inner=out.rules[j];
                    std::set<fp::Term> used;
                    for(const auto& a:context_)fp::collect_free(a,used,budget);
                    for(const auto& t:{outer.left(),outer.right(),inner.left(),inner.right()})fp::collect_free(t,used,budget);
                    auto a=rename(outer,used,budget),d=rename(inner,used,budget);
                    std::set<fp::Term> all(a.vars.begin(),a.vars.end());all.insert(d.vars.begin(),d.vars.end());
                    for(const auto& item:positions(a.left,all,budget)){
                        fp::bounded(out.overlaps<cap_.overlaps,"completion overlap limit");++out.overlaps;
                        Subst m;
                        if(!unify(item.second,d.left,all,m,budget))continue;
                        auto overlap=resolve(a.left,m,budget);
                        auto top=resolve(a.right,m,budget),from=resolve(d.left,m,budget),to=resolve(d.right,m,budget);
                        auto nested=fp::replace_at(overlap,item.first,0,from,to,budget);
                        if(top==nested)continue;
                        auto n1=normal.normalize(top),n2=normal.normalize(nested);
                        budget.tick(n1.work);budget.tick(n2.work);
                        if(n1.term==n2.term)continue;
                        ProofArena arena(theory_,budget,policy_);
                        auto o=arena.import(outer.evidence(),context_),in=arena.import(inner.evidence(),context_);
                        Subst ao,di;
                        for(const auto& v:outer.parameters())ao.emplace(v,resolve(a.renaming.at(v),m,budget));
                        for(const auto& v:inner.parameters())di.emplace(v,resolve(d.renaming.at(v),m,budget));
                        auto ptop=outer.instantiate(arena,o,ao),pin=inner.instantiate(arena,in,di);
                        auto pnested=lift(arena,overlap,nested,item.first,0,pin);
                        auto fork=arena.add({fp::Rule::Trans,{arena.add({fp::Rule::Sym,{ptop}}),pnested}});
                        auto p1=arena.import(n1.proof,context_),p2=arena.import(n2.proof,context_);
                        auto root=arena.add({fp::Rule::Trans,{arena.add({fp::Rule::Sym,{p1}}),fork}});
                        root=arena.add({fp::Rule::Trans,{root,p2}});
                        auto conclusion=fp::equal(n1.term,n2.term);
                        // Preserve exact assumptions; generalize only fresh
                        // overlap variables occurring in the resulting equation.
                        for(auto v=all.rbegin();v!=all.rend();++v)if(fp::occurs_free(conclusion,*v,budget)){
                            root=arena.add({fp::Rule::ForallIntro,{root},{*v}});
                            conclusion=fp::abstract(fp::Op::Forall,*v,conclusion,budget);
                        }
                        auto cert=arena.finish(root,{context_,conclusion});
                        auto rule=Rule::orient(theory_,cert,context_,budget,policy_);
                        if(rule){fp::bounded(out.rules.size()<cap_.rules,"completion rule limit");
                            out.rules.push_back(std::move(*rule));added=true;break;}
                        pending.push_back(std::move(cert));
                    }
                }
                if(!added){
                    if(out.unresolved.empty()&&pending.empty())out.status=CompletionResult::Status::Saturated;
                    break;
                }
            }
        }catch(const fp::Error& e){
            if(e.status()!=fp::Status::ResourceLimit)throw;
            out.status=CompletionResult::Status::ResourceLimit;
        }
        out.unresolved.insert(out.unresolved.end(),std::make_move_iterator(pending.begin()),std::make_move_iterator(pending.end()));
        return out;
    }
};

inline fp::Tactic tactic(){
    return [](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l)->std::optional<fp::Certificate>{
        if(j.conclusion.op()!=fp::Op::Equal)return {};
        fp::Budget b(l);Rewriter r(t,j.assumptions,p,l);
        for(auto eq:j.assumptions){
            auto body=eq;while(body.op()==fp::Op::Forall)body=body.args()[0];
            if(body.op()!=fp::Op::Equal)continue;
            try{auto rule=Rule::assumption(t,eq,j.assumptions,b,p);if(rule)r.add(std::move(*rule));}
            catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)throw;}
        }
        auto a=r.normalize(j.conclusion.args()[0]),d=r.normalize(j.conclusion.args()[1]);
        if(a.term!=d.term)return {};
        ProofArena arena(t,b,p);
        auto x=arena.import(a.proof,j.assumptions),y=arena.import(d.proof,j.assumptions);
        return arena.finish(arena.add({fp::Rule::Trans,{x,arena.add({fp::Rule::Sym,{y}})}}),j);
    };
}
}
