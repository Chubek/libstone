#pragma once
#include <libproof/LibProof.hpp>
#include "../../Solvers/Focused.hpp"
#include <functional>
#include <string_view>

namespace henpeck::algorithms::synthesis {
namespace p=Firestone::proof;

// SyGuS-style typed nonterminals. A production is either a leaf terminal
// (literal or declared input) or an operator with nonterminal children.
// Grammar membership is reconstructed from the candidate itself, not from
// a search trace or a claim made by the untrusted generator.
struct Production {
    std::optional<p::Term> terminal;
    std::optional<p::Op> op;
    std::vector<std::string> children;
    static Production leaf(p::Term x){return {std::move(x),{}, {}};}
    static Production operation(p::Op op,std::vector<std::string> children){return {{},op,std::move(children)};}
};
struct Nonterminal {
    std::string name;
    p::Type type;
    std::vector<Production> productions;
};
struct Grammar { std::string start;std::vector<Nonterminal> nonterminals; };
struct Query {
    Grammar grammar;
    std::vector<p::Term> inputs;
    p::Term result;
    p::Judgment specification; // assumptions may depend on inputs, never result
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
    std::size_t start_=0;
public:
    explicit CheckedGrammar(Query query,const p::Theory& t,p::Budget& b):query_(std::move(query)){
        const auto& g=query_.grammar;
        p::bounded(g.nonterminals.size()>0&&g.nonterminals.size()<=std::min<std::size_t>(128,b.limits().nodes),"grammar nonterminal limit");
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
        free.clear();p::collect_free(query_.specification.conclusion,free,b);
        p::require(free.count(query_.result)!=0,"synthesis result is unconstrained");
        for(const auto& v:free)p::require(vars.count(v)||v==query_.result,"undeclared specification variable");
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
        for(const auto& n:g.nonterminals){
            for(const auto& rule:n.productions){
                b.tick();p::require(rule.terminal.has_value()!=rule.op.has_value(),"invalid production kind");
                if(rule.terminal){
                    const auto& x=*rule.terminal;t.validate(x,b);
                    p::require(rule.children.empty()&&x.type()==n.type,"terminal sort or shape mismatch");
                    p::require(x.op()==p::Op::Number||x.op()==p::Op::True||x.op()==p::Op::False||vars.count(x),"terminal must be a scalar literal or declared input");
                }else{
                    p::require(supported(*rule.op)&&rule.children.size()>=1&&rule.children.size()<=2,"unsupported grammar operator or arity");
                    std::vector<p::Term> args;
                    for(const auto& child:rule.children)args.push_back(scalar_zero(g.nonterminals[id(child)].type));
                    p::require(p::Term::apply(*rule.op,std::move(args)).type()==n.type,"production result sort mismatch");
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
    }
    const Query& query()const noexcept{return query_;}
    std::size_t start()const noexcept{return start_;}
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
            const auto& n=query_.grammar.nonterminals[nt];
            if(x.type()!=n.type){memo.emplace(key,false);return false;}
            for(const auto& rule:n.productions){
                b.tick();
                if(rule.terminal){if(x==*rule.terminal){memo.emplace(key,true);return true;}continue;}
                if(x.op()!=*rule.op||x.args().size()!=rule.children.size())continue;
                bool ok=true;
                for(std::size_t i=0;i<x.args().size();++i)if(!self(self,id(rule.children[i]),x.args()[i],depth+1)){ok=false;break;}
                if(ok){memo.emplace(key,true);return true;}
            }
            memo.emplace(key,false);return false;
        };
        return derive(derive,start_,term,1);
    }
    p::Judgment goal(const p::Term& candidate,p::Budget& b)const {
        p::require(contains(candidate,b),"candidate does not belong to grammar");
        return {query_.specification.assumptions,
                p::substitute(query_.specification.conclusion,{{query_.result,candidate}},b)};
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
        return cert.claim==grammar.goal(candidate,b)&&bool(p::Kernel().check(t,cert,policy,limits));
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
        std::vector<p::Tactic> solvers{p::auto_tactic(),henpeck::solvers::focused(),p::linarith(),p::bv_decide(),p::finite_tactic()};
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
        domains.push_back(std::move(d));
    }
    return domains;
}
inline std::optional<p::Values> sample_counterexample(const p::Judgment& goal,const Query& q,
                                                const std::vector<std::vector<p::Integer>>& domains,
                                                std::size_t limit,p::Budget& b){
    std::vector<std::size_t> digits(domains.size());
    for(std::size_t tested=0;tested<limit;++tested){
        b.tick();
        p::Values values;
        for(std::size_t i=0;i<digits.size();++i)values.emplace(q.inputs[i],domains[i][digits[i]]);
        if(refutes(goal,values,b))return values;
        bool carry=true;
        for(std::size_t i=0;i<digits.size()&&carry;++i){
            if(++digits[i]==domains[i].size())digits[i]=0;else carry=false;
        }
        if(carry)break;
    }
    return {};
}

// An external SAT/SMT model producer is optional and untrusted: the
// returned valuation is checked on the original goal before it may prune.
using CounterexampleOracle=std::function<std::optional<p::Values>(
    const p::Theory&,const p::Judgment&,const std::vector<p::Term>&,p::Limits)>;

// Bounded grammar enumeration stratified by expression height. Every failed
// verification can add an exact model to the sample set; future candidates
// are pruned on those values before solver invocation. Finite or infinite
// samples never turn into a proof: only a replayed certificate does.
inline Result cegis(const p::Theory& t,const Query& input,SearchLimits search={},
                    p::Tactic verifier=default_verifier(),p::Policy policy={},p::Limits limits={},
                    CounterexampleOracle oracle={}){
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
        auto domains=sample_domains(q,search,b);
        const bool models=t.logic()==p::Logic::ClassicalHOL&&t.axioms().empty();
        auto each=limits;each.steps=limits.steps/((oracle?3:2)*search.verifications+2);
        // Keep enough budget for real verification; a zero step allowance
        // is not a trusted failure or success.
        p::bounded(each.steps>0,"synthesis verifier step budget");
        std::size_t term_bytes=0;
        auto add=[&](std::size_t nt,const p::Term& term)->bool{
            b.tick();
            if(seen[nt].count(term))return false;
            p::bounded(out.generated<search.terms,"synthesis term limit");
            p::bounded(term.key().size()<=limits.bytes-term_bytes,"synthesis term byte limit");term_bytes+=term.key().size();
            ++out.generated;seen[nt].insert(term);terms[nt].push_back(term);
            if(nt!=grammar.start())return false;
            auto goal=grammar.goal(term,b);
            if(models){
                auto normal=normalized(t,goal,b);
                for(const auto& c:out.counterexamples)if(refutes(normal,c,b)){++out.pruned;return false;}
                auto c=sample_counterexample(normal,q,domains,search.sample_assignments,b);
                if(c){
                    // Independent public checker reconstructs exact grammar,
                    // goal and complete range-valid input valuation.
                    p::require(verify_counterexample(t,q,term,*c,limits),"synthesis counterexample replay failed");
                    if(out.counterexamples.size()<limits.assignments)out.counterexamples.push_back(std::move(*c));
                    ++out.pruned;return false;
                }
            }
            p::bounded(out.verified<search.verifications,"synthesis verification limit");
            ++out.verified;b.tick(each.steps);
            if(models&&oracle){
                try{
                    b.tick(each.steps);
                    auto witness=oracle(t,goal,q.inputs,each);
                    if(witness){
                        if(verify_counterexample(t,q,term,*witness,limits)){
                            if(out.counterexamples.size()<limits.assignments)out.counterexamples.push_back(std::move(*witness));
                            ++out.pruned;return false;
                        }
                        ++out.rejected_models;
                    }
                }catch(const p::Error& e){
                    if(e.status()!=p::Status::Unknown&&e.status()!=p::Status::ResourceLimit)throw;
                }
            }
            if(models&&std::all_of(q.inputs.begin(),q.inputs.end(),[](const auto& v){
                return v.type().kind()==p::Sort::Bool||v.type().kind()==p::Sort::BitVector;
            })){
                // Complete finite oracle where budget permits; the witness is
                // still reconstructed and independently checked. A missing
                // input (unused in the formula) can be assigned zero.
                try{
                    b.tick(each.steps);p::Budget fb(each);
                    auto finite=p::finite_decide(t,goal,fb);
                    if(finite.status==p::Status::Counterexample){
                        auto witness=std::move(finite.witness);
                        for(const auto& v:q.inputs)witness.emplace(v,p::Integer(0));
                        if(verify_counterexample(t,q,term,witness,limits)){
                            if(out.counterexamples.size()<limits.assignments)out.counterexamples.push_back(std::move(witness));
                            ++out.pruned;return false;
                        }
                    }
                }catch(const p::Error& e){
                    if(e.status()!=p::Status::Unknown&&e.status()!=p::Status::ResourceLimit&&e.status()!=p::Status::Error)throw;
                }
            }
            std::optional<p::Certificate> result;
            try {result=p::run_tactic(verifier,t,goal,policy,each);}
            catch(const p::Error& e){
                if(e.status()!=p::Status::Unknown&&e.status()!=p::Status::ResourceLimit)throw;
            }
            if(!result)return false;
            p::require(verify(t,q,term,*result,policy,limits),"synthesis proof replay failed");
            auto checked=p::Kernel().check(t,*result,policy,limits);
            p::require(bool(checked),"synthesis final kernel replay failed");
            out.status=checked.theorem->status();out.candidate=term;out.proof=std::move(result);
            return true;
        };
        for(std::size_t nt=0;nt<n;++nt)
            for(const auto& rule:q.grammar.nonterminals[nt].productions)
                if(rule.terminal&&add(nt,*rule.terminal))return out;
        for(std::size_t depth=2;depth<=search.depth;++depth){
            std::vector<std::size_t> counts;
            for(const auto& ts:terms)counts.push_back(ts.size());
            auto prior=out.generated;
            for(std::size_t nt=0;nt<n;++nt){
                for(const auto& rule:q.grammar.nonterminals[nt].productions){
                    b.tick();if(!rule.op)continue;
                    const auto a=grammar.id(rule.children[0]);
                    const bool binary=rule.children.size()==2;
                    const auto c=binary?grammar.id(rule.children[1]):a;
                    for(std::size_t i=0;i<counts[a];++i)for(std::size_t j=0;j<(binary?counts[c]:1);++j){
                        b.tick();p::bounded(out.attempted<search.attempts,"synthesis production application limit");++out.attempted;
                        auto h=terms[a][i].depth();
                        if(binary)h=std::max(h,terms[c][j].depth());
                        if(h+1!=depth)continue;
                        // Copy arguments before adding terms to potentially
                        // reallocated vectors.
                        auto x=terms[a][i];
                        auto term=binary?p::binary(*rule.op,x,terms[c][j]):p::unary(*rule.op,x);
                        if(add(nt,term))return out;
                    }
                }
            }
            if(out.generated==prior)break;
        }
        out.status=p::Status::Unknown;out.diagnostic="no checked candidate in bounded grammar search";return out;
    }catch(const p::Error& e){out.status=e.status();out.diagnostic=e.what();return out;}
    catch(const std::bad_alloc&){out.status=p::Status::ResourceLimit;out.diagnostic="allocation failure";return out;}
    catch(const std::exception& e){out.status=p::Status::Error;out.diagnostic=e.what();return out;}
}
}
