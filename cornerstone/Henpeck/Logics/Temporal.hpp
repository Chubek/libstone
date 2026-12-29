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
        fp::bounded(!successors.empty()&&successors.size()<=budget.limits().nodes,"Kripke state limit");
        fp::require(!initial.empty(),"empty initial state set");
        auto states=[&](const States& xs){for(auto x:xs){budget.tick();fp::require(x<successors.size(),"invalid state");}};
        states(initial);
        for(const auto& row:successors){budget.tick();fp::require(!row.empty(),"CTL requires total transition relation");for(auto s:row){budget.tick();fp::require(s<successors.size(),"invalid transition");}}
        for(const auto& item:labels){fp::check_name(item.first);states(item.second);}
    }
};
// CTL formulas are immutable finite trees. EU/AU are strong until.
class CTL {
public:enum class Kind{Atom,True,Not,And,Or,EX,AX,EF,AF,EG,AG,EU,AU};
private:
    Kind kind_;std::string atom_;std::vector<CTL> args_;
    explicit CTL(Kind k,std::string a={},std::vector<CTL> xs={}):kind_(k),atom_(std::move(a)),args_(std::move(xs)){}
public:
    static CTL atom(std::string name){return CTL(Kind::Atom,std::move(name));}
    static CTL truth(){return CTL(Kind::True);}
    static CTL unary(Kind k,CTL a){fp::require(k==Kind::Not||k==Kind::EX||k==Kind::AX||k==Kind::EF||k==Kind::AF||k==Kind::EG||k==Kind::AG,"invalid CTL unary constructor");return CTL(k,{}, {std::move(a)});}
    static CTL binary(Kind k,CTL a,CTL b){fp::require(k==Kind::And||k==Kind::Or||k==Kind::EU||k==Kind::AU,"invalid CTL binary constructor");return CTL(k,{}, {std::move(a),std::move(b)});}
    Kind kind()const{return kind_;}const auto& name()const{return atom_;}const auto& args()const{return args_;}
};
class ModelChecker {
    Kripke graph_;fp::Budget budget_;States all_;
    States combine(const States& a,const States& b,bool join){States r;for(auto x:all_){budget_.tick();if(join?(a.count(x)||b.count(x)):(a.count(x)&&b.count(x)))r.insert(x);}return r;}
    States pre(const States& x,bool universal){States r;for(auto s:all_){bool ok=universal;for(auto d:graph_.successors[s]){budget_.tick();if(universal&&!x.count(d)){ok=false;break;}if(!universal&&x.count(d)){ok=true;break;}}if(ok)r.insert(s);}return r;}
    States fixed(const States& guard,const States& goal,bool universal,bool greatest){
        // Least fixpoint for until; greatest for globally.
        States x=greatest?all_:States{};
        for(;;){budget_.tick();auto a=combine(guard,pre(x,universal),false);auto next=greatest?std::move(a):combine(goal,a,true);if(next==x)return x;x=std::move(next);}
    }
    States eval(const CTL& q,std::size_t depth){
        budget_.tick();budget_.depth(depth);using K=CTL::Kind;
        if(q.kind()==K::Atom){auto i=graph_.labels.find(q.name());fp::require(i!=graph_.labels.end(),"unknown CTL atom");return i->second;}
        if(q.kind()==K::True)return all_;
        auto x=eval(q.args()[0],depth+1);
        switch(q.kind()){
        case K::Not:{States r;for(auto s:all_){budget_.tick();if(!x.count(s))r.insert(s);}return r;}
        case K::And:return combine(x,eval(q.args()[1],depth+1),false);
        case K::Or:return combine(x,eval(q.args()[1],depth+1),true);
        case K::EX:return pre(x,false);case K::AX:return pre(x,true);
        case K::EF:return fixed(all_,x,false,false);case K::AF:return fixed(all_,x,true,false);
        case K::EG:return fixed(x,{},false,true);case K::AG:return fixed(x,{},true,true);
        case K::EU:return fixed(x,eval(q.args()[1],depth+1),false,false);
        case K::AU:return fixed(x,eval(q.args()[1],depth+1),true,false);
        default:throw fp::Error("invalid CTL formula");
        }
    }
public:
    explicit ModelChecker(const Kripke& g,fp::Limits l={}):graph_(g),budget_(l){graph_.validate(budget_);for(State i=0;i<graph_.successors.size();++i)all_.insert(i);}
    States satisfying(const CTL& q){budget_=fp::Budget(budget_.limits());graph_.validate(budget_);return eval(q,1);}
};
struct Reachability {
    States reachable;
    std::vector<State> counterexample; // path from initial to first unsafe state
};
inline Reachability reach(const Kripke& graph,const States& safe,fp::Budget& b){
    graph.validate(b);for(auto s:safe){b.tick();fp::require(s<graph.successors.size(),"unknown safe state");}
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
inline SafetyResult prove_safety(const Kripke& graph,const States& safe,fp::Limits limits={}) {
    SafetyResult r;
    try {
        fp::Budget b(limits);r.reachability=reach(graph,safe,b);
        if(!r.reachability.counterexample.empty()){r.status=fp::Status::Counterexample;return r;}
        std::size_t width=1;for(auto x=graph.successors.size()-1;x>1;x>>=1)++width;
        auto type=fp::Type::bits(width);auto src=fp::Term::free("$state",type),dst=fp::Term::free("$next",type);
        auto init=membership(graph.initial,src,b),inv=membership(r.reachability.reachable,src,b),inv_next=membership(r.reachability.reachable,dst,b),good=membership(safe,src,b);
        std::vector<fp::Term> edges;
        for(State s=0;s<graph.successors.size();++s)for(auto d:graph.successors[s]){
            b.tick();fp::bounded(edges.size()<limits.nodes,"transition encoding limit");edges.push_back(fp::conjunction(fp::equal(src,fp::bits(s,width)),fp::equal(dst,fp::bits(d,width))));
        }
        auto relation=any(edges,0,edges.size(),b);
        r.claims={{{init},inv},{{inv,relation},inv_next},{{inv},good}};
        fp::Theory t;auto engine=solvers::Engine::standard();auto each=limits;each.steps=(limits.steps-b.used())/3;
        for(const auto& j:r.claims){auto result=engine.solve(t,j,{},each);if(!result.certificate){r.certificates.clear();r.status=result.status==fp::Status::ResourceLimit?result.status:fp::Status::Unknown;return r;}r.certificates.push_back(std::move(*result.certificate));}
        r.status=fp::Status::Checked;return r;
    }catch(const fp::Error& e){r.status=e.status();r.certificates.clear();return r;}
}
}
