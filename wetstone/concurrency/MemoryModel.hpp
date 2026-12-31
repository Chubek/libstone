#pragma once
#include "../semantic-ir/SemanticIR.hpp"
#include "Values.hpp"
#include <algorithm>
#include <functional>
#include <numeric>
#include <utility>
namespace wetstone::concurrency::model {
using Order=semantic::Ordering;
using Edge=std::pair<EventId,EventId>;
using Relation=std::set<Edge>;
enum class Kind { AtomicRead, AtomicWrite, AtomicExchange, PlainRead, PlainWrite, Fence,
    AtomicCompareExchange, AtomicFetchAdd, AtomicFetchSub, AtomicFetchAnd, AtomicFetchOr,
    AtomicFetchXor, MutexLock, MutexUnlock, Evaluation, SignalFence, MutexTryLock, ThreadCreate, ThreadJoin };
struct Event {
    unsigned thread=0;
    std::string object;
    Kind kind=Kind::Evaluation;
    Order order=Order::None;
    Word value=0;
    Word expected=0;
    Order failure_order=Order::Relaxed;
    bool weak=false;
    std::optional<ValueExpr> value_expr,expected_expr,guard,address_expr;
    std::vector<std::string> address_choices;
    std::optional<unsigned> peer_thread; // successful create/join marker
};
inline bool rmw(const Event& e){
    switch(e.kind){
    case Kind::AtomicExchange:case Kind::AtomicCompareExchange:case Kind::AtomicFetchAdd:
    case Kind::AtomicFetchSub:case Kind::AtomicFetchAnd:case Kind::AtomicFetchOr:case Kind::AtomicFetchXor:return true;
    default:return false;
    }
}
inline bool read(const Event& e){return e.kind==Kind::AtomicRead||e.kind==Kind::PlainRead||rmw(e);}
inline bool write(const Event& e){return e.kind==Kind::AtomicWrite||e.kind==Kind::PlainWrite||rmw(e);}
inline bool atomic(const Event& e){return e.kind==Kind::AtomicRead||e.kind==Kind::AtomicWrite||rmw(e);}
inline bool mutex(const Event& e){return e.kind==Kind::MutexLock||e.kind==Kind::MutexUnlock||e.kind==Kind::MutexTryLock;}
inline bool fence(const Event& e){return e.kind==Kind::Fence;}
inline bool acquire(const Event& e){return e.order==Order::Acquire||e.order==Order::AcqRel||e.order==Order::SeqCst||(fence(e)&&e.order==Order::Consume);}
inline bool release(const Event& e){return e.order==Order::Release||e.order==Order::AcqRel||e.order==Order::SeqCst;}
inline bool sc(const Event& e){return e.order==Order::SeqCst&&e.kind!=Kind::SignalFence;}
struct Program {
    std::vector<Event> events;
    std::map<std::string,Word> initial;
    // Without an explicit relation, vector order within each thread is SB.
    // Supply a partial order for unsequenced C evaluations.
    std::optional<Relation> sequenced_before;
    Relation carries_dependency;
    // Proven library synchronizations (e.g. successful thrd_create/join,
    // call_once). Not an arbitrary inter-thread scheduling relation.
    Relation library_synchronizes_with;
    // Object representation widths; defaults to a 64-bit bitvector.
    std::map<std::string,unsigned> widths;
    // Frontend-resolved aliases of the same C memory location. Different
    // names sharing a location have one RF/MO and one conflict domain.
    std::map<std::string,std::string> aliases;
};
struct Execution {
    // An absent source denotes initialization of the location.
    std::map<EventId,std::optional<EventId>> reads_from;
    std::map<std::string,std::vector<EventId>> modification_order;
    std::map<EventId,Word> observations;
    Relation happens_before,races;
    std::vector<EventId> sequential_order;
    std::map<EventId,bool> compare_exchange_success;
    std::map<EventId,bool> trylock_success;
    Relation sequenced_before,synchronizes_with,dependency_ordered_before,carries_dependency,unsequenced_conflicts;
    std::map<EventId,Word> written_values;
    std::map<std::string,std::vector<EventId>> mutex_order;
    std::map<EventId,std::string> locations;
    std::set<EventId> active_events;
    bool undefined_behavior()const{return !races.empty()||!unsequenced_conflicts.empty();}
};
struct Result {std::vector<Execution> executions;bool complete=true;std::size_t explored=0;};
namespace detail {
using Matrix=std::vector<std::vector<bool>>;
inline Matrix matrix(std::size_t n){return Matrix(n,std::vector<bool>(n));}
inline void close(Matrix& h){
    auto n=h.size();
    for(EventId k=0;k<n;++k)for(EventId i=0;i<n;++i)if(h[i][k])
        for(EventId j=0;j<n;++j)h[i][j]=h[i][j]||h[k][j];
}
inline bool acyclic(const Matrix& h){for(EventId i=0;i<h.size();++i)if(h[i][i])return false;return true;}
inline Relation edges(const Matrix& h){
    Relation out;for(EventId i=0;i<h.size();++i)for(EventId j=0;j<h.size();++j)if(h[i][j])out.emplace(i,j);return out;
}
inline Matrix sequenced(const Program& p){
    auto n=p.events.size();auto sb=matrix(n);
    if(p.sequenced_before){
        for(auto [a,b]:*p.sequenced_before){
            if(a>=n||b>=n||p.events[a].thread!=p.events[b].thread)throw std::invalid_argument("invalid sequenced-before edge");
            sb[a][b]=true;
        }
        close(sb);
    }else{
        for(EventId a=0;a<n;++a)for(EventId b=a+1;b<n;++b)if(p.events[a].thread==p.events[b].thread)sb[a][b]=true;
    }
    if(!acyclic(sb))throw std::invalid_argument("cyclic sequenced-before");
    return sb;
}
inline std::string location(const Program& p,const std::string& object){
    if(auto it=p.aliases.find(object);it!=p.aliases.end())return it->second;
    return object;
}
inline unsigned width(const Program& p,const std::string& object){
    auto it=p.widths.find(object);return it==p.widths.end()?64:it->second;
}
inline bool valid_order(Order order){
    switch(order){
    case Order::None:case Order::Relaxed:case Order::Consume:case Order::Acquire:
    case Order::Release:case Order::AcqRel:case Order::SeqCst:return true;
    default:return false;
    }
}
inline void validate_order(const Event& e){
    if(!valid_order(e.order))throw std::invalid_argument("invalid ordering");
    if(fence(e)||e.kind==Kind::SignalFence){
        if(!e.object.empty()||e.order==Order::None||e.address_expr)throw std::invalid_argument("invalid fence");
    }else if(!atomic(e)){
        if(e.order!=Order::None)throw std::invalid_argument("non-atomic ordering");
    }else{
        if(e.order==Order::None||
           (e.kind==Kind::AtomicRead&&(e.order==Order::Release||e.order==Order::AcqRel))||
           (e.kind==Kind::AtomicWrite&&(e.order==Order::Consume||e.order==Order::Acquire||e.order==Order::AcqRel)))
            throw std::invalid_argument("invalid atomic ordering");
        if(e.kind==Kind::AtomicCompareExchange){
            auto f=e.failure_order;
            if((f!=Order::Relaxed&&f!=Order::Consume&&f!=Order::Acquire&&f!=Order::SeqCst)||
               (f==Order::Consume&&e.order!=Order::Consume&&!acquire(e))||
               (f==Order::Acquire&&!acquire(e))||(f==Order::SeqCst&&!sc(e)))
                throw std::invalid_argument("invalid compare-exchange failure order");
        }
    }
}
inline void validate(const Program& p,const Matrix& sb){
    auto n=p.events.size();std::map<std::string,bool> kinds;
    for(const auto& [alias,object]:p.aliases)
        if(alias.empty()||p.initial.contains(alias)||!p.initial.contains(object)||p.aliases.contains(object))
            throw std::invalid_argument("invalid memory-location alias");
    for(const auto& [object,w]:p.widths)if(!p.initial.contains(object)||!w||w>64)throw std::invalid_argument("invalid object width");
    for(auto [a,b]:p.carries_dependency)
        if(a>=n||b>=n||!sb[a][b])throw std::invalid_argument("dependency must be sequenced within a thread");
    for(auto [a,b]:p.library_synchronizes_with)
        if(a>=n||b>=n||a==b||p.events[a].thread==p.events[b].thread)
            throw std::invalid_argument("invalid library synchronization");
    for(EventId i=0;i<n;++i){
        const auto& e=p.events[i];validate_order(e);
        if(read(e)||write(e)){
            if(bool(e.address_expr)!=!e.address_choices.empty())throw std::invalid_argument("address expression/choices mismatch");
            std::vector<std::string> objects=e.address_expr?e.address_choices:std::vector<std::string>{e.object};
            std::set<std::string> unique;
            for(const auto& symbol:objects){
                auto object=location(p,symbol);
                if(object.empty()||!p.initial.contains(object)||!unique.insert(symbol).second)throw std::invalid_argument("invalid memory location");
                auto [it,new_object]=kinds.emplace(object,atomic(e));
                if(!new_object&&it->second!=atomic(e))throw std::invalid_argument("mixed atomic/plain object");
            }
        }else if(mutex(e)){
            if(e.object.empty()||(p.initial.contains(e.object)||p.aliases.contains(e.object))||e.address_expr)throw std::invalid_argument("invalid mutex object");
        }else if(e.kind==Kind::ThreadCreate||e.kind==Kind::ThreadJoin){
            if(!e.peer_thread||*e.peer_thread==e.thread||!e.object.empty()||e.address_expr)
                throw std::invalid_argument("invalid thread operation");
        }else if(e.kind!=Kind::Evaluation&&!fence(e)&&e.kind!=Kind::SignalFence)
            throw std::invalid_argument("invalid event kind");
        if(e.peer_thread&&e.kind!=Kind::ThreadCreate&&e.kind!=Kind::ThreadJoin)
            throw std::invalid_argument("unexpected peer thread");
        if(e.value_expr&&!write(e))throw std::invalid_argument("value expression on non-write");
        if(e.expected_expr&&e.kind!=Kind::AtomicCompareExchange)throw std::invalid_argument("expected expression on non-CAS");
        std::function<void(const ValueExpr&,unsigned)> check=[&](const ValueExpr& x,unsigned depth){
            if(depth>128||x.args.size()!=arity(x.op))throw std::invalid_argument("invalid value expression");
            if(x.op==ValueOp::Read||x.op==ValueOp::CasSucceeded||x.op==ValueOp::TryLockSucceeded){
                if(x.event>=n||!sb[x.event][i]||
                   (x.op==ValueOp::Read&&!read(p.events[x.event]))||
                   (x.op==ValueOp::CasSucceeded&&p.events[x.event].kind!=Kind::AtomicCompareExchange)||
                   (x.op==ValueOp::TryLockSucceeded&&p.events[x.event].kind!=Kind::MutexTryLock))
                    throw std::invalid_argument("expression references non-preceding evaluation");
            }
            for(const auto& a:x.args)check(a,depth+1);
        };
        for(const auto* x:{&e.value_expr,&e.expected_expr,&e.guard,&e.address_expr})if(*x)check(**x,0);
    }
}
// 5.1.2.4: ITHB is closed under left SB prefix and composition. SW
// can have a right SB suffix; DOB cannot unless an actual dependency exists.
inline Matrix happens_before(const Matrix& sb,const Matrix& sw,const Matrix& dob){
    auto n=sb.size();auto inter=matrix(n);
    for(EventId i=0;i<n;++i)for(EventId j=0;j<n;++j){
        inter[i][j]=inter[i][j]||sw[i][j]||dob[i][j];
        if(sw[i][j])for(EventId k=0;k<n;++k)if(sb[j][k])inter[i][k]=true;
    }
    auto base=inter;
    for(EventId i=0;i<n;++i)for(EventId j=0;j<n;++j)if(sb[i][j])
        for(EventId k=0;k<n;++k)if(base[j][k])inter[i][k]=true;
    close(inter);
    for(EventId i=0;i<n;++i)for(EventId j=0;j<n;++j)inter[i][j]=inter[i][j]||sb[i][j];
    return inter;
}
}
inline void validate(const Program& p){detail::validate(p,detail::sequenced(p));}
namespace detail {
class Search {
    const Program& p;
    const Matrix sb;
    const std::size_t n;
    std::size_t remaining;
    Result result;
    std::vector<Event> shape;
    std::vector<bool> active;
    Execution candidate;
    bool spend(){
        if(!remaining){result.complete=false;return false;}
        --remaining;++result.explored;return true;
    }
    // Search for an S satisfying C11 7.17.3p6 and p9-p11. Do not
    // require a newer C++ coherence-order lift across weak operations.
    bool sequential_order(Execution& witness,const Matrix& hb,
        const std::map<EventId,std::size_t>& rank,const std::vector<EventId>& reads){
        std::vector<EventId> seq,fences;
        for(EventId i=0;i<n;++i)if(active[i]&&sc(shape[i])){
            seq.push_back(i);if(fence(shape[i]))fences.push_back(i);
        }
        if(seq.empty())return true;
        auto source_rank=[&](EventId r){
            auto src=witness.reads_from.at(r);return src?rank.at(*src):std::size_t{0};
        };
        auto order=matrix(n);
        for(auto a:seq)for(auto b:seq)if(hb[a][b])order[a][b]=true;
        for(auto a:seq)if(write(shape[a]))for(auto b:seq)
            if(write(shape[b])&&shape[a].object==shape[b].object&&rank.at(a)<rank.at(b))order[a][b]=true;
        // p9: SC writes before a fence may not be newer in MO than a
        // subsequent read's source. SC modification order is already fixed.
        for(auto r:reads)if(atomic(shape[r])){
            for(auto f:fences)if(sb[f][r])for(auto w:seq)
                if(write(shape[w])&&shape[w].object==shape[r].object&&rank.at(w)>source_rank(r))order[f][w]=true;
            // p10/p11: if the observed modification is too old for an
            // earlier fence, the fence must occur after the SC read/fence.
            auto it=witness.modification_order.find(shape[r].object);
            if(it==witness.modification_order.end())continue;
            for(auto w:it->second)if(rank.at(w)>source_rank(r))
                for(auto x:fences)if(sb[w][x]){
                    if(sc(shape[r]))order[r][x]=true;
                    for(auto y:fences)if(x!=y&&sb[y][r])order[y][x]=true;
                }
        }
        close(order);if(!acyclic(order))return false;
        // p6 is a last-preceding-SC-write condition, not simply RF/MO/FR
        // ordering. A weak source need not follow that write in MO; it
        // must not happen-before the last SC write.
        std::vector<EventId> prefix;
        std::set<EventId> todo(seq.begin(),seq.end());
        std::map<std::string,EventId> last;
        std::function<bool()> visit=[&](){
            if(!spend())return false;
            if(todo.empty()){witness.sequential_order=prefix;return true;}
            auto options=todo;
            for(auto e:options){
                if(!result.complete)return false;
                if(std::any_of(todo.begin(),todo.end(),[&](auto a){return order[a][e];}))continue;
                const auto& event=shape[e];
                auto it=last.find(event.object);
                auto prior=it==last.end()?std::optional<EventId>{}:std::optional<EventId>{it->second};
                if(read(event)){
                    auto src=witness.reads_from.at(e);
                    if(src&&sc(shape[*src])){if(src!=prior)continue;}
                    else if(prior&&(!src||hb[*src][*prior]))continue;
                }
                todo.erase(e);prefix.push_back(e);
                if(write(event))last[event.object]=e;
                if(visit())return true;
                if(write(event)){if(prior)last[event.object]=*prior;else last.erase(event.object);}
                prefix.pop_back();todo.insert(e);
            }
            return false;
        };
        return visit();
    }
    void evaluate_candidate(const std::vector<EventId>& reads){
        if(!spend())return;
        Execution w=candidate;
        auto dep=matrix(n),cause=matrix(n),sw=matrix(n),dob=matrix(n);
        std::map<EventId,std::size_t> rank;
        for(const auto& [obj,ws]:w.modification_order)
            for(std::size_t i=0;i<ws.size();++i)rank[ws[i]]=i+1;
        auto source_rank=[&](EventId r){auto src=w.reads_from.at(r);return src?rank.at(*src):std::size_t{0};};
        for(auto r:reads)if(rmw(shape[r])&&source_rank(r)+1!=rank.at(r))return;
        for(auto [a,b]:p.carries_dependency)if(active[a]&&active[b])dep[a][b]=cause[a][b]=true;
        for(auto [a,b]:p.library_synchronizes_with)if(active[a]&&active[b])sw[a][b]=true;
        // A successful create completion synchronizes with child entry;
        // child termination synchronizes with successful join completion.
        // For partial SB use all minimal/maximal active child evaluations.
        std::set<unsigned> declared_children;
        std::map<unsigned,EventId> creates,joins;
        for(EventId i=0;i<n;++i){
            const auto& e=p.events[i];
            if(e.kind==Kind::ThreadCreate){
                declared_children.insert(*e.peer_thread);
                if(active[i]&&!creates.emplace(*e.peer_thread,i).second)return;
            }
            if(e.kind==Kind::ThreadJoin&&active[i]&&!joins.emplace(*e.peer_thread,i).second)return;
        }
        for(EventId i=0;i<n;++i)if(active[i]){
            auto thread=shape[i].thread;
            if(declared_children.contains(thread)&&!creates.contains(thread))return;
            if(auto it=creates.find(thread);it!=creates.end()){
                bool first=true;for(EventId j=0;j<n;++j)if(active[j]&&sb[j][i]){first=false;break;}
                if(first)sw[it->second][i]=true;
                // Child evaluations cannot justify the creation that must
                // occur before that thread exists.
                cause[it->second][i]=true;
            }
            if(auto it=joins.find(thread);it!=joins.end()){
                bool last=true;for(EventId j=0;j<n;++j)if(active[j]&&sb[i][j]){last=false;break;}
                if(last)sw[i][it->second]=true;
                cause[i][it->second]=true;
            }
        }
        for(const auto& [thread,id]:joins){
            if(declared_children.contains(thread)&&!creates.contains(thread))return;
            if(auto it=creates.find(thread);it!=creates.end()){
                sw[it->second][id]=true;cause[it->second][id]=true;
            }
        }
        for(auto r:reads)if(auto src=w.reads_from.at(r)){
            cause[*src][r]=true;
            // A same-thread scalar write that supplies a subsequent load
            // carries a C11 dependency through that scalar.
            if(sb[*src][r])dep[*src][r]=true;
        }
        // Values are obtained from actual RF sources, not a guessed finite
        // set of integers. Recursive equations without a constructive value
        // are rejected; a separate causality check covers control/address.
        std::vector<bool> reading(n),writing(n);
        std::function<std::optional<Word>(EventId)> get_read,get_write;
        auto term=[&](const ValueExpr& expr,EventId event,bool carries)->std::optional<Word>{
            auto v=model::evaluate(expr,[&](EventId id,ValueOp op)->std::optional<Word>{
                if(!active[id])return {};
                if(op==ValueOp::CasSucceeded){auto it=w.compare_exchange_success.find(id);return it==w.compare_exchange_success.end()?std::nullopt:std::optional<Word>(it->second);}
                if(op==ValueOp::TryLockSucceeded){auto it=w.trylock_success.find(id);return it==w.trylock_success.end()?std::nullopt:std::optional<Word>(it->second);}
                return get_read(id);
            });
            if(!v)return {};
            for(auto id:v->causes)cause[id][event]=true;
            if(carries)for(auto id:v->carries)dep[id][event]=true;
            return v->value;
        };
        get_read=[&](EventId r)->std::optional<Word>{
            if(auto it=w.observations.find(r);it!=w.observations.end())return it->second;
            if(!active[r]||!read(shape[r])||reading[r])return {};
            reading[r]=true;auto src=w.reads_from.at(r);
            auto v=src?get_write(*src):std::optional<Word>(narrow(p.initial.at(shape[r].object),width(p,shape[r].object)));
            reading[r]=false;if(v)w.observations[r]=*v;return v;
        };
        get_write=[&](EventId a)->std::optional<Word>{
            if(auto it=w.written_values.find(a);it!=w.written_values.end())return it->second;
            if(!active[a]||!write(shape[a])||writing[a])return {};
            writing[a]=true;
            const auto& e=shape[a];
            auto v=e.value_expr?term(*e.value_expr,a,true):std::optional<Word>(e.value);
            if(v&&rmw(e)&&e.kind!=Kind::AtomicExchange){
                auto old=get_read(a);
                if(!old)v.reset();
                else{auto x=bits(*old),y=bits(*v);
                    switch(e.kind){
                    case Kind::AtomicFetchAdd:v=word(x+y);break;case Kind::AtomicFetchSub:v=word(x-y);break;
                    case Kind::AtomicFetchAnd:v=word(x&y);break;case Kind::AtomicFetchOr:v=word(x|y);break;
                    case Kind::AtomicFetchXor:v=word(x^y);break;default:break;
                    }
                }
            }
            writing[a]=false;
            if(v){*v=narrow(*v,width(p,e.object));w.written_values[a]=*v;}
            return v;
        };
        for(auto r:reads)if(!get_read(r))return;
        for(EventId a=0;a<n;++a)if(active[a]&&write(shape[a])&&!get_write(a))return;
        for(EventId a=0;a<n;++a){
            const auto& orig=p.events[a];
            if(orig.guard){auto v=term(*orig.guard,a,false);if(!v||bool(*v)!=active[a])return;}
            if(!active[a])continue;
            w.active_events.insert(a);
            if(orig.address_expr){
                auto v=term(*orig.address_expr,a,true);
                if(!v||*v<0||static_cast<std::uint64_t>(*v)>=orig.address_choices.size()||
                   location(p,orig.address_choices[static_cast<std::size_t>(*v)])!=shape[a].object)return;
            }
            if(read(shape[a])||write(shape[a]))w.locations[a]=shape[a].object;
            if(orig.kind==Kind::AtomicCompareExchange){
                auto expected=orig.expected_expr?term(*orig.expected_expr,a,true):std::optional<Word>(orig.expected);
                if(!expected)return;
                bool equal=w.observations.at(a)==narrow(*expected,width(p,shape[a].object));
                auto success=w.compare_exchange_success.at(a);
                if((success&&!equal)||(!success&&equal&&!orig.weak))return;
            }
        }
        close(cause);if(!acyclic(cause))return;
        close(dep);
        // Release sequences (same-thread writes and arbitrary RMWs), plus
        // acquire/release fence synchronization and consume DOB.
        for(auto r:reads)if(atomic(shape[r])){
            auto src=w.reads_from.at(r);if(!src)continue;
            const auto& re=shape[r];const auto& mo=w.modification_order.at(re.object);
            auto last=source_rank(r)-1;
            for(std::size_t h=0;h<=last;++h){
                auto a=mo[h];const auto& we=shape[a];bool sequence=true;
                for(std::size_t k=h+1;k<=last;++k)if(shape[mo[k]].thread!=we.thread&&!rmw(shape[mo[k]])){sequence=false;break;}
                if(!sequence)continue;
                if(release(we)&&re.order==Order::Consume&&we.thread!=re.thread){
                    dob[a][r]=true;
                    for(EventId b=0;b<n;++b)if(dep[r][b])dob[a][b]=true;
                }
                std::vector<EventId> heads,tails;
                if(release(we))heads.push_back(a);
                if(acquire(re))tails.push_back(r);
                for(EventId f=0;f<n;++f)if(active[f]&&fence(shape[f])){
                    if(release(shape[f])&&sb[f][a])heads.push_back(f);
                    if(acquire(shape[f])&&sb[r][f])tails.push_back(f);
                }
                for(auto a2:heads)for(auto b:tails)sw[a2][b]=true;
            }
        }
        for(const auto& [object,ms]:w.mutex_order){
            std::optional<EventId> unlock;
            for(auto e:ms)if(shape[e].kind==Kind::MutexUnlock)unlock=e;
                else if(unlock)sw[*unlock][e]=true;
        }
        auto hb=happens_before(sb,sw,dob);if(!acyclic(hb))return;
        // Four coherence requirements, including RF-not-from-hb-future.
        for(EventId a=0;a<n;++a)if(active[a])for(EventId b=0;b<n;++b)if(active[b]&&hb[a][b]){
            const auto& x=shape[a];const auto& y=shape[b];
            if(x.object!=y.object||!atomic(x)||!atomic(y))continue;
            if(write(x)&&write(y)&&rank.at(a)>=rank.at(b))return;
            if(write(x)&&read(y)&&rank.at(a)>source_rank(b))return;
            if(read(x)&&write(y)&&source_rank(a)>=rank.at(b))return;
            if(read(x)&&read(y)&&source_rank(a)>source_rank(b))return;
        }
        for(const auto& [object,ms]:w.mutex_order)
            for(std::size_t i=0;i<ms.size();++i)for(std::size_t j=i+1;j<ms.size();++j)
                if(hb[ms[j]][ms[i]])return;
        if(!sequential_order(w,hb,rank,reads))return;
        // Conflicts are between evaluations on the same C memory location,
        // not arbitrary byte ranges; correctly lowered aliases share a name.
        for(EventId a=0;a<n;++a)if(active[a])for(EventId b=a+1;b<n;++b)if(active[b]){
            const auto& x=shape[a];const auto& y=shape[b];
            if(x.object!=y.object||!(read(x)||write(x))||!(read(y)||write(y))||(!write(x)&&!write(y)))continue;
            if(x.thread!=y.thread&&(!atomic(x)||!atomic(y))&&!hb[a][b]&&!hb[b][a])w.races.emplace(a,b);
            if(x.thread==y.thread&&!sb[a][b]&&!sb[b][a])w.unsequenced_conflicts.emplace(a,b);
        }
        // In a defined execution, a non-atomic read has a visible write (or
        // initialization), with no intervening HB write to the same location.
        // For UB witnesses do not advertise invented plain read values.
        if(!w.undefined_behavior()){
            for(auto r:reads)if(!atomic(shape[r])){
                auto src=w.reads_from.at(r);if(src&&!hb[*src][r])return;
                for(EventId a=0;a<n;++a)if(active[a]&&write(shape[a])&&shape[a].object==shape[r].object&&hb[a][r]){
                    if(!src||(*src!=a&&hb[*src][a]))return;
                }
            }
        }else for(auto r:reads)if(!atomic(shape[r]))w.observations.erase(r);
        w.sequenced_before=edges(sb);w.synchronizes_with=edges(sw);
        w.dependency_ordered_before=edges(dob);w.carries_dependency=edges(dep);
        w.happens_before=edges(hb);
        auto active_relation=[&](Relation& r){
            std::erase_if(r,[&](auto e){return !active[e.first]||!active[e.second];});
        };
        for(auto* r:{&w.sequenced_before,&w.synchronizes_with,&w.dependency_ordered_before,&w.carries_dependency,&w.happens_before})
            active_relation(*r);
        result.executions.push_back(std::move(w));
    }
    void explore_shape(){
        std::map<std::string,std::vector<EventId>> all_writes,atomic_writes,mutexes;
        std::vector<EventId> reads;
        for(EventId i=0;i<n;++i)if(active[i]){
            const auto& e=shape[i];
            if(read(e))reads.push_back(i);
            if(write(e)){
                all_writes[e.object].push_back(i);
                if(atomic(e))atomic_writes[e.object].push_back(i);
            }
            if(mutex(e))mutexes[e.object].push_back(i);
        }
        candidate.modification_order.clear();candidate.mutex_order.clear();candidate.reads_from.clear();
        // Preselect RF for an RMW directly from its chosen MO predecessor.
        std::function<void(std::size_t)> choose_rf=[&](std::size_t i){
            if(!result.complete||!spend())return;
            if(i==reads.size()){evaluate_candidate(reads);return;}
            auto r=reads[i];const auto& e=shape[r];
            if(rmw(e)){
                const auto& mo=candidate.modification_order.at(e.object);
                auto pos=std::find(mo.begin(),mo.end(),r);
                candidate.reads_from[r]=pos==mo.begin()?std::nullopt:std::optional<EventId>(*std::prev(pos));
                choose_rf(i+1);return;
            }
            candidate.reads_from[r]=std::nullopt;choose_rf(i+1);
            if(auto it=all_writes.find(e.object);it!=all_writes.end())for(auto a:it->second){
                if(!result.complete)break;
                if(a==r||sb[r][a])continue;
                candidate.reads_from[r]=a;choose_rf(i+1);
            }
        };
        using Iter=decltype(atomic_writes)::const_iterator;
        std::function<void(Iter)> choose_mo=[&](Iter it){
            if(!result.complete||!spend())return;
            if(it==atomic_writes.end()){choose_rf(0);return;}
            auto ws=it->second;
            do{
                if(!spend())return;
                bool valid=true;
                for(std::size_t a=0;a<ws.size();++a)for(std::size_t b=a+1;b<ws.size();++b)
                    if(sb[ws[b]][ws[a]])valid=false;
                if(valid){candidate.modification_order[it->first]=ws;choose_mo(std::next(it));}
                if(!result.complete)return;
            }while(std::next_permutation(ws.begin(),ws.end()));
        };
        std::function<void(Iter)> choose_mutex=[&](Iter it){
            if(!result.complete||!spend())return;
            if(it==mutexes.end()){choose_mo(atomic_writes.begin());return;}
            // Enumerate ownership-respecting total orders. Nonrecursive
            // successful lock/unlock events; callers represent other cases
            // using guards/library synchronization.
            std::vector<EventId> prefix;std::set<EventId> todo(it->second.begin(),it->second.end());
            std::function<void(std::optional<unsigned>)> extend=[&](std::optional<unsigned> owner){
                if(!result.complete||!spend())return;
                if(todo.empty()){candidate.mutex_order[it->first]=prefix;choose_mutex(std::next(it));return;}
                auto options=todo;
                for(auto e:options){
                    if(!result.complete)return;
                    if(std::any_of(todo.begin(),todo.end(),[&](auto a){return sb[a][e];}))continue;
                    const auto& event=shape[e];bool lock=event.kind==Kind::MutexLock;
                    if(lock?bool(owner):(!owner||*owner!=event.thread))continue;
                    todo.erase(e);prefix.push_back(e);
                    extend(lock?std::optional<unsigned>(event.thread):std::nullopt);
                    prefix.pop_back();todo.insert(e);
                }
            };
            extend(std::nullopt);
        };
        choose_mutex(mutexes.begin());
    }
    // Only events with a guard, dynamic address or CAS have multiple shapes.
    // The chosen shapes are verified against actual RF-derived values later.
    void choose_shape(EventId i){
        if(!result.complete||!spend())return;
        if(i==n){explore_shape();return;}
        const auto& orig=p.events[i];auto& e=shape[i];
        if(orig.guard){
            active[i]=false;candidate.compare_exchange_success.erase(i);candidate.trylock_success.erase(i);choose_shape(i+1);
            if(!result.complete)return;
        }
        active[i]=true;
        auto with_location=[&](){
            if(orig.kind==Kind::AtomicCompareExchange){
                e.kind=Kind::AtomicExchange;e.order=orig.order;candidate.compare_exchange_success[i]=true;choose_shape(i+1);
                e.kind=Kind::AtomicRead;e.order=orig.failure_order;candidate.compare_exchange_success[i]=false;choose_shape(i+1);
                candidate.compare_exchange_success.erase(i);e.kind=orig.kind;e.order=orig.order;
            }else if(orig.kind==Kind::MutexTryLock){
                // C11 trylock can fail spuriously; failure commits no mutex
                // ownership and introduces no synchronizes-with edge.
                e.kind=Kind::MutexLock;candidate.trylock_success[i]=true;choose_shape(i+1);
                e.kind=Kind::Evaluation;candidate.trylock_success[i]=false;choose_shape(i+1);
                candidate.trylock_success.erase(i);e.kind=orig.kind;
            }else choose_shape(i+1);
        };
        if(orig.address_expr){
            std::set<std::string> seen;
            for(const auto& symbol:orig.address_choices){
                e.object=location(p,symbol);if(!seen.insert(e.object).second)continue;
                with_location();if(!result.complete)break;
            }
        }else{
            if(read(orig)||write(orig))e.object=location(p,orig.object);
            with_location();
        }
        e=orig;
    }
public:
    Search(const Program& program,std::size_t budget)
        :p(program),sb(sequenced(p)),n(p.events.size()),remaining(budget),shape(p.events),active(n,true){validate(p,sb);}
    Result run(){choose_shape(0);return std::move(result);}
};
}
inline Result enumerate(const Program& p,std::size_t budget=100000,std::size_t max_events=64){
    if(p.events.size()>max_events||p.events.size()>256)return {{},false,0};
    return detail::Search(p,budget).run();
}
// Compatibility entry point; the same engine handles all event shapes.
inline Result enumerate_fixed(const Program& p,std::size_t budget,std::size_t max_events){
    for(const auto& e:p.events)if(e.guard||e.address_expr||(e.kind==Kind::AtomicCompareExchange||e.kind==Kind::MutexTryLock))
        throw std::invalid_argument("non-fixed event shape");
    return enumerate(p,budget,max_events);
}
}
