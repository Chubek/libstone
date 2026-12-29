#pragma once
#include "TemporalWire.hpp"
namespace henpeck::algorithms::model_checking {
// Generalized Büchi state justice: a path is fair iff every justice set
// occurs infinitely often. Universal CTL ranges over fair paths only, so
// universal properties hold vacuously at states with no fair continuation.
using Justice=std::vector<States>;
struct FairEvidence {
    fp::Status status=fp::Status::Unknown;
    std::vector<States> rows;
    std::string detail;
};
namespace fair_detail {
class Checker {
    const Kripke& g_;
    const Justice& justice_;
    fp::Budget& b_;
    const bool independent_;
    States all_,fair_;
    std::vector<std::vector<State>> reverse_;
    std::vector<States> rows_;
    std::size_t cells_=0;
    States intersect(const States& a,const States& d){
        States out;for(auto s:a){b_.tick();if(d.count(s))out.insert(s);}return out;
    }
    States join(States a,const States& d){for(auto s:d){b_.tick();a.insert(s);}return a;}
    States neg(const States& a){States out;for(auto s:all_){b_.tick();if(!a.count(s))out.insert(s);}return out;}
    States pre(const States& a){
        States out;for(auto d:a)for(auto s:reverse_[d]){b_.tick();out.insert(s);}return out;
    }
    States until(const States& guard,States goal){
        std::deque<State> work(goal.begin(),goal.end());
        while(!work.empty()){
            b_.tick();auto d=work.front();work.pop_front();
            for(auto s:reverse_[d]){b_.tick();if(guard.count(s)&&goal.insert(s).second)work.push_back(s);}
        }
        return goal;
    }
    // Kosaraju on the induced graph: identify cyclic strongly connected
    // components intersecting every justice set, then reverse reachability.
    States scc(const States& allowed){
        std::set<State> seen;std::vector<State> order;
        for(auto root:allowed){
            if(!seen.insert(root).second)continue;
            std::vector<std::pair<State,std::size_t>> todo{{root,0}};
            while(!todo.empty()){
                b_.tick();auto& f=todo.back();
                if(f.second==g_.successors[f.first].size()){order.push_back(f.first);todo.pop_back();continue;}
                auto d=g_.successors[f.first][f.second++];
                if(allowed.count(d)&&seen.insert(d).second)todo.emplace_back(d,0);
            }
        }
        seen.clear();States accepting;
        for(auto it=order.rbegin();it!=order.rend();++it){
            if(!seen.insert(*it).second)continue;
            States component{*it};std::vector<State> todo{*it};
            while(!todo.empty()){
                b_.tick();auto v=todo.back();todo.pop_back();
                for(auto s:reverse_[v]){b_.tick();if(allowed.count(s)&&seen.insert(s).second){component.insert(s);todo.push_back(s);}}
            }
            bool cyclic=component.size()>1;
            if(!cyclic)for(auto d:g_.successors[*it]){b_.tick();if(d==*it){cyclic=true;break;}}
            if(!cyclic)continue;
            bool ok=true;
            for(const auto& j:justice_){
                bool found=false;for(auto state:component){b_.tick();if(j.count(state)){found=true;break;}}
                if(!found){ok=false;break;}
            }
            if(ok)accepting=join(std::move(accepting),component);
        }
        return until(allowed,std::move(accepting));
    }
    // Independent nested fixedpoint characterizes fair infinite paths
    // without using the SCC partition. Each justice set must be reachable
    // again after at least one transition, within the accepted region.
    States nested(const States& allowed){
        States z=allowed;
        for(;;){
            b_.tick();States next=z;
            if(justice_.empty())next=intersect(next,pre(z));
            else for(const auto& j:justice_){
                auto hits=intersect(z,j);
                next=intersect(next,pre(until(allowed,std::move(hits))));
            }
            if(next==z)return z;
            z=std::move(next);
        }
    }
    States eg(const States& allowed){return independent_?nested(allowed):scc(allowed);}
    States eu(const States& guard,const States& goal){return until(guard,intersect(goal,fair_));}
    States eval(const CTL& q,std::size_t depth){
        b_.tick();b_.depth(depth);
        using K=CTL::Kind;const auto k=q.kind();
        fp::require(q.args().size()==ctl_detail::arity(k),"invalid fair CTL arity");
        States result;
        if(k==K::Atom){auto it=g_.labels.find(q.name());fp::require(it!=g_.labels.end(),"undefined fair CTL atom");result=it->second;}
        else if(k==K::True)result=all_;
        else{
            auto a=eval(q.args()[0],depth+1);
            States d;if(q.args().size()==2)d=eval(q.args()[1],depth+1);
            switch(k){
            case K::Not:result=neg(a);break;
            case K::And:result=intersect(a,d);break;
            case K::Or:result=join(a,d);break;
            case K::EX:result=pre(intersect(a,fair_));break;
            case K::AX:result=neg(pre(intersect(neg(a),fair_)));break;
            case K::EF:result=eu(all_,a);break;
            case K::AF:result=neg(eg(neg(a)));break;
            case K::EG:result=eg(a);break;
            case K::AG:result=neg(eu(all_,neg(a)));break;
            case K::EU:result=eu(a,d);break;
            case K::AU:{
                auto no_goal=neg(d);
                // Dual of strong universal until: a fair path that first
                // violates guard before goal, or never reaches goal.
                result=neg(join(eu(no_goal,intersect(neg(a),no_goal)),eg(no_goal)));
                break;
            }
            default:throw fp::Error("unknown fair CTL operator");
            }
        }
        fp::bounded(cells_<b_.limits().nodes&&result.size()<=b_.limits().nodes-cells_-1,"fair CTL proof storage");
        cells_+=result.size()+1;b_.tick(result.size()+1);
        rows_.push_back(result);return result;
    }
public:
    Checker(const Kripke& g,const Justice& j,fp::Budget& b,bool independent)
        :g_(g),justice_(j),b_(b),independent_(independent){
        g.validate(b);fp::bounded(j.size()<=b.limits().nodes,"justice count limit");
        for(const auto& set:j){b.tick();logics::temporal_detail::validate_states(g,set,b);}
        reverse_.resize(g.successors.size());std::size_t edges=0;
        for(State s=0;s<g.successors.size();++s){
            b.tick();all_.insert(s);
            for(auto d:g.successors[s]){b.tick();fp::bounded(edges++<b.limits().nodes,"fair CTL edge storage");reverse_[d].push_back(s);}
        }
        fair_=eg(all_);
    }
    std::vector<States> run(const CTL& q){(void)eval(q,1);return std::move(rows_);}
};
inline void replay(const Kripke& g,const Justice& j,const CTL& q,const FairEvidence& e,fp::Budget& b){
    fp::require(e.status==fp::Status::Checked,"missing fair CTL evidence");
    fp::bounded(e.rows.size()<=b.limits().nodes,"fair CTL row limit");
    auto expected=Checker(g,j,b,true).run(q);
    fp::require(expected.size()==e.rows.size(),"fair CTL row count mismatch");
    for(std::size_t i=0;i<expected.size();++i){
        b.tick();fp::require(expected[i].size()==e.rows[i].size(),"fair CTL row size mismatch");
        b.tick(expected[i].size());fp::require(expected[i]==e.rows[i],"fair CTL truth set mismatch");
    }
}
inline std::string identity(const Kripke& g,const Justice& j,const CTL& q,fp::Budget& b){
    auto out=temporal_wire::identity(g,q,b);temporal_wire::number(out,j.size(),b);
    for(const auto& set:j)temporal_wire::indices(out,set,b);
    return out;
}
}
inline FairEvidence certify_fair_ctl(const Kripke& g,const Justice& justice,const CTL& q,fp::Limits limits={}){
    try{
        fp::Budget b(limits);FairEvidence e{fp::Status::Checked,fair_detail::Checker(g,justice,b,false).run(q),"SCC and nested fixpoint agree"};
        fair_detail::replay(g,justice,q,e,b);return e;
    }catch(const fp::Error& e){return {e.status(),{},e.what()};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,{},"allocation failure"};}
}
inline fp::Diagnostic check_fair_ctl(const Kripke& g,const Justice& justice,const CTL& q,const FairEvidence& e,fp::Limits limits={}){
    try{fp::Budget b(limits);fair_detail::replay(g,justice,q,e,b);return {fp::Status::Checked,"replayed fair CTL truth tables",{}};}
    catch(const fp::Error& err){return {err.status(),err.what(),{}};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,"allocation failure",{}};}
}
inline CTLInitialResult check_fair_initial(const Kripke& g,const Justice& justice,const CTL& q,const FairEvidence& e,fp::Limits limits={}){
    try{
        fp::Budget b(limits);fair_detail::replay(g,justice,q,e,b);
        for(auto s:g.initial){b.tick();if(!e.rows.back().count(s))return {{fp::Status::Counterexample,"fair CTL fails at initial state",{}},s};}
        return {{fp::Status::Checked,"fair CTL holds at all initial states",{}},{}};
    }catch(const fp::Error& err){return {{err.status(),err.what(),{}},{}};}
    catch(const std::bad_alloc&){return {{fp::Status::ResourceLimit,"allocation failure",{}},{}};}
}
inline std::string serialize_fair_ctl(const Kripke& g,const Justice& j,const CTL& q,const FairEvidence& e,fp::Limits limits={}){
    fp::Budget b(limits);fair_detail::replay(g,j,q,e,b);
    std::string out="HPFCTL1;";temporal_wire::string(out,fair_detail::identity(g,j,q,b),b);
    temporal_wire::number(out,e.rows.size(),b);for(const auto& row:e.rows)temporal_wire::indices(out,row,b);
    return out;
}
inline FairEvidence deserialize_fair_ctl(const Kripke& g,const Justice& j,const CTL& q,std::string_view bytes,fp::Limits limits={}){
    fp::Budget b(limits);fp::require(bytes.substr(0,8)=="HPFCTL1;","fair CTL wire magic mismatch");
    fp::bounded(bytes.size()<=limits.bytes,"fair CTL wire byte limit");
    fp::wire::Reader in(bytes.substr(8),b);
    fp::require(in.take()==fair_detail::identity(g,j,q,b),"fair CTL model identity mismatch");
    FairEvidence e;e.status=fp::Status::Checked;auto n=in.count();
    for(std::size_t i=0;i<n;++i)e.rows.push_back(temporal_wire::read_set(in,b));
    in.end();fair_detail::replay(g,j,q,e,b);return e;
}
}
