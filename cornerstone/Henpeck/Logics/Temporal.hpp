#pragma once
#include "../Solvers/Engine.hpp"
#include <deque>
namespace henpeck::logics {
namespace fp=Firestone::proof;
using State=std::size_t;
using States=std::set<State>;
struct Kripke {
    std::vector<std::vector<State>> successors;
    States initial;
    std::map<std::string,States> labels;
    void validate(fp::Budget& budget)const{
        fp::require(!successors.empty(),"empty Kripke graph");
        fp::bounded(successors.size()<=budget.limits().nodes,"Kripke state limit");
        fp::require(!initial.empty(),"empty initial state set");
        auto states=[&](const States& xs){for(auto x:xs){budget.tick();fp::require(x<successors.size(),"invalid state");}};
        states(initial);
        for(const auto& row:successors){budget.tick();fp::require(!row.empty(),"CTL requires total transition relation");for(auto s:row){budget.tick();fp::require(s<successors.size(),"invalid transition");}}
        for(const auto& item:labels){budget.tick();fp::check_name(item.first);states(item.second);}
    }
};
// CTL formulas are immutable finite trees. EU/AU are strong until.
class CTL {
public:enum class Kind{Atom,True,Not,And,Or,EX,AX,EF,AF,EG,AG,EU,AU};
private:
    Kind kind_;std::string atom_;std::vector<CTL> args_;
    explicit CTL(Kind k,std::string a={},std::vector<CTL> xs={}):kind_(k),atom_(std::move(a)),args_(std::move(xs)){}
public:
    static CTL atom(std::string name){fp::check_name(name);return CTL(Kind::Atom,std::move(name));}
    static CTL truth(){return CTL(Kind::True);}
    static CTL unary(Kind k,CTL a){
        fp::require(k==Kind::Not||k==Kind::EX||k==Kind::AX||k==Kind::EF||k==Kind::AF||k==Kind::EG||k==Kind::AG,"invalid CTL unary constructor");
        std::vector<CTL> args;args.push_back(std::move(a));
        return CTL(k,{},std::move(args));
    }
    static CTL binary(Kind k,CTL a,CTL b){
        fp::require(k==Kind::And||k==Kind::Or||k==Kind::EU||k==Kind::AU,"invalid CTL binary constructor");
        std::vector<CTL> args;args.push_back(std::move(a));args.push_back(std::move(b));
        return CTL(k,{},std::move(args));
    }
    Kind kind()const{return kind_;}const auto& name()const{return atom_;}const auto& args()const{return args_;}
};
namespace temporal_detail {
inline std::size_t arity(CTL::Kind kind){
    using K=CTL::Kind;
    switch(kind){
    case K::Atom:case K::True:return 0;
    case K::Not:case K::EX:case K::AX:case K::EF:case K::AF:case K::EG:case K::AG:return 1;
    case K::And:case K::Or:case K::EU:case K::AU:return 2;
    }
    throw fp::Error("invalid CTL kind");
}
template<class Value,class Evaluate>
Value postorder(const CTL& root,fp::Budget& budget,Evaluate evaluate){
    struct Frame {
        const CTL* formula;
        std::size_t next=0;
        Value left,right;
    };
    std::vector<Frame> pending;
    const auto push=[&](const CTL& q){
        budget.depth(pending.size()+1);
        fp::bounded(pending.size()<budget.limits().nodes,"CTL traversal storage limit");
        budget.tick();
        fp::require(q.args().size()==arity(q.kind()),"invalid CTL arity");
        pending.push_back({&q,0,{},{}});
    };
    push(root);
    for(;;){
        auto& frame=pending.back();
        if(frame.next<frame.formula->args().size()){
            push(frame.formula->args()[frame.next++]);
            continue;
        }
        auto result=evaluate(*frame.formula,std::move(frame.left),std::move(frame.right));
        pending.pop_back();
        if(pending.empty())return result;
        auto& parent=pending.back();
        if(parent.next==1)parent.left=std::move(result);
        else parent.right=std::move(result);
    }
}
}
class ModelChecker {
    Kripke graph_;fp::Budget budget_;States all_;
    States combine(const States& a,const States& b,bool join){States r;for(auto x:all_){budget_.tick();if(join?(a.count(x)||b.count(x)):(a.count(x)&&b.count(x)))r.insert(x);}return r;}
    States pre(const States& x,bool universal){States r;for(auto s:all_){bool ok=universal;for(auto d:graph_.successors[s]){budget_.tick();if(universal&&!x.count(d)){ok=false;break;}if(!universal&&x.count(d)){ok=true;break;}}if(ok)r.insert(s);}return r;}
    States fixed(const States& guard,const States& goal,bool universal,bool greatest){
        // Least fixpoint for until; greatest for globally.
        States x=greatest?all_:States{};
        for(;;){budget_.tick();auto a=combine(guard,pre(x,universal),false);auto next=greatest?std::move(a):combine(goal,a,true);if(next==x)return x;x=std::move(next);}
    }
    States eval(const CTL& q,const States& x,const States& y){
        using K=CTL::Kind;
        switch(q.kind()){
        case K::Atom:{auto i=graph_.labels.find(q.name());fp::require(i!=graph_.labels.end(),"unknown CTL atom");budget_.tick(i->second.size());return i->second;}
        case K::True:budget_.tick(all_.size());return all_;
        case K::Not:{States r;for(auto s:all_){budget_.tick();if(!x.count(s))r.insert(s);}return r;}
        case K::And:return combine(x,y,false);
        case K::Or:return combine(x,y,true);
        case K::EX:return pre(x,false);case K::AX:return pre(x,true);
        case K::EF:return fixed(all_,x,false,false);case K::AF:return fixed(all_,x,true,false);
        case K::EG:return fixed(x,{},false,true);case K::AG:return fixed(x,{},true,true);
        case K::EU:return fixed(x,y,false,false);
        case K::AU:return fixed(x,y,true,false);
        default:throw fp::Error("invalid CTL formula");
        }
    }
public:
    explicit ModelChecker(const Kripke& g,fp::Limits l={}):budget_(l){
        g.validate(budget_);
        budget_.tick(g.successors.size());
        graph_=g;
        for(State i=0;i<graph_.successors.size();++i)all_.insert(i);
    }
    States satisfying(const CTL& q){
        budget_=fp::Budget(budget_.limits());graph_.validate(budget_);
        return temporal_detail::postorder<States>(q,budget_,[&](const CTL& formula,const States& left,const States& right){
            return eval(formula,left,right);
        });
    }
};
struct Reachability {
    States reachable;
    std::vector<State> counterexample; // path from initial to first unsafe state
};
namespace temporal_detail {
inline void validate_states(const Kripke& graph,const States& states,fp::Budget& b){
    for(auto s:states){b.tick();fp::require(s<graph.successors.size(),"invalid safety state");}
}
}
inline Reachability reach(const Kripke& graph,const States& safe,fp::Budget& b){
    graph.validate(b);temporal_detail::validate_states(graph,safe,b);
    Reachability r;std::deque<State> todo;std::map<State,State> parent;
    for(auto s:graph.initial){todo.push_back(s);r.reachable.insert(s);parent.emplace(s,s);}
    while(!todo.empty()){
        b.tick();auto s=todo.front();todo.pop_front();
        if(!safe.count(s)&&r.counterexample.empty()){
            auto at=s;for(;;){b.tick();r.counterexample.push_back(at);if(parent.at(at)==at)break;at=parent.at(at);}std::reverse(r.counterexample.begin(),r.counterexample.end());
        }
        for(auto d:graph.successors[s]){b.tick();if(r.reachable.insert(d).second){parent.emplace(d,s);todo.push_back(d);}}
    }return r;
}
inline fp::Term any(const std::vector<fp::Term>& terms,std::size_t begin,std::size_t end,fp::Budget& b){
    b.tick();if(begin==end)return fp::Term::truth(false);if(end-begin==1)return terms[begin];auto mid=begin+(end-begin)/2;return fp::disjunction(any(terms,begin,mid,b),any(terms,mid,end,b));
}
inline fp::Term membership(const States& set,const fp::Term& var,fp::Budget& b){
    std::vector<fp::Term> terms;for(auto s:set){b.tick();terms.push_back(fp::equal(var,fp::bits(s,var.type().width())));}return any(terms,0,terms.size(),b);
}
// Independently replayable HOL obligations for AG safety of an explicit
// finite Kripke model, using bitvector-valued state indices. The encoding
// explicitly enumerates transitions; no claim about an external program.
struct SafetyResult {
    fp::Status status=fp::Status::Unknown;
    Reachability reachability;
    std::vector<fp::Judgment> claims;
    std::vector<fp::Certificate> certificates;
};
namespace temporal_detail {
// The graph and both state sets must already have been validated.
inline std::vector<fp::Judgment> safety_claims(const Kripke& graph,const States& safe,
                                              const States& invariant,fp::Budget& b){
    std::size_t width=1;
    for(auto x=graph.successors.size()-1;x>1;x>>=1)++width;
    auto type=fp::Type::bits(width);
    auto src=fp::Term::free("$state",type),dst=fp::Term::free("$next",type);
    auto init=membership(graph.initial,src,b),inv=membership(invariant,src,b);
    auto inv_next=membership(invariant,dst,b),good=membership(safe,src,b);
    std::vector<fp::Term> edges;
    for(State s=0;s<graph.successors.size();++s)for(auto d:graph.successors[s]){
        b.tick();fp::bounded(edges.size()<b.limits().nodes,"transition encoding limit");
        edges.push_back(fp::conjunction(fp::equal(src,fp::bits(s,width)),fp::equal(dst,fp::bits(d,width))));
    }
    return {{{init},inv},{{inv,any(edges,0,edges.size(),b)},inv_next},{{inv},good}};
}
}

// Reconstruct the judgments from the consumer's model and replay the proof
// without a solver, or validate the concrete path against that model.
inline fp::Diagnostic check_safety(const Kripke& graph,const States& safe,
                                    const SafetyResult& evidence,fp::Limits limits={}){
    try {
        fp::Budget b(limits);
        graph.validate(b);
        temporal_detail::validate_states(graph,safe,b);
        const auto& path=evidence.reachability.counterexample;
        if(evidence.status==fp::Status::Counterexample){
            fp::require(evidence.claims.empty()&&evidence.certificates.empty(),"mixed safety evidence");
            fp::bounded(path.size()<=limits.nodes,"safety path length limit");
            fp::require(!path.empty()&&graph.initial.count(path.front()),"invalid counterexample start");
            for(std::size_t i=1;i<path.size();++i){
                b.tick();
                const auto& edges=graph.successors[path[i-1]];
                bool found=false;
                for(auto d:edges){
                    b.tick();
                    if(d==path[i]){found=true;break;}
                }
                fp::require(found,"invalid counterexample transition");
            }
            fp::require(!safe.count(path.back()),"counterexample ends in a safe state");
            return {fp::Status::Counterexample,"validated unsafe path",{}};
        }
        fp::require(evidence.status==fp::Status::Checked&&path.empty()&&
                    evidence.claims.size()==3&&evidence.certificates.size()==3,"missing or mixed safety proof");
        const auto& invariant=evidence.reachability.reachable;
        temporal_detail::validate_states(graph,invariant,b);
        const auto claims=temporal_detail::safety_claims(graph,safe,invariant,b);
        fp::require(evidence.claims==claims,"safety judgments do not match model and invariant");
        const fp::Theory theory(fp::Logic::ClassicalHOL);
        for(std::size_t i=0;i<claims.size();++i){
            const auto& cert=evidence.certificates[i];
            fp::require(cert.claim==claims[i],"safety certificate has a different judgment");
            limits.steps=b.limits().steps-b.used();
            auto checked=fp::Kernel().check(theory,cert,{},limits);
            if(!checked)return checked.diagnostic;
            b.tick(checked.steps);
        }
        return {fp::Status::Checked,"replayed safety judgments",{}};
    }catch(const fp::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,"allocation failure",{}};}
}

inline SafetyResult prove_safety(const Kripke& graph,const States& safe,fp::Limits limits={}) {
    SafetyResult r;
    try {
        fp::Budget b(limits);r.reachability=reach(graph,safe,b);
        if(!r.reachability.counterexample.empty()){r.status=fp::Status::Counterexample;return r;}
        r.claims=temporal_detail::safety_claims(graph,safe,r.reachability.reachable,b);
        fp::Theory t;auto engine=solvers::Engine::standard();auto each=limits;each.steps=(limits.steps-b.used())/3;
        for(const auto& j:r.claims){auto result=engine.solve(t,j,{},each);if(!result.certificate){r.certificates.clear();r.status=result.status==fp::Status::ResourceLimit?result.status:fp::Status::Unknown;return r;}r.certificates.push_back(std::move(*result.certificate));}
        r.status=fp::Status::Checked;return r;
    }catch(const fp::Error& e){r.status=e.status();r.certificates.clear();return r;}
    catch(const std::bad_alloc&){r.status=fp::Status::ResourceLimit;r.certificates.clear();return r;}
}
}
