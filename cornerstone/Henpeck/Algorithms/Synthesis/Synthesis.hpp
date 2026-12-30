#pragma once
#include <libproof/LibProof.hpp>
#include "../../Solvers/Focused.hpp"
#include "../../Solvers/SatProof.hpp"
#include "HeadstoneModels.hpp"
#ifdef HENPECK_WITH_SIMDETTE
#include "SimdSampler.hpp"
#endif
#include <functional>
#include <string_view>

namespace henpeck::algorithms::synthesis {
namespace p=Firestone::proof;

// SyGuS-style typed nonterminals. A production is a leaf terminal
// (literal or declared input), an operator, or a reference to a nonterminal.
// Grammar membership is reconstructed from the candidate itself, not from
// a search trace or a claim made by the untrusted generator.
struct Production {
    std::optional<p::Term> terminal;
    std::optional<p::Op> op;
    std::vector<std::string> children;
    static Production leaf(p::Term x){return {std::move(x),{}, {}};}
    static Production operation(p::Op op,std::vector<std::string> children){return {{},op,std::move(children)};}
    static Production reference(std::string child){return {{},{},{std::move(child)}};}
};
struct Nonterminal {
    std::string name;
    p::Type type;
    std::vector<Production> productions;
};
struct Grammar { std::string start;std::vector<Nonterminal> nonterminals; };
struct Application {
    p::Term placeholder;
    std::vector<p::Term> arguments;
};
struct FunctionTemplate {
    std::vector<p::Term> parameters;
    std::vector<Application> applications; // inner calls precede their users
};
struct Query {
    Grammar grammar;
    std::vector<p::Term> inputs;
    p::Term result;
    p::Judgment specification; // assumptions may depend on inputs, never calls/result
    std::optional<FunctionTemplate> function={}; // otherwise substitute result directly
};
struct SearchLimits {
    std::size_t depth=5,terms=4096,attempts=200000,verifications=1024;
    std::size_t sample_assignments=256;
    std::vector<std::int64_t> integer_samples{0,1,-1,2,-2,3,-3};
};

inline bool scalar(const p::Type& type){return type.kind()==p::Sort::Bool||p::numeric(type.kind());}
inline bool supported(p::Op op){
    switch(op){
    case p::Op::Not:case p::Op::And:case p::Op::Or:case p::Op::Imp:case p::Op::Equal:
    case p::Op::Neg:case p::Op::Succ:case p::Op::Add:case p::Op::Sub:case p::Op::Mul:
    case p::Op::Lt:case p::Op::Le:
    case p::Op::BvNot:case p::Op::BvAnd:case p::Op::BvOr:case p::Op::BvXor:
    case p::Op::BvShl:case p::Op::BvLShr:case p::Op::BvUlt:case p::Op::BvUle:return true;
    default:return false;
    }
}
inline p::Term scalar_zero(const p::Type& type){
    return type.kind()==p::Sort::Bool?p::Term::truth(false):p::Term::number(p::Integer(0),type);
}

// Immutable validated index, local to the consuming operation. This class
// owns the grammar/query so callbacks cannot change validated productions.
class CheckedGrammar {
    Query query_;
    std::map<std::string,std::size_t> ids_;
    std::vector<std::vector<std::size_t>> alias_parents_;
    std::vector<bool> live_;
    std::size_t start_=0;
public:
    explicit CheckedGrammar(Query query,const p::Theory& t,p::Budget& b):query_(std::move(query)){
        const auto& g=query_.grammar;
        p::require(!g.nonterminals.empty(),"empty synthesis grammar");
        p::bounded(g.nonterminals.size()<=std::min<std::size_t>(128,b.limits().nodes),"grammar nonterminal limit");
        p::bounded(query_.inputs.size()<=64,"synthesis input limit");
        std::set<p::Term> vars;
        std::set<std::string> names;
        for(const auto& v:query_.inputs){
            t.validate(v,b);
            p::require(v.op()==p::Op::Free&&!v.contains_local()&&scalar(v.type())&&vars.insert(v).second&&names.insert(v.symbol()).second,"invalid or duplicate synthesis input");
        }
        t.validate(query_.result,b);
        p::require(query_.result.op()==p::Op::Free&&!query_.result.contains_local()&&scalar(query_.result.type())&&!vars.count(query_.result)&&!names.count(query_.result.symbol()),"invalid synthesis result metavariable");
        t.validate(query_.specification,b);
        std::set<p::Term> free;
        for(const auto& a:query_.specification.assumptions)p::collect_free(a,free,b);
        for(const auto& v:free)p::require(vars.count(v)!=0,"assumption refers to undeclared input or result");
        auto terminals=vars;
        auto scope=vars;
        if(query_.function){
            const auto& fn=*query_.function;
            p::bounded(fn.parameters.size()<=64&&fn.applications.size()<=std::min<std::size_t>(256,b.limits().nodes),
                       "synthesis function template limit");
            terminals.clear();
            std::set<std::string> formal_names;
            for(const auto& formal:fn.parameters){
                t.validate(formal,b);
                p::require(formal.op()==p::Op::Free&&scalar(formal.type())&&!formal.contains_local()&&
                           formal_names.insert(formal.symbol()).second,"invalid or duplicate function formal");
                terminals.insert(formal);
            }
            p::require(!fn.applications.empty()&&fn.applications.front().placeholder==query_.result,
                       "missing first synthesis application");
            for(const auto& call:fn.applications){
                t.validate(call.placeholder,b);
                p::require(call.placeholder.op()==p::Op::Free&&!call.placeholder.contains_local()&&
                           call.placeholder.type()==query_.result.type()&&call.arguments.size()==fn.parameters.size()&&
                           !formal_names.count(call.placeholder.symbol())&&names.insert(call.placeholder.symbol()).second,
                           "invalid synthesis application");
                for(std::size_t i=0;i<call.arguments.size();++i){
                    const auto& arg=call.arguments[i];t.validate(arg,b);
                    p::require(arg.type()==fn.parameters[i].type(),"synthesis argument sort mismatch");
                    free.clear();p::collect_free(arg,free,b);
                    for(const auto& v:free)p::require(scope.count(v)!=0,"undeclared or forward reference in synthesis argument");
                }
                scope.insert(call.placeholder);
            }
        }else scope.insert(query_.result);
        free.clear();p::collect_free(query_.specification.conclusion,free,b);
        bool uses_result=false;
        for(const auto& v:free){
            p::require(scope.count(v)!=0,"undeclared specification variable");
            uses_result|=vars.count(v)==0;
        }
        p::require(uses_result,"synthesis result is unconstrained");
        std::size_t count=0;
        for(std::size_t i=0;i<g.nonterminals.size();++i){
            const auto& n=g.nonterminals[i];b.tick();
            p::check_name(n.name);t.validate_type(n.type,b);
            p::require(scalar(n.type)&&ids_.emplace(n.name,i).second,"invalid or duplicate nonterminal");
            p::bounded(n.productions.size()<=b.limits().nodes-count,"grammar production limit");
            count+=n.productions.size();
        }
        start_=id(g.start);
        p::require(g.nonterminals[start_].type==query_.result.type(),"start/result sort mismatch");
        alias_parents_.resize(g.nonterminals.size());
        for(std::size_t i=0;i<g.nonterminals.size();++i){
            const auto& n=g.nonterminals[i];
            for(const auto& rule:n.productions){
                b.tick();
                if(rule.terminal){
                    const auto& x=*rule.terminal;t.validate(x,b);
                    p::require(!rule.op&&rule.children.empty()&&x.type()==n.type,"terminal sort or shape mismatch");
                    p::require(x.op()==p::Op::Number||x.op()==p::Op::True||x.op()==p::Op::False||terminals.count(x),"terminal must be a scalar literal or declared parameter");
                }else if(rule.op){
                    p::require(supported(*rule.op)&&rule.children.size()>=1&&rule.children.size()<=2,"unsupported grammar operator or arity");
                    std::vector<p::Term> args;
                    for(const auto& child:rule.children)args.push_back(scalar_zero(g.nonterminals[id(child)].type));
                    p::require(p::Term::apply(*rule.op,std::move(args)).type()==n.type,"production result sort mismatch");
                }else{
                    p::require(rule.children.size()==1,"invalid nonterminal reference");
                    auto child=id(rule.children.front());
                    p::require(g.nonterminals[child].type==n.type,"nonterminal reference sort mismatch");
                    alias_parents_[child].push_back(i);
                }
            }
        }
        std::vector<bool> productive(g.nonterminals.size(),false);
        bool changed=true;
        while(changed){
            changed=false;
            for(std::size_t i=0;i<productive.size();++i)if(!productive[i]){
                for(const auto& rule:g.nonterminals[i].productions){
                    b.tick();
                    if(rule.terminal||std::all_of(rule.children.begin(),rule.children.end(),[&](const auto& c){return productive[id(c)];})){
                        productive[i]=true;changed=true;break;
                    }
                }
            }
        }
        p::require(productive[start_],"unproductive grammar start");
        // Retain every derivation of the start sort while ignoring disconnected
        // rules and rules with a child that can never derive a term.
        live_.resize(g.nonterminals.size());
        std::vector<std::size_t> pending{start_};
        live_[start_]=true;
        for(std::size_t next=0;next<pending.size();++next){
            for(const auto& rule:g.nonterminals[pending[next]].productions){
                b.tick();
                if(!std::all_of(rule.children.begin(),rule.children.end(),[&](const auto& c){return productive[id(c)];}))continue;
                for(const auto& child:rule.children){
                    const auto i=id(child);
                    if(!live_[i]){live_[i]=true;pending.push_back(i);}
                }
            }
        }
    }
    const Query& query()const noexcept{return query_;}
    std::size_t start()const noexcept{return start_;}
    bool live(std::size_t nt)const{return live_.at(nt);}
    const std::vector<std::size_t>& alias_parents(std::size_t child)const{return alias_parents_.at(child);}
    std::size_t id(const std::string& n)const{
        auto i=ids_.find(n);p::require(i!=ids_.end(),"unknown grammar nonterminal");return i->second;
    }
    bool contains(const p::Term& term,p::Budget& b)const{
        using Key=std::pair<std::size_t,p::Term>;
        std::map<Key,bool> memo;
        auto derive=[&](auto&& self,std::size_t nt,const p::Term& x,std::size_t depth)->bool{
            b.tick();b.depth(depth);
            auto key=std::make_pair(nt,x);
            auto known=memo.find(key);if(known!=memo.end())return known->second;
            p::bounded(memo.size()<b.limits().nodes,"grammar membership memo limit");
            auto saved=memo.emplace(key,false).first;
            const auto& nts=query_.grammar.nonterminals;
            if(x.type()!=nts[nt].type)return false;
            // References do not consume syntax. Visit each reachable NT once
            // at this term; recurse only when consuming an operator.
            std::vector<std::size_t> pending{nt};
            std::vector<bool> visited(nts.size());
            visited[nt]=true;
            for(std::size_t next=0;next<pending.size();++next){
                for(const auto& rule:nts[pending[next]].productions){
                    b.tick();
                    if(rule.terminal){
                        if(x==*rule.terminal){saved->second=true;return true;}
                    }else if(rule.op){
                        if(x.op()!=*rule.op||x.args().size()!=rule.children.size())continue;
                        bool ok=true;
                        for(std::size_t i=0;i<x.args().size();++i)
                            if(!self(self,id(rule.children[i]),x.args()[i],depth+1)){ok=false;break;}
                        if(ok){saved->second=true;return true;}
                    }else{
                        auto child=id(rule.children.front());
                        if(!visited[child]){
                            visited[child]=true;
                            pending.push_back(child);
                        }
                    }
                }
            }
            return false;
        };
        return derive(derive,start_,term,1);
    }
    p::Judgment goal(const p::Term& candidate,p::Budget& b)const {
        p::require(contains(candidate,b),"candidate does not belong to grammar");
        p::Substitution instances;
        if(query_.function){
            const auto& fn=*query_.function;
            std::size_t bytes=0;
            for(const auto& call:fn.applications){
                p::Substitution arguments;
                std::size_t argument_bytes=0;
                for(std::size_t i=0;i<call.arguments.size();++i){
                    auto argument=p::substitute(call.arguments[i],instances,b);
                    b.depth(argument.depth());
                    p::bounded(argument.key().size()<=b.limits().bytes-argument_bytes,"synthesis argument byte limit");
                    argument_bytes+=argument.key().size();
                    arguments.emplace(fn.parameters[i],std::move(argument));
                }
                auto body=p::substitute(candidate,arguments,b);
                b.depth(body.depth());
                p::bounded(body.key().size()<=b.limits().bytes-bytes,"synthesis instance byte limit");
                bytes+=body.key().size();
                instances.emplace(call.placeholder,std::move(body));
            }
        }else instances.emplace(query_.result,candidate);
        auto conclusion=p::substitute(query_.specification.conclusion,instances,b);
        b.depth(conclusion.depth());
        p::bounded(conclusion.key().size()<=b.limits().bytes,"synthesis judgment byte limit");
        return {query_.specification.assumptions,std::move(conclusion)};
    }
};

// Candidate counterexamples have exact semantics: all inputs assigned in
// range, guard true, conclusion false. Solver misreports, opaque constants,
// unsupported binders and axiomatic theories cannot prune a candidate.
inline bool valid_values(const std::vector<p::Term>& inputs,const p::Values& values,p::Budget& b){
    if(inputs.size()!=values.size())return false;
    for(const auto& v:inputs){
        b.tick();auto i=values.find(v);if(i==values.end())return false;
        const auto& x=i->second;const auto k=v.type().kind();
        if(x.bit_length()>b.limits().bits)return false;
        if(k==p::Sort::Bool&&x!=p::Integer(0)&&x!=p::Integer(1))return false;
        if(k==p::Sort::Nat&&x.sign()<0)return false;
        if(k==p::Sort::BitVector&&(x.sign()<0||x.bit_length()>v.type().width()))return false;
    }
    return true;
}
inline p::Judgment normalized(const p::Theory& t,const p::Judgment& j,p::Budget& b){
    p::Judgment result{{},p::normalize(t,j.conclusion,b)};
    for(const auto& x:j.assumptions)result.assumptions.insert(p::normalize(t,x,b));
    return result;
}
inline bool refutes(const p::Judgment& normalized_goal,const p::Values& values,p::Budget& b){
    try{
        for(const auto& a:normalized_goal.assumptions)if(p::evaluate(a,values,b).is_zero())return false;
        return p::evaluate(normalized_goal.conclusion,values,b).is_zero();
    }catch(const p::Error& e){
        if(e.status()==p::Status::Unknown)return false;
        throw;
    }
}
inline bool verify_counterexample(const p::Theory& t,const Query& query,const p::Term& candidate,
                                  const p::Values& values,p::Limits limits={}){
    try{
        if(t.logic()!=p::Logic::ClassicalHOL||!t.axioms().empty())return false;
        p::Budget b(limits);CheckedGrammar grammar(query,t,b);
        auto goal=grammar.goal(candidate,b);t.validate(goal,b);
        return valid_values(query.inputs,values,b)&&refutes(normalized(t,goal,b),values,b);
    }catch(const p::Error&){return false;}
}
inline bool verify(const p::Theory& t,const Query& query,const p::Term& candidate,
                   const p::Certificate& cert,const p::Policy& policy={},p::Limits limits={}){
    try{
        p::Budget b(limits);CheckedGrammar grammar(query,t,b);
        if(cert.claim!=grammar.goal(candidate,b))return false;
        limits.steps-=b.used();
        return bool(p::Kernel().check(t,cert,policy,limits));
    }catch(const p::Error&){return false;}
}
struct Result {
    p::Status status=p::Status::Unknown;
    std::optional<p::Term> candidate;
    std::optional<p::Certificate> proof;
    std::vector<p::Values> counterexamples;
    std::size_t generated=0,attempted=0,pruned=0,verified=0,rejected_models=0;
    std::string diagnostic;
};
inline p::Tactic default_verifier(){
    return [](const p::Theory& t,const p::Judgment& j,const p::Policy& policy,p::Limits limits)->std::optional<p::Certificate>{
        std::vector<p::Tactic> solvers{p::auto_tactic(),henpeck::solvers::focused(),p::linarith(),
                                      henpeck::solvers::sat::bv_decide(),p::finite_tactic()};
        auto each=limits;each.steps/=solvers.size();
        for(const auto& tactic:solvers){
            try{auto c=p::run_tactic(tactic,t,j,policy,each);if(c)return c;}
            catch(const p::Error& e){if(e.status()!=p::Status::Unknown&&e.status()!=p::Status::ResourceLimit&&e.status()!=p::Status::Error)throw;}
        }
        return {};
    };
}
inline std::vector<std::vector<p::Integer>> sample_domains(const Query& q,const SearchLimits& search,p::Budget& b){
    std::vector<std::vector<p::Integer>> domains;
    std::size_t cells=0;
    for(const auto& v:q.inputs){
        b.tick();
        std::set<p::Integer> seen;std::vector<p::Integer> d;
        auto add=[&](p::Integer x){b.tick();if(x.bit_length()<=b.limits().bits&&seen.insert(x).second)d.push_back(std::move(x));};
        auto k=v.type().kind();
        add(p::Integer(0));add(p::Integer(1));
        if(k==p::Sort::BitVector){
            auto w=v.type().width();add((p::Integer(1)<<w)-p::Integer(1));
            if(w<=8)for(std::size_t i=2;i<(std::size_t(1)<<w);++i)add(p::Integer(static_cast<std::int64_t>(i)));
        }else if(k==p::Sort::Int||k==p::Sort::Nat)
            for(auto n:search.integer_samples)if(k!=p::Sort::Nat||n>=0)add(p::Integer(n));
        p::bounded(d.size()<=b.limits().nodes-cells,"sample domain storage limit");
        cells+=d.size();
        domains.push_back(std::move(d));
    }
    return domains;
}
inline std::optional<p::Values> scalar_sample_counterexample(const p::Judgment& goal,const Query& q,
                                                const std::vector<std::vector<p::Integer>>& domains,
                                                std::size_t limit,p::Budget& b){
    if(std::any_of(domains.begin(),domains.end(),[](const auto& domain){return domain.empty();}))return {};
    std::vector<std::size_t> digits(domains.size());
    for(std::size_t tested=0;tested<limit;++tested){
        b.tick();
        p::Values values;
        for(std::size_t i=0;i<digits.size();++i){
            b.tick();values.emplace(q.inputs[i],domains[i][digits[i]]);
        }
        if(refutes(goal,values,b))return values;
        bool carry=true;
        for(std::size_t i=0;i<digits.size()&&carry;++i){
            if(++digits[i]==domains[i].size())digits[i]=0;else carry=false;
        }
        if(carry)break;
    }
    return {};
}

inline std::optional<p::Values> sample_counterexample(const p::Judgment& goal,const Query& q,
        const std::vector<std::vector<p::Integer>>& domains,std::size_t limit,p::Budget& b){
#ifdef HENPECK_WITH_SIMDETTE
    if(limit>=2&&!q.inputs.empty()){
        const auto bits=simd::width(goal,q.inputs,domains,b);
        if(bits){
            auto witness=bits<=32?simd::sample<std::uint32_t>(goal,q.inputs,domains,limit,b)
                                 :simd::sample<std::uint64_t>(goal,q.inputs,domains,limit,b);
            if(!witness)return {};
            if(valid_values(q.inputs,*witness,b)&&refutes(goal,*witness,b))return witness;
        }
    }
#endif
    return scalar_sample_counterexample(goal,q,domains,limit,b);
}

// A caller-supplied producer replaces Headstone's default model search.
// Its valuation is checked on the original goal before it may prune.
using CounterexampleOracle=std::function<std::optional<p::Values>(
    const p::Theory&,const p::Judgment&,const std::vector<p::Term>&,p::Limits)>;

// A target profile can decline a candidate before proof search. This only
// restricts search and never supplies a counterexample or proof of exhaustion.
using CandidateAdmission=std::function<bool(const p::Term&,p::Budget&)>;

// Bounded grammar enumeration stratified by expression height. Every failed
// verification can add an exact model to the sample set; future candidates
// are pruned on those values before solver invocation. Finite or infinite
// samples never turn into a proof: only a replayed certificate does.
inline Result cegis(const p::Theory& t,const Query& input,SearchLimits search={},
                    p::Tactic verifier=default_verifier(),p::Policy policy={},p::Limits limits={},
                    CounterexampleOracle oracle={},CandidateAdmission admission={}){
    Result out;
    try{
        p::require(bool(verifier),"missing synthesis verifier");
        p::bounded(search.depth>0&&search.depth<=std::min<std::size_t>(32,limits.depth)&&
            search.terms>0&&search.terms<=std::min<std::size_t>(limits.nodes,100000)&&search.attempts>0&&search.attempts<=std::min<std::size_t>(limits.steps,10000000)&&
            search.verifications>0&&search.verifications<=std::min<std::size_t>(limits.nodes,100000)&&
            search.sample_assignments>0&&search.sample_assignments<=limits.assignments&&
            search.integer_samples.size()<=1024,"synthesis search limits");
        p::Budget b(limits);CheckedGrammar grammar(input,t,b);
        const auto& q=grammar.query();const auto n=q.grammar.nonterminals.size();
        std::vector<std::vector<p::Term>> terms(n);std::vector<std::set<p::Term>> seen(n);
        const bool models=t.logic()==p::Logic::ClassicalHOL&&t.axioms().empty();
        const auto domains=models?sample_domains(q,search,b):std::vector<std::vector<p::Integer>>{};
        const auto base_slice=limits.steps/((oracle?3:2)*search.verifications+2);
        std::size_t term_bytes=0;
        bool verification_limited=false;
        auto check_candidate=[&](const p::Term& term)->bool{
            if(admission&&!admission(term,b))return false;
            const auto before_goal=b.used();
            auto goal=grammar.goal(term,b);
            t.validate(goal,b);
            const auto goal_steps=b.used()-before_goal;
            std::optional<p::Judgment> normal;
            auto record=[&](p::Values witness){
                if(out.counterexamples.size()<limits.assignments)out.counterexamples.push_back(std::move(witness));
                ++out.pruned;
            };
            if(models){
                normal=normalized(t,goal,b);
                for(const auto& c:out.counterexamples)if(refutes(*normal,c,b)){++out.pruned;return false;}
                auto c=sample_counterexample(*normal,q,domains,search.sample_assignments,b);
                if(c){
                    // The sampler constructs complete, range-valid values and
                    // tests the reconstructed goal reflectively.
                    record(std::move(*c));
                    return false;
                }
            }
            p::bounded(out.verified<search.verifications,"synthesis verification limit");
            ++out.verified;
            // A large instantiation needs room for a solver to traverse its
            // whole judgment several times. Charge each reserved slice to
            // the global budget, including unsuccessful attempts.
            auto each=limits;
            each.steps=std::max(base_slice,64*std::min(goal_steps,limits.steps/256));
            p::bounded(each.steps>0,"synthesis verifier step budget");
            if(models){
                std::optional<p::Values> witness;
                if(oracle){
                    b.tick(each.steps);
                    try{
                        witness=oracle(t,goal,q.inputs,each);
                    }catch(const p::Error& e){
                        if(e.status()!=p::Status::Unknown&&e.status()!=p::Status::ResourceLimit)throw;
                    }
                }else{
                    witness=detail::headstone_model(*normal,q.inputs,b);
                }
                if(witness){
                    if(valid_values(q.inputs,*witness,b)&&refutes(*normal,*witness,b)){
                        record(std::move(*witness));
                        return false;
                    }
                    ++out.rejected_models;
                }
            }
            if(models&&std::all_of(q.inputs.begin(),q.inputs.end(),[](const auto& v){
                return v.type().kind()==p::Sort::Bool||v.type().kind()==p::Sort::BitVector;
            })){
                // Complete finite oracle where budget permits. An unused
                // input can be assigned zero before checking the witness.
                b.tick(each.steps);
                std::optional<p::FiniteResult> finite;
                try{
                    p::Budget fb(each);
                    finite=p::finite_decide(t,goal,fb);
                }catch(const p::Error& e){
                    if(e.status()!=p::Status::Unknown&&e.status()!=p::Status::ResourceLimit&&e.status()!=p::Status::Error)throw;
                }
                if(finite&&finite->status==p::Status::Counterexample){
                    auto witness=std::move(finite->witness);
                    for(const auto& v:q.inputs)witness.emplace(v,p::Integer(0));
                    if(valid_values(q.inputs,witness,b)&&refutes(*normal,witness,b)){
                        record(std::move(witness));
                        return false;
                    }
                }
            }
            std::optional<p::Certificate> result;
            b.tick(each.steps);
            try {result=verifier(t,goal,policy,each);}
            catch(const p::Error& e){
                if(e.status()!=p::Status::Unknown&&e.status()!=p::Status::ResourceLimit)throw;
                verification_limited|=e.status()==p::Status::ResourceLimit;
            }
            if(!result||result->claim!=goal)return false;
            auto replay_limits=limits;
            replay_limits.steps=limits.steps-b.used();
            auto checked=p::Kernel().check(t,*result,policy,replay_limits);
            b.tick(checked.steps);
            if(!checked){
                verification_limited|=checked.diagnostic.status==p::Status::ResourceLimit;
                return false;
            }
            out.status=checked.theorem->status();out.candidate=term;out.proof=std::move(result);
            return true;
        };
        auto add=[&](std::size_t nt,const p::Term& term)->bool{
            std::vector<std::size_t> pending;
            auto insert=[&](std::size_t target){
                b.tick();
                if(seen[target].count(term))return;
                p::bounded(out.generated<search.terms,"synthesis term limit");
                p::bounded(term.key().size()<=limits.bytes-term_bytes,"synthesis term byte limit");
                term_bytes+=term.key().size();
                ++out.generated;
                seen[target].insert(term);
                terms[target].push_back(term);
                pending.push_back(target);
            };
            insert(nt);
            for(std::size_t next=0;next<pending.size();++next){
                auto target=pending[next];
                if(target==grammar.start()&&check_candidate(term))return true;
                for(auto parent:grammar.alias_parents(target))if(grammar.live(parent))insert(parent);
            }
            return false;
        };
        for(std::size_t nt=0;nt<n;++nt)if(grammar.live(nt))
            for(const auto& rule:q.grammar.nonterminals[nt].productions)
                if(rule.terminal&&add(nt,*rule.terminal))return out;
        std::vector<std::size_t> older(n),counts(n);
        for(std::size_t depth=2;depth<=search.depth;++depth){
            for(std::size_t nt=0;nt<n;++nt)counts[nt]=terms[nt].size();
            auto prior=out.generated;
            for(std::size_t nt=0;nt<n;++nt)if(grammar.live(nt)){
                for(const auto& rule:q.grammar.nonterminals[nt].productions){
                    b.tick();if(!rule.op)continue;
                    const auto a=grammar.id(rule.children[0]);
                    auto attempt=[&](std::vector<p::Term> args){
                        b.tick();p::bounded(out.attempted<search.attempts,"synthesis production application limit");++out.attempted;
                        return add(nt,p::Term::apply(*rule.op,std::move(args)));
                    };
                    if(rule.children.size()==1){
                        for(std::size_t i=older[a];i<counts[a];++i)
                            if(attempt({terms[a][i]}))return out;
                    }else{
                        const auto c=grammar.id(rule.children[1]);
                        // Old left terms need a frontier right term; a
                        // frontier left term may pair with any earlier term.
                        if(counts[c]==0)continue;
                        const auto first_left=older[c]==counts[c]?older[a]:0;
                        for(std::size_t i=first_left;i<counts[a];++i){
                            auto first=i<older[a]?older[c]:0;
                            for(std::size_t j=first;j<counts[c];++j)
                                if(attempt({terms[a][i],terms[c][j]}))return out;
                        }
                    }
                }
            }
            if(out.generated==prior)break;
            older=counts;
        }
        if(verification_limited)throw p::Error("synthesis verifier or replay limit",p::Status::ResourceLimit);
        out.status=p::Status::Unknown;out.diagnostic="no checked candidate in bounded grammar search";return out;
    }catch(const p::Error& e){
        // A callback exception is never evidence of a checked result or model.
        out.status=e.status()==p::Status::ResourceLimit||e.status()==p::Status::Unknown?e.status():p::Status::Error;
        out.diagnostic=e.what();return out;
    }
    catch(const std::bad_alloc&){out.status=p::Status::ResourceLimit;out.diagnostic="allocation failure";return out;}
    catch(const std::exception& e){out.status=p::Status::Error;out.diagnostic=e.what();return out;}
}
}
