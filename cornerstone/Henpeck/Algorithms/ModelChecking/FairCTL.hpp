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
struct FairEGLasso {
    std::vector<State> path; // Includes the closing copy of path[loop_start].
    std::size_t loop_start=0;
};
struct FairEGResult {
    fp::Diagnostic diagnostic;
    std::optional<FairEGLasso> lasso;
};
namespace fair_detail {
class Checker {
    const Kripke& g_;
    const Justice& justice_;
    fp::Budget& b_;
    const bool independent_;
    States all_;
    std::optional<States> fair_;
    std::vector<std::vector<State>> reverse_;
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
    // Visit cyclic SCCs intersecting every justice set. Return early when the
    // consumer has enough (a witness only needs one reachable component).
    template<class Accept>
    void accepting_components(const States& allowed,Accept accept){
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
        seen.clear();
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
            if(ok&&accept(std::move(component)))return;
        }
    }
    States scc(const States& allowed){
        States accepting;
        accepting_components(allowed,[&](States component){
            accepting=join(std::move(accepting),component);
            return false;
        });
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
    const States& fair(){
        if(!fair_)fair_=globally(all_);
        return *fair_;
    }
    States eu(const States& guard,const States& goal){return until(guard,intersect(goal,fair()));}
    States eval(const CTL& q,States a,const States& d){
        using K=CTL::Kind;
        States result;
        switch(q.kind()){
        case K::Atom:{
            auto it=g_.labels.find(q.name());
            fp::require(it!=g_.labels.end(),"undefined fair CTL atom");
            result=it->second;
            break;
        }
        case K::True:result=all_;break;
        case K::Not:result=neg(a);break;
        case K::And:result=intersect(a,d);break;
        case K::Or:result=join(std::move(a),d);break;
        case K::EX:result=pre(intersect(a,fair()));break;
        case K::AX:result=neg(pre(intersect(neg(a),fair())));break;
        case K::EF:result=eu(all_,a);break;
        case K::AF:result=neg(globally(neg(a)));break;
        case K::EG:result=globally(a);break;
        case K::AG:result=neg(eu(all_,neg(a)));break;
        case K::EU:result=eu(a,d);break;
        case K::AU:{
            auto no_goal=neg(d);
            // A fair path either violates guard before goal or never reaches goal.
            result=neg(join(eu(no_goal,intersect(neg(a),no_goal)),globally(no_goal)));
            break;
        }
        default:throw fp::Error("unknown fair CTL operator");
        }
        fp::bounded(cells_<b_.limits().nodes&&result.size()<=b_.limits().nodes-cells_-1,"fair CTL proof storage");
        cells_+=result.size()+1;b_.tick(result.size()+1);
        return result;
    }
    template<class Row>
    States walk(const CTL& q,Row row){
        return logics::temporal_detail::postorder<States>(q,b_,[&](const CTL& node,States left,const States& right){
            auto result=eval(node,std::move(left),right);
            row(result);
            return result;
        });
    }
    void append(std::vector<State>& path,State state){
        fp::bounded(path.size()<b_.limits().nodes,"fair EG lasso length limit");
        b_.tick();path.push_back(state);
    }
    void extend(std::vector<State>& path,const States& allowed,const States& targets){
        const auto start=path.back();
        if(targets.count(start))return;
        const auto missing=g_.successors.size();
        b_.tick(missing);
        std::vector<State> parent(missing,missing);
        parent[start]=start;
        std::deque<State> todo{start};
        while(!todo.empty()){
            b_.tick();const auto src=todo.front();todo.pop_front();
            if(targets.count(src)){
                const auto first=path.size();
                for(auto state=src;state!=start;state=parent[state])append(path,state);
                std::reverse(path.begin()+first,path.end());
                return;
            }
            for(auto dst:g_.successors[src]){
                b_.tick();
                if(parent[dst]==missing&&allowed.count(dst)){parent[dst]=src;todo.push_back(dst);}
            }
        }
        throw fp::Error("accepting component path missing");
    }
public:
    Checker(const Kripke& g,const Justice& j,fp::Budget& b,bool independent)
        :g_(g),justice_(j),b_(b),independent_(independent){
        g.validate(b);fp::bounded(j.size()<=b.limits().nodes,"justice count limit");
        for(const auto& set:j){b.tick();logics::temporal_detail::validate_states(g,set,b);}
        reverse_.resize(g.successors.size());std::size_t edges=0;
        for(State s=0;s<g.successors.size();++s){
            b.tick();all_.insert(s);
            for(auto d:g.successors[s]){
                b.tick();fp::bounded(edges<b.limits().nodes,"fair CTL edge storage");
                ++edges;reverse_[d].push_back(s);
            }
        }
    }
    States globally(const States& allowed){return independent_?nested(allowed):scc(allowed);}
    States satisfying(const CTL& q){return walk(q,[](const States&){});}
    std::vector<States> run(const CTL& q){
        std::vector<States> rows;
        (void)walk(q,[&](const States& states){rows.push_back(states);});
        return rows;
    }
    void check(const CTL& q,const std::vector<States>& rows){
        std::size_t index=0;
        (void)walk(q,[&](const States& expected){
            fp::require(index<rows.size(),"missing fair CTL row");
            const auto& submitted=rows[index++];
            fp::require(expected.size()==submitted.size(),"fair CTL row size mismatch");
            b_.tick(expected.size());
            fp::require(expected==submitted,"fair CTL truth set mismatch");
        });
        fp::require(index==rows.size(),"trailing fair CTL rows");
    }
    std::optional<FairEGLasso> lasso(State start,const States& allowed){
        if(!allowed.count(start))return {};
        States reachable{start};
        std::deque<State> todo{start};
        while(!todo.empty()){
            b_.tick();auto src=todo.front();todo.pop_front();
            for(auto dst:g_.successors[src]){
                b_.tick();
                if(allowed.count(dst)&&reachable.insert(dst).second)todo.push_back(dst);
            }
        }
        States component;
        accepting_components(reachable,[&](States found){component=std::move(found);return true;});
        if(component.empty())return {};
        FairEGLasso out{{start},0};
        extend(out.path,reachable,component);
        out.loop_start=out.path.size()-1;
        for(const auto& set:justice_)extend(out.path,component,intersect(component,set));
        const auto entry=out.path[out.loop_start];
        if(out.path.size()-1==out.loop_start){
            // Even when every justice set holds at entry, the loop must
            // take a transition. A cyclic SCC has an internal successor.
            for(auto dst:g_.successors[entry]){
                b_.tick();
                if(component.count(dst)){append(out.path,dst);break;}
            }
        }
        extend(out.path,component,States{entry});
        return out;
    }
};
inline void replay(const Kripke& g,const Justice& j,const CTL& q,const FairEvidence& e,fp::Budget& b){
    fp::require(e.status==fp::Status::Checked,"missing fair CTL evidence");
    fp::bounded(e.rows.size()<=b.limits().nodes,"fair CTL row limit");
    Checker(g,j,b,true).check(q,e.rows);
}
inline void replay_lasso(const Kripke& g,const Justice& justice,const CTL& guard,State start,
                         const FairEGLasso& evidence,fp::Budget& b){
    const auto& path=evidence.path;
    fp::bounded(path.size()<=b.limits().nodes,"fair EG lasso length limit");
    fp::require(path.size()>=2&&evidence.loop_start<path.size()-1&&path.front()==start&&
                path.back()==path[evidence.loop_start],"invalid fair EG lasso shape");
    const auto allowed=Checker(g,justice,b,true).satisfying(guard);
    States loop;
    for(std::size_t i=0;i<path.size();++i){
        b.tick();
        fp::require(allowed.count(path[i]),"fair EG lasso state violates guard");
        if(i>=evidence.loop_start)loop.insert(path[i]);
        if(i==0)continue;
        bool found=false;
        for(auto dst:g.successors[path[i-1]]){
            b.tick();
            if(dst==path[i]){found=true;break;}
        }
        fp::require(found,"missing fair EG lasso transition");
    }
    for(const auto& set:justice){
        bool hit=false;
        for(auto state:loop){b.tick();if(set.count(state)){hit=true;break;}}
        fp::require(hit,"fair EG loop misses a justice set");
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
inline FairEGResult witness_fair_eg(const Kripke& g,const Justice& justice,const CTL& guard,State start,fp::Limits limits={}){
    try{
        fp::Budget b(limits);
        fp::require(start<g.successors.size(),"invalid fair EG start state");
        auto lasso=[&]{
            fair_detail::Checker finder(g,justice,b,false);
            return finder.lasso(start,finder.satisfying(guard));
        }();
        if(lasso){
            fair_detail::replay_lasso(g,justice,guard,start,*lasso,b);
            return {{fp::Status::Checked,"replayed fair EG lasso",{}},std::move(lasso)};
        }
        fair_detail::Checker verifier(g,justice,b,true);
        fp::require(!verifier.globally(verifier.satisfying(guard)).count(start),"fair EG witness search disagrees with replay");
        return {{fp::Status::Counterexample,"no fair path stays in the guard from this state",{}},{}};
    }catch(const fp::Error& e){return {{e.status(),e.what(),{}},{}};}
    catch(const std::bad_alloc&){return {{fp::Status::ResourceLimit,"allocation failure",{}},{}};}
}
inline fp::Diagnostic check_fair_eg_lasso(const Kripke& g,const Justice& justice,const CTL& guard,State start,
                                         const FairEGLasso& evidence,fp::Limits limits={}){
    try{
        fp::Budget b(limits);fair_detail::replay_lasso(g,justice,guard,start,evidence,b);
        return {fp::Status::Checked,"replayed fair EG lasso",{}};
    }catch(const fp::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,"allocation failure",{}};}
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
    temporal_wire::require_identity(in,fair_detail::identity(g,j,q,b),b,"fair CTL model identity mismatch");
    FairEvidence e;e.status=fp::Status::Checked;auto n=in.count();
    auto remaining=limits.nodes;
    temporal_wire::consume_cells(n,remaining);
    for(std::size_t i=0;i<n;++i)e.rows.push_back(temporal_wire::read_set(in,g.successors.size(),remaining));
    in.end();fair_detail::replay(g,j,q,e,b);return e;
}
inline std::string serialize_fair_eg_lasso(const Kripke& g,const Justice& j,const CTL& guard,State start,
                                           const FairEGLasso& evidence,fp::Limits limits={}){
    fp::Budget b(limits);fair_detail::replay_lasso(g,j,guard,start,evidence,b);
    std::string out="HPFEG1;";
    temporal_wire::string(out,fair_detail::identity(g,j,guard,b),b);
    temporal_wire::number(out,start,b);
    temporal_wire::number(out,evidence.loop_start,b);
    temporal_wire::indices(out,evidence.path,b);
    return out;
}
inline FairEGLasso deserialize_fair_eg_lasso(const Kripke& g,const Justice& j,const CTL& guard,State start,
                                             std::string_view bytes,fp::Limits limits={}){
    fp::Budget b(limits);fp::require(bytes.substr(0,7)=="HPFEG1;","fair EG wire magic mismatch");
    fp::bounded(bytes.size()<=limits.bytes,"fair EG wire byte limit");
    fp::wire::Reader in(bytes.substr(7),b);
    temporal_wire::require_identity(in,fair_detail::identity(g,j,guard,b),b,"fair EG model identity mismatch");
    const auto states=g.successors.size();
    fp::require(temporal_wire::read_state(in,states)==start,"fair EG start identity mismatch");
    const auto loop_start=in.number(';');
    auto remaining=limits.nodes;
    FairEGLasso out{temporal_wire::read_path(in,states,remaining),loop_start};
    in.end();fair_detail::replay_lasso(g,j,guard,start,out,b);return out;
}
}
