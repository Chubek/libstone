#pragma once
#include "Exhaustive.hpp"

namespace henpeck::algorithms::synthesis::general {
// Operator semantics are ordinary typed HOL terms. A template's typed holes
// are replaced simultaneously with children; a bare hole implements an alias.
// Named sorts and higher-order operators are allowed through Theory.
struct Hole {p::Term variable;std::string nonterminal;};
struct Rule {p::Term semantics;std::vector<Hole> holes;};
struct Category {std::string name;p::Type type;std::vector<Rule> rules;};
struct Target {std::string name,start;std::vector<p::Term> formals;std::vector<Category> categories;};
struct Domain {std::vector<Target> targets;};
using Candidate=std::vector<p::Term>;
struct Call {std::size_t target;p::Term result;std::vector<p::Term> arguments;};
struct Problem {
    std::vector<p::Term> inputs;
    std::vector<Call> calls; // topological order, including zero-argument targets
    p::Judgment specification;
};
using Frontier=std::set<p::Term>;
using Refutations=std::map<Candidate,p::Values>;
inline void free_in(const p::Term& x,const std::set<p::Term>& allowed,p::Budget& b){
    std::set<p::Term> free;p::collect_free(x,free,b);
    for(const auto& v:free){b.tick();p::require(allowed.count(v)!=0,"unbound template variable");}
}
inline void add_variable(const p::Theory& t,const p::Term& v,std::set<p::Term>& scope,
                         std::set<std::string>& names,p::Budget& b){
    t.validate(v,b);
    p::require(v.op()==p::Op::Free&&!v.contains_local()&&names.insert(v.symbol()).second&&scope.insert(v).second,
               "duplicate or invalid free variable");
}
inline std::map<std::string,std::size_t> validate_target(const p::Theory& t,const Target& target,p::Budget& b){
    p::check_name(target.name);
    p::bounded(target.categories.size()<=b.limits().nodes&&target.formals.size()<=64,"target size limit");
    std::set<p::Term> formals;std::set<std::string> names;
    for(const auto& a:target.formals)add_variable(t,a,formals,names,b);
    std::map<std::string,std::size_t> ids;
    for(std::size_t i=0;i<target.categories.size();++i){
        const auto& c=target.categories[i];b.tick();p::check_name(c.name);t.validate_type(c.type,b);
        p::require(ids.emplace(c.name,i).second,"duplicate category");
    }
    p::require(ids.count(target.start)!=0,"unknown start category");
    for(const auto& c:target.categories)for(const auto& r:c.rules){
        b.tick();t.validate(r.semantics,b);
        p::require(r.semantics.type()==c.type,"rule result type mismatch");
        auto scope=formals;auto local=names;
        p::bounded(r.holes.size()<=64,"rule arity limit");
        for(const auto& h:r.holes){
            b.tick();auto it=ids.find(h.nonterminal);
            p::require(it!=ids.end()&&h.variable.type()==target.categories[it->second].type,"hole category/type mismatch");
            add_variable(t,h.variable,scope,local,b);
        }
        free_in(r.semantics,scope,b);
        // Every hole must actually occur. Otherwise phantom children can
        // change derivation height and make finite-frontier evidence ambiguous.
        std::set<p::Term> used;p::collect_free(r.semantics,used,b);
        for(const auto& h:r.holes)p::require(used.count(h.variable)!=0,"unused template hole");
    }
    return ids;
}
inline Frontier compile_target(const p::Theory& t,const Target& target,std::size_t height,p::Budget& b){
    auto ids=validate_target(t,target,b);
    // Cumulative derivation-height frontier. Alias rules are ordinary rules
    // here (each adds one layer), so bounds describe grammar derivations,
    // not the depth of the expanded HOL term.
    std::vector<Frontier> prior(ids.size());
    std::size_t prior_count=0;
    for(std::size_t h=1;h<=height;++h){
        std::vector<Frontier> next=prior;
        std::size_t cells=0,bytes=0;
        auto account=[&](const p::Term& x){
            p::bounded(cells<b.limits().nodes&&x.key().size()<=b.limits().bytes-bytes,"compiled frontier storage limit");
            ++cells;bytes+=x.key().size();
        };
        for(const auto& f:next)for(const auto& x:f){b.tick();account(x);}
        for(std::size_t i=0;i<target.categories.size();++i)
            for(const auto& rule:target.categories[i].rules){
                p::Substitution args;
                auto expand=[&](auto&& self,std::size_t pos)->void{
                    b.tick();b.depth(pos+1);
                    if(pos==rule.holes.size()){
                        auto term=p::substitute(rule.semantics,args,b);
                        b.depth(term.depth());t.validate(term,b);
                        if(!next[i].count(term)){account(term);next[i].insert(std::move(term));}
                        return;
                    }
                    const auto& hole=rule.holes[pos];
                    for(const auto& child:prior[ids.at(hole.nonterminal)]){
                        args.insert_or_assign(hole.variable,child);self(self,pos+1);
                    }
                    args.erase(hole.variable);
                };
                expand(expand,0);
            }
        prior=std::move(next);
        if(cells==prior_count)break;
        prior_count=cells;
    }
    return std::move(prior[ids.at(target.start)]);
}

// This plan is a partially evaluated synthesizer: domain-specific grammar
// validation and enumeration are performed once; queries supply the dynamic
// specification. No plugin can mutate or fabricate its frontier.
class Plan {
    p::Theory theory_;
    Domain domain_;
    std::size_t height_;
    std::vector<Frontier> frontiers_;
public:
    Plan(p::Theory theory,Domain domain,std::size_t height,p::Limits limits={})
        :theory_(std::move(theory)),domain_(std::move(domain)),height_(height){
        p::bounded(height>0&&height<=limits.depth,"plan height limit");
        p::require(!domain_.targets.empty(),"empty synthesis domain");
        p::bounded(domain_.targets.size()<=64,"target count limit");
        std::set<std::string> names;p::Budget b(limits);
        std::size_t cells=0,bytes=0;
        for(const auto& target:domain_.targets){
            p::require(names.insert(target.name).second,"duplicate target");
            auto f=compile_target(theory_,target,height_,b);
            for(const auto& term:f){
                p::bounded(cells<limits.nodes&&term.key().size()<=limits.bytes-bytes,"plan storage limit");
                ++cells;bytes+=term.key().size();
            }
            frontiers_.push_back(std::move(f));
        }
    }
    const p::Theory& theory()const{return theory_;}
    const Domain& domain()const{return domain_;}
    const std::vector<Frontier>& frontiers()const{return frontiers_;}
    std::size_t height()const{return height_;}
    void validate_problem(const Problem& q,p::Budget& b)const{
        p::bounded(q.inputs.size()<=64&&q.calls.size()<=256,"problem size limit");
        std::set<p::Term> scope;std::set<std::string> names;
        for(const auto& v:q.inputs)add_variable(theory_,v,scope,names,b);
        theory_.validate(q.specification,b);
        for(const auto& a:q.specification.assumptions)free_in(a,scope,b);
        std::vector<bool> used(domain_.targets.size(),false);
        for(const auto& call:q.calls){
            b.tick();p::require(call.target<domain_.targets.size(),"unknown call target");
            const auto& target=domain_.targets[call.target];
            const auto start=std::find_if(target.categories.begin(),target.categories.end(),[&](const auto& category){
                b.tick();return category.name==target.start;
            });
            p::require(start!=target.categories.end()&&call.result.type()==start->type&&
                       call.arguments.size()==target.formals.size(),"call signature mismatch");
            for(std::size_t j=0;j<target.formals.size();++j){
                const auto& arg=call.arguments[j];
                theory_.validate(arg,b);free_in(arg,scope,b);
                p::require(arg.type()==target.formals[j].type(),"call argument type mismatch");
            }
            add_variable(theory_,call.result,scope,names,b);
            used[call.target]=true;
        }
        p::require(std::all_of(used.begin(),used.end(),[](bool x){return x;}),"missing target application");
        free_in(q.specification.conclusion,scope,b);
    }
    p::Judgment goal(const Problem& q,const Candidate& candidate,p::Budget& b)const{
        p::require(candidate.size()==frontiers_.size(),"candidate target count mismatch");
        for(std::size_t i=0;i<candidate.size();++i){
            b.tick();p::require(frontiers_[i].count(candidate[i])!=0,"candidate outside bounded grammar");
        }
        validate_problem(q,b);
        p::Substitution instances;
        for(const auto& call:q.calls){
            const auto& formals=domain_.targets[call.target].formals;
            p::Substitution args;
            for(std::size_t j=0;j<formals.size();++j)
                args.emplace(formals[j],p::substitute(call.arguments[j],instances,b));
            auto instance=p::substitute(candidate[call.target],args,b);b.depth(instance.depth());
            instances.emplace(call.result,std::move(instance));
        }
        auto conclusion=p::substitute(q.specification.conclusion,instances,b);
        b.depth(conclusion.depth());
        p::bounded(conclusion.key().size()<=b.limits().bytes,"instantiated goal size limit");
        return {q.specification.assumptions,std::move(conclusion)};
    }
};

// Portable cost model over expanded HOL syntax (default: AST node count).
// Nonnegative weights are explicit, so replay can recompute the objective.
struct Cost {
    std::size_t default_weight=1;
    std::map<p::Op,std::size_t> weights;
    std::map<std::string,std::size_t> constants;
    std::size_t operator()(const Candidate& candidate,p::Budget& b)const{
        std::size_t total=0;
        auto visit=[&](auto&& self,const p::Term& x)->void{
            b.tick();auto i=weights.find(x.op());auto w=i==weights.end()?default_weight:i->second;
            if(x.op()==p::Op::Constant){auto c=constants.find(x.symbol());if(c!=constants.end())w=c->second;}
            p::bounded(w<=std::numeric_limits<std::size_t>::max()-total,"cost overflow");total+=w;
            for(const auto& a:x.args())self(self,a);
        };
        for(const auto& x:candidate)visit(visit,x);
        return total;
    }
};
template<class F> inline void tuples(const Plan& plan,p::Budget& b,F visit){
    Candidate c;
    auto descend=[&](auto&& self,std::size_t pos)->void{
        b.tick();b.depth(pos+1);
        if(pos==plan.frontiers().size()){visit(c);return;}
        for(const auto& term:plan.frontiers()[pos]){
            c.push_back(term);self(self,pos+1);c.pop_back();
        }
    };
    descend(descend,0);
}
inline bool verify(const Plan& plan,const Problem& problem,const Candidate& candidate,
                   const p::Certificate& cert,const p::Policy& policy={},p::Limits limits={}){
    try{
        p::Budget b(limits);
        if(cert.claim!=plan.goal(problem,candidate,b))return false;
        limits.steps-=b.used();return bool(p::Kernel().check(plan.theory(),cert,policy,limits));
    }catch(const p::Error&){return false;}
}
inline bool refutation(const Plan& plan,const Problem& q,const Candidate& c,const p::Values& values,p::Budget& b){
    if(plan.theory().logic()!=p::Logic::ClassicalHOL||!plan.theory().axioms().empty())return false;
    if(!std::all_of(q.inputs.begin(),q.inputs.end(),[](const auto& v){return scalar(v.type());}))return false;
    return valid_values(q.inputs,values,b)&&refutes(normalized(plan.theory(),plan.goal(q,c,b),b),values,b);
}
// Candidate providers (including inverse semantics/witness functions) are
// untrusted hints. They can prioritize a subset but never delete candidates.
// A portfolio of proof tactics can likewise only propose certificates.
using Witness=std::function<std::vector<Candidate>(const Plan&,const Problem&,const p::Limits&)>;
using Oracle=std::function<std::optional<p::Values>(const p::Judgment&,const p::Limits&)>;
enum class Order {Cost,Lexical};
struct Strategy {
    std::vector<Witness> witnesses;
    std::vector<p::Tactic> verifiers{default_verifier()};
    Oracle counterexample; // replaces default Headstone model search when supplied
    Order order=Order::Cost;
    bool optimize=true;
    std::size_t max_candidates=4096;
};
struct Evidence {
    std::optional<Candidate> candidate;
    std::optional<p::Certificate> proof;
    Refutations refutations;
    bool optimal=false;
    bool infeasible=false;
};
struct Outcome {p::Diagnostic diagnostic{p::Status::Unknown,"no checked candidate",{}};Evidence evidence;};
template<class CostModel=Cost>
inline p::Diagnostic replay(const Plan& plan,const Problem& q,const CostModel& cost,const Evidence& e,
                            const p::Policy& policy={},p::Limits limits={}){
    try{
        p::Budget b(limits);
        p::require(bool(e.candidate)==bool(e.proof)&&!(e.infeasible&&e.candidate)&&!(e.optimal&&!e.candidate),"invalid evidence flags");
        if(e.infeasible)plan.validate_problem(q,b);
        auto status=p::Status::Checked;
        if(e.candidate){
            p::require(e.proof->claim==plan.goal(q,*e.candidate,b),"wrong candidate claim");
            auto local=limits;local.steps-=b.used();
            auto checked=p::Kernel().check(plan.theory(),*e.proof,policy,local);
            if(!checked)return checked.diagnostic;
            b.tick(checked.steps);status=checked.diagnostic.status;
        }
        p::require(e.candidate||e.infeasible,"no evidence to replay");
        using Score=decltype(cost(std::declval<const Candidate&>(),b));
        std::optional<Score> bound;
        if(e.candidate)bound=cost(*e.candidate,b);
        std::size_t expected=0;
        if(e.optimal||e.infeasible)tuples(plan,b,[&](const Candidate& c){
            if(e.optimal&&!(cost(c,b)<*bound))return;
            auto i=e.refutations.find(c);p::require(i!=e.refutations.end(),"missing cost/exhaustion witness");
            p::require(refutation(plan,q,c,i->second,b),"invalid cost/exhaustion witness");
            ++expected;
        });
        p::require(expected==e.refutations.size(),"extraneous cost/exhaustion witness");
        return {status,
                e.optimal?"bounded cost optimum":e.infeasible?"bounded grammar infeasible":"candidate replayed",{}};
    }catch(const p::Error& err){return {err.status(),err.what(),{}};}
    catch(const std::bad_alloc&){return {p::Status::ResourceLimit,"allocation failure",{}};}
}
template<class CostModel=Cost>
inline Outcome solve(const Plan& plan,const Problem& q,const CostModel& cost={},const Strategy& strategy={},
                     const p::Policy& policy={},p::Limits limits={},const std::vector<Candidate>* prepared=nullptr){
    Outcome out;
    try{
        p::Budget b(limits);
        using Score=decltype(cost(std::declval<const Candidate&>(),b));
        std::map<Candidate,Score> all;
        std::size_t bytes=0;
        auto admit=[&](const Candidate& c){
            b.tick();
            p::bounded(all.size()<strategy.max_candidates&&all.size()<limits.nodes,"candidate tuple limit");
            for(const auto& term:c){
                p::bounded(term.key().size()<=limits.bytes-bytes,"candidate tuple byte limit");bytes+=term.key().size();
            }
            (void)plan.goal(q,c,b);
            p::require(all.emplace(c,cost(c,b)).second,"duplicate prepared candidate");
        };
        bool complete=true;
        if(prepared){
            for(const auto& c:*prepared)admit(c);
            std::size_t product=1;
            for(const auto& f:plan.frontiers()){
                if(f.empty()){product=0;break;}
                if(product>all.size()/f.size()){complete=false;break;}
                product*=f.size();
            }
            complete=complete&&product==all.size();
        }else tuples(plan,b,admit);
        if(all.empty()){
            // A missing prepared candidate proves nothing. An empty
            // grammar frontier, recomputed by Plan, makes the product empty.
            if(std::any_of(plan.frontiers().begin(),plan.frontiers().end(),[](const auto& f){return f.empty();})){
                Evidence exhaustion;
                exhaustion.infeasible=true;
                auto local=limits;local.steps-=b.used();
                out.diagnostic=replay(plan,q,cost,exhaustion,policy,local);
                if(out.diagnostic.status==p::Status::Checked)out.evidence=std::move(exhaustion);
            }else plan.validate_problem(q,b);
            return out;
        }
        std::set<Candidate> hinted;
        for(const auto& witness:strategy.witnesses){
            b.tick();auto local=limits;local.steps-=b.used();
            auto suggestions=witness(plan,q,local);
            p::bounded(suggestions.size()<=limits.nodes,"witness result limit");
            for(const auto& c:suggestions){b.tick();if(all.count(c))hinted.insert(c);}
        }
        std::vector<Candidate> order;
        if(prepared)order=*prepared;
        else for(const auto& entry:all)order.push_back(entry.first);
        if(prepared){
            std::stable_partition(order.begin(),order.end(),[&](const auto& c){return hinted.count(c)!=0;});
        }else std::sort(order.begin(),order.end(),[&](const auto& a,const auto& c){
            if(hinted.count(a)!=hinted.count(c))return hinted.count(a)>hinted.count(c);
            if(strategy.order==Order::Cost){
                if(all.at(a)<all.at(c))return true;
                if(all.at(c)<all.at(a))return false;
            }
            return a<c;
        });
        Refutations denied;std::vector<p::Values> bank;
        std::size_t witness_bytes=0;
        for(const auto& c:order){
            b.tick();
            if(out.evidence.candidate&&!(all.at(c)<all.at(*out.evidence.candidate)))continue;
            auto goal=plan.goal(q,c,b);
            std::optional<p::Values> model;
            for(const auto& v:bank)if(refutation(plan,q,c,v,b)){model=v;break;}
            if(!model&&strategy.counterexample){
                auto local=limits;local.steps-=b.used();
                auto value=strategy.counterexample(goal,local);
                if(value&&refutation(plan,q,c,*value,b))model=std::move(value);
            }
            if(!model&&plan.theory().logic()==p::Logic::ClassicalHOL&&plan.theory().axioms().empty()&&
               std::all_of(q.inputs.begin(),q.inputs.end(),[](const auto& v){return scalar(v.type());})){
                // Sampling works even for wide bitvectors and integer inputs.
                // A finite oracle assignment cap is inconclusive, not a
                // reason to suppress the proof portfolio for this candidate.
                Query samples{{},q.inputs,q.inputs.empty()?p::Term::free("$sample",p::Type::boolean()):q.inputs.front(),goal};
                auto domains=sample_domains(samples,SearchLimits{},b);
                const auto normal=normalized(plan.theory(),goal,b);
                auto value=sample_counterexample(normal,samples,domains,256,b);
                if(value&&refutation(plan,q,c,*value,b))model=std::move(value);
                if(!model&&!strategy.counterexample){
                    value=detail::headstone_model(normal,q.inputs,b);
                    if(value&&valid_values(q.inputs,*value,b)&&refutes(normal,*value,b))model=std::move(value);
                }
                if(!model&&std::all_of(q.inputs.begin(),q.inputs.end(),[](const auto& v){
                    return v.type().kind()==p::Sort::Bool||v.type().kind()==p::Sort::BitVector;
                })){
                    auto local=limits;local.steps=std::min<std::size_t>(limits.steps-b.used(),50000);
                    p::Budget fb(local);
                    try{
                        auto finite=p::finite_decide(plan.theory(),goal,fb);
                        if(finite.status==p::Status::Counterexample){
                            for(const auto& v:q.inputs)finite.witness.emplace(v,p::Integer(0));
                            if(refutation(plan,q,c,finite.witness,b))model=std::move(finite.witness);
                        }
                    }catch(const p::Error& err){
                        if(err.status()!=p::Status::Unknown&&err.status()!=p::Status::ResourceLimit)throw;
                    }
                    b.tick(fb.used());
                }
            }
            if(model){
                for(const auto& x:c)count_refutation(x,*model,witness_bytes,b);
                denied.emplace(c,*model);bank.push_back(std::move(*model));continue;
            }
            for(const auto& tactic:strategy.verifiers){
                auto local=limits;local.steps=std::min<std::size_t>(limits.steps-b.used(),50000);
                b.tick(local.steps);
                std::optional<p::Certificate> cert;
                try{cert=p::run_tactic(tactic,plan.theory(),goal,policy,local);}
                catch(const p::Error& err){
                    if(err.status()!=p::Status::Unknown&&err.status()!=p::Status::ResourceLimit)throw;
                    continue;
                }
                if(!cert||cert->claim!=goal)continue;
                local.steps=std::min<std::size_t>(limits.steps-b.used(),50000);b.tick(local.steps);
                auto checked=p::Kernel().check(plan.theory(),*cert,policy,local);
                if(!checked)continue;
                out.evidence.candidate=c;out.evidence.proof=std::move(cert);
                out.diagnostic={checked.diagnostic.status,"candidate checked; optimality not established",{}};
                break;
            }
            if(out.evidence.candidate&&!strategy.optimize)break;
        }
        if(out.evidence.candidate){
            if(strategy.optimize){
                const auto best=all.at(*out.evidence.candidate);
                bool optimal=complete;
                for(const auto& entry:all)if(entry.second<best&&!denied.count(entry.first)){optimal=false;break;}
                if(optimal){
                    out.evidence.optimal=true;
                    for(const auto& entry:denied)if(all.at(entry.first)<best)out.evidence.refutations.insert(entry);
                }
            }
        }else if(complete&&denied.size()==all.size()){
            out.evidence.infeasible=true;out.evidence.refutations=std::move(denied);
        }else return out;
        auto local=limits;local.steps-=b.used();
        auto checked=replay(plan,q,cost,out.evidence,policy,local);
        if(checked.status==p::Status::ResourceLimit&&out.evidence.candidate){
            out.evidence.optimal=false;out.evidence.refutations.clear();
            return out; // exact candidate already replayed before optimization
        }
        out.diagnostic=std::move(checked);
        if(out.diagnostic.status!=p::Status::Checked&&out.diagnostic.status!=p::Status::AxiomDependent)out.evidence={};
    }catch(const p::Error& err){
        if(err.status()==p::Status::ResourceLimit&&out.evidence.candidate&&out.evidence.proof){
            out.evidence.optimal=false;out.evidence.refutations.clear();
            return out;
        }
        out.diagnostic={err.status(),err.what(),{}};out.evidence={};
    }catch(const std::bad_alloc&){out.diagnostic={p::Status::ResourceLimit,"allocation failure",{}};out.evidence={};}
    return out;
}
}
