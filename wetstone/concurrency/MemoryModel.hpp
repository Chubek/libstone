#pragma once
#include "../semantic-ir/SemanticIR.hpp"
#include <functional>
#include <numeric>
namespace wetstone::concurrency::model {
using Order=semantic::Ordering;
using EventId=std::size_t;
enum class Kind { AtomicRead, AtomicWrite, AtomicExchange, PlainRead, PlainWrite, Fence, AtomicCompareExchange };
struct Event {
    unsigned thread;
    std::string object;
    Kind kind;
    Order order=Order::None;
    std::int64_t value=0; // literal write / compare-exchange desired value
    std::int64_t expected=0;
    Order failure_order=Order::Relaxed;
    bool weak=false; // permit spurious compare-exchange failure
};
inline bool read(const Event& e){return e.kind==Kind::AtomicRead||e.kind==Kind::PlainRead||e.kind==Kind::AtomicExchange||e.kind==Kind::AtomicCompareExchange;}
inline bool write(const Event& e){return e.kind==Kind::AtomicWrite||e.kind==Kind::PlainWrite||e.kind==Kind::AtomicExchange||e.kind==Kind::AtomicCompareExchange;}
inline bool atomic(const Event& e){return e.kind==Kind::AtomicRead||e.kind==Kind::AtomicWrite||e.kind==Kind::AtomicExchange||e.kind==Kind::AtomicCompareExchange;}
inline bool fence(const Event& e){return e.kind==Kind::Fence;}
inline bool acquire(const Event& e){return e.order==Order::Acquire||e.order==Order::AcqRel||e.order==Order::SeqCst;}
inline bool release(const Event& e){return e.order==Order::Release||e.order==Order::AcqRel||e.order==Order::SeqCst;}
inline bool sc(const Event& e){return e.order==Order::SeqCst;}
struct Program {std::vector<Event> events;std::map<std::string,std::int64_t> initial;};
struct Execution {
    // An absent source denotes the initial write of that location.
    std::map<EventId,std::optional<EventId>> reads_from;
    std::map<std::string,std::vector<EventId>> modification_order;
    std::map<EventId,std::int64_t> observations;
    std::set<std::pair<EventId,EventId>> happens_before,races;
    // One deterministic witness to the SC total order (only SC events).
    std::vector<EventId> sequential_order;
    std::map<EventId,bool> compare_exchange_success;
};
struct Result {std::vector<Execution> executions;bool complete=true;std::size_t explored=0;};
inline void validate(const Program& p){
    std::map<std::string,bool> kinds;
    for(const auto& e:p.events){
        switch(e.order){
        case Order::None:case Order::Relaxed:case Order::Acquire:case Order::Release:
        case Order::AcqRel:case Order::SeqCst:break;
        default:throw std::invalid_argument("invalid ordering");
        }
        if(fence(e)){
            if(!e.object.empty()||e.order==Order::None)throw std::invalid_argument("invalid fence");
            continue;
        }
        if(!read(e)&&!write(e))throw std::invalid_argument("invalid event kind");
        if(!p.initial.contains(e.object))throw std::invalid_argument("missing initial memory value");
        auto [it,inserted]=kinds.emplace(e.object,atomic(e));if(!inserted&&it->second!=atomic(e))throw std::invalid_argument("mixed atomic/plain object");
        if(!atomic(e)){if(e.order!=Order::None)throw std::invalid_argument("non-atomic ordering");continue;}
        if(e.kind==Kind::AtomicCompareExchange){
            // Failure cannot release, and must not be stronger than success.
            if(e.order==Order::None||
               (e.failure_order!=Order::Relaxed&&e.failure_order!=Order::Acquire&&e.failure_order!=Order::SeqCst)||
               (e.failure_order==Order::Acquire&&!acquire(e))||
               (e.failure_order==Order::SeqCst&&!sc(e)))
                throw std::invalid_argument("invalid compare-exchange ordering");
            continue;
        }
        if(e.order==Order::None||
          (e.order==Order::AcqRel&&e.kind!=Kind::AtomicExchange)||
          (e.kind==Kind::AtomicRead&&e.order==Order::Release)||(e.kind==Kind::AtomicWrite&&e.order==Order::Acquire))
            throw std::invalid_argument("unsupported atomic ordering");
    }
}
// Fixed-event axiomatic profile with C11 release sequences, acquire/release
// fence synchronization, coherence and an SC order over SC operations/fences.
// SC coherence constraints are lifted through happens-before to SC fences.
// This is an explicit fragment, not a complete ISO C/C++ memory model.
inline Result enumerate_fixed(const Program& p,std::size_t budget,std::size_t max_events){
    validate(p);Result out;
    for(const auto& e:p.events)if(e.kind==Kind::AtomicCompareExchange)
        throw std::invalid_argument("compare-exchange must be materialized before fixed enumeration");
    auto n=p.events.size();if(n>max_events||n>256){out.complete=false;return out;}
    auto spend=[&](){if(!budget){out.complete=false;return false;}--budget;++out.explored;return true;};
    std::map<std::string,std::vector<EventId>> writes;
    std::vector<EventId> reads;
    std::vector<EventId> sequential,fences;
    for(EventId i=0;i<n;++i){
        const auto& e=p.events[i];
        if(sc(e))sequential.push_back(i);
        if(fence(e))fences.push_back(i);
        if(atomic(e)){
            if(read(e))reads.push_back(i);
            if(write(e))writes[e.object].push_back(i);
        }
    }
    auto sb=[&](EventId a,EventId b){return a<b&&p.events[a].thread==p.events[b].thread;};
    Execution candidate;
    using Matrix=std::vector<std::vector<bool>>;
    auto close=[&](Matrix& h){for(EventId k=0;k<n;++k)for(EventId i=0;i<n;++i)if(h[i][k])for(EventId j=0;j<n;++j)h[i][j]=h[i][j]||h[k][j];};
    auto acyclic=[&](const Matrix& h){for(EventId i=0;i<n;++i)if(h[i][i])return false;return true;};
    auto evaluate_candidate=[&](){
        if(!spend())return;
        Matrix hb(n,std::vector<bool>(n));
        for(EventId i=0;i<n;++i)for(EventId j=i+1;j<n;++j)if(sb(i,j))hb[i][j]=true;
        std::map<EventId,std::size_t> rank;
        for(const auto& [obj,ws]:candidate.modification_order)for(std::size_t i=0;i<ws.size();++i)rank[ws[i]]=i+1;
        auto source_rank=[&](EventId r){auto src=candidate.reads_from.at(r);return src?rank.at(*src):std::size_t{0};};
        for(auto r:reads){
            auto src=candidate.reads_from.at(r);const auto& re=p.events[r];
            if(re.kind==Kind::AtomicExchange&&source_rank(r)+1!=rank.at(r))return;
            if(!src)continue;
            const auto& mo=candidate.modification_order.at(re.object);
            // C11 release sequence: contiguous same-thread writes headed
            // by release, including cross-thread RMWs. Its synchronizing head may precede src.
            auto last=source_rank(r)-1;
            for(std::size_t head=0;head<=last;++head){
                auto w=mo[head];const auto& we=p.events[w];
                bool sequence=true;for(std::size_t k=head+1;k<=last;++k)if(p.events[mo[k]].thread!=we.thread&&p.events[mo[k]].kind!=Kind::AtomicExchange){sequence=false;break;}
                if(!sequence)continue;
                // A release fence can head a hypothetical release sequence
                // through a subsequent relaxed write. An acquire fence can
                // consume the sequence through an earlier relaxed read.
                std::vector<EventId> heads,tails;
                if(release(we))heads.push_back(w);
                if(acquire(re))tails.push_back(r);
                for(auto f:fences){
                    if(release(p.events[f])&&sb(f,w))heads.push_back(f);
                    if(acquire(p.events[f])&&sb(r,f))tails.push_back(f);
                }
                for(auto a:heads)for(auto b:tails)hb[a][b]=true;
            }
        }
        close(hb);if(!acyclic(hb))return;
        for(EventId i=0;i<n;++i)for(EventId j=0;j<n;++j){
            if(!hb[i][j])continue;
            const auto& a=p.events[i];const auto& b=p.events[j];
            if(a.object!=b.object||!atomic(a)||!atomic(b))continue;
            if(write(a)&&write(b)&&rank.at(i)>=rank.at(j))return; // WW
            if(write(a)&&read(b)&&rank.at(i)>source_rank(j))return; // WR
            if(read(a)&&write(b)&&source_rank(i)>=rank.at(j))return; // RW
            if(read(a)&&read(b)&&source_rank(i)>source_rank(j))return; // RR
        }
        std::vector<EventId> sc_order;
        if(!sequential.empty()){
            // Coherence-ordered-before: transitive closure of MO, RF and FR
            // on each atomic location. RMW does not have a FR edge to itself.
            Matrix coherence(n,std::vector<bool>(n));
            for(const auto& [obj,ws]:candidate.modification_order)
                for(std::size_t i=0;i<ws.size();++i)for(std::size_t j=i+1;j<ws.size();++j)coherence[ws[i]][ws[j]]=true;
            for(auto r:reads){
                auto src=candidate.reads_from.at(r);if(src)coherence[*src][r]=true;
                auto it=candidate.modification_order.find(p.events[r].object);
                if(it!=candidate.modification_order.end())
                    for(auto w:it->second)if(w!=r&&rank.at(w)>source_rank(r))coherence[r][w]=true;
            }
            close(coherence);if(!acyclic(coherence))return;
            Matrix order(n,std::vector<bool>(n));
            for(auto a:sequential)for(auto b:sequential)if(hb[a][b])order[a][b]=true;
            for(EventId a=0;a<n;++a)for(EventId b=0;b<n;++b)if(coherence[a][b]){
                // SC operations retain their coherence order. SC fences
                // before A / after B inherit the constraint (including
                // fence-to-fence edges through weak atomic operations).
                std::vector<EventId> before,after;
                if(sc(p.events[a]))before.push_back(a);
                if(sc(p.events[b]))after.push_back(b);
                for(auto f:sequential)if(fence(p.events[f])){
                    if(hb[f][a])before.push_back(f);
                    if(hb[b][f])after.push_back(f);
                }
                for(auto x:before)for(auto y:after)order[x][y]=true;
            }
            close(order);if(!acyclic(order))return;
            // Deterministic topological sort supplies a checkable total
            // order witness, without enumerating equivalent SC orders.
            std::set<EventId> todo(sequential.begin(),sequential.end());
            while(!todo.empty()){
                auto choice=std::find_if(todo.begin(),todo.end(),[&](auto b){
                    return std::none_of(todo.begin(),todo.end(),[&](auto a){return order[a][b];});
                });
                if(choice==todo.end())return;
                sc_order.push_back(*choice);todo.erase(choice);
            }
        }
        auto execution=candidate;execution.sequential_order=std::move(sc_order);
        for(auto r:reads){auto src=candidate.reads_from.at(r);execution.observations[r]=src?p.events[*src].value:p.initial.at(p.events[r].object);}
        for(EventId i=0;i<n;++i)for(EventId j=0;j<n;++j)if(hb[i][j])execution.happens_before.emplace(i,j);
        for(EventId i=0;i<n;++i)for(EventId j=i+1;j<n;++j)
            if(!atomic(p.events[i])&&!atomic(p.events[j])&&!fence(p.events[i])&&!fence(p.events[j])&&p.events[i].object==p.events[j].object&&
               p.events[i].thread!=p.events[j].thread&&(write(p.events[i])||write(p.events[j]))&&!hb[i][j]&&!hb[j][i])
                execution.races.emplace(i,j);
        // Plain reads have a unique visible write in race-free executions.
        // Do not assign arbitrary plain values to racy executions.
        if(execution.races.empty())for(EventId r=0;r<n;++r)if(p.events[r].kind==Kind::PlainRead){
            std::optional<EventId> latest;
            for(EventId w=0;w<n;++w)if(p.events[w].kind==Kind::PlainWrite&&
                p.events[w].object==p.events[r].object&&hb[w][r]&&(!latest||hb[*latest][w]))latest=w;
            execution.observations[r]=latest?p.events[*latest].value:p.initial.at(p.events[r].object);
        }
        out.executions.push_back(std::move(execution));
    };
    std::function<void(std::size_t)> choose_rf=[&](std::size_t i){
        if(!spend())return;if(i==reads.size()){evaluate_candidate();return;}
        auto r=reads[i];candidate.reads_from[r]=std::nullopt;choose_rf(i+1);
        auto it=writes.find(p.events[r].object);if(it==writes.end())return;
        for(auto w:it->second){if(!out.complete)break;if(w==r)continue;candidate.reads_from[r]=w;choose_rf(i+1);}
    };
    std::function<void(decltype(writes)::const_iterator)> choose_mo=[&](auto it){
        if(!spend())return;if(it==writes.end()){choose_rf(0);return;}
        auto ws=it->second;
        do{candidate.modification_order[it->first]=ws;choose_mo(std::next(it));if(!out.complete)break;}while(std::next_permutation(ws.begin(),ws.end()));
    };
    choose_mo(writes.begin());return out;
}
// Compare-exchange has two possible fixed-event shapes. Successful CAS is
// an RMW with the success ordering, failed CAS is a read with the failure
// ordering. The observed value validates each shape; a weak CAS may fail
// spuriously. All shape exploration shares the caller's work budget.
inline Result enumerate(const Program& p,std::size_t budget=100000,std::size_t max_events=64){
    validate(p);
    std::vector<EventId> choices;
    for(EventId i=0;i<p.events.size();++i)
        if(p.events[i].kind==Kind::AtomicCompareExchange)choices.push_back(i);
    if(choices.empty())return enumerate_fixed(p,budget,max_events);
    Result out;
    if(p.events.size()>max_events||p.events.size()>256){out.complete=false;return out;}
    Program materialized=p;std::map<EventId,bool> succeeded;
    auto spend=[&](){if(!budget){out.complete=false;return false;}--budget;++out.explored;return true;};
    std::function<void(std::size_t)> visit=[&](std::size_t i){
        if(!out.complete||!spend())return;
        if(i==choices.size()){
            auto executions=enumerate_fixed(materialized,budget,max_events);
            budget-=executions.explored;out.explored+=executions.explored;
            out.complete&=executions.complete;
            for(auto& witness:executions.executions){
                bool valid=true;
                for(auto [id,success]:succeeded){
                    const auto& original=p.events[id];bool equal=witness.observations.at(id)==original.expected;
                    if((success&&!equal)||(!success&&equal&&!original.weak)){valid=false;break;}
                }
                if(valid){witness.compare_exchange_success=succeeded;out.executions.push_back(std::move(witness));}
            }
            return;
        }
        auto id=choices[i];auto& event=materialized.events[id];
        const auto& original=p.events[id];
        event.kind=Kind::AtomicExchange;event.order=original.order;succeeded[id]=true;visit(i+1);
        event.kind=Kind::AtomicRead;event.order=original.failure_order;succeeded[id]=false;visit(i+1);
        event=original;
    };
    visit(0);return out;
}

}
