#pragma once
#include "../semantic-ir/SemanticIR.hpp"
#include <functional>
#include <numeric>
namespace wetstone::concurrency::model {
using Order=semantic::Ordering;
using EventId=std::size_t;
enum class Kind { AtomicRead, AtomicWrite, AtomicExchange, PlainRead, PlainWrite };
struct Event {
    unsigned thread;
    std::string object;
    Kind kind;
    Order order=Order::None;
    std::int64_t value=0; // writes are literal; reads are unconstrained
};
inline bool read(const Event& e){return e.kind==Kind::AtomicRead||e.kind==Kind::PlainRead||e.kind==Kind::AtomicExchange;}
inline bool write(const Event& e){return e.kind==Kind::AtomicWrite||e.kind==Kind::PlainWrite||e.kind==Kind::AtomicExchange;}
inline bool atomic(const Event& e){return e.kind==Kind::AtomicRead||e.kind==Kind::AtomicWrite||e.kind==Kind::AtomicExchange;}
struct Program {std::vector<Event> events;std::map<std::string,std::int64_t> initial;};
struct Execution {
    // An absent source denotes the initial write of that location.
    std::map<EventId,std::optional<EventId>> reads_from;
    std::map<std::string,std::vector<EventId>> modification_order;
    std::map<EventId,std::int64_t> observations;
    std::set<std::pair<EventId,EventId>> happens_before,races;
};
struct Result {std::vector<Execution> executions;bool complete=true;std::size_t explored=0;};
inline void validate(const Program& p){
    std::map<std::string,bool> kinds;bool any_sc=false,any_non_sc=false;
    for(const auto& e:p.events){
        if(!p.initial.contains(e.object))throw std::invalid_argument("missing initial memory value");
        auto [it,inserted]=kinds.emplace(e.object,atomic(e));if(!inserted&&it->second!=atomic(e))throw std::invalid_argument("mixed atomic/plain object");
        if(!atomic(e)){if(e.order!=Order::None)throw std::invalid_argument("non-atomic ordering");continue;}
        if(e.order==Order::None||
          (e.order==Order::AcqRel&&e.kind!=Kind::AtomicExchange)||
          (e.kind==Kind::AtomicRead&&e.order==Order::Release)||(e.kind==Kind::AtomicWrite&&e.order==Order::Acquire))
            throw std::invalid_argument("unsupported atomic ordering");
        any_sc|=e.order==Order::SeqCst;any_non_sc|=e.order!=Order::SeqCst;
    }
    if(any_sc&&any_non_sc)throw std::invalid_argument("mixed SC and weak atomics outside profile");
}
// Axiomatic relaxed/release/acquire fixed-event fragment (literal exchanges, no fences),
// plus an all-SC fragment. Enumerates modification orders and reads-from
// maps, enforces happens-before acyclicity and all four coherence axioms.
// In the SC fragment, the SC order must be a linear extension satisfying
// read-from, modification order, and from-read edges.
inline Result enumerate(const Program& p,std::size_t budget=100000,std::size_t max_events=64){
    validate(p);Result out;
    auto n=p.events.size();if(n>max_events||n>256){out.complete=false;return out;}
    auto spend=[&](){if(!budget){out.complete=false;return false;}--budget;++out.explored;return true;};
    std::map<std::string,std::vector<EventId>> writes;
    std::vector<EventId> reads;
    bool sc=false;
    for(EventId i=0;i<n;++i){const auto& e=p.events[i];if(atomic(e)){
        if(read(e))reads.push_back(i);if(write(e))writes[e.object].push_back(i);sc|=e.order==Order::SeqCst;
    }}
    Execution candidate;
    using Matrix=std::vector<std::vector<bool>>;
    auto close=[&](Matrix& h){for(EventId k=0;k<n;++k)for(EventId i=0;i<n;++i)if(h[i][k])for(EventId j=0;j<n;++j)h[i][j]=h[i][j]||h[k][j];};
    auto acyclic=[&](const Matrix& h){for(EventId i=0;i<n;++i)if(h[i][i])return false;return true;};
    auto evaluate_candidate=[&](){
        if(!spend())return;
        Matrix hb(n,std::vector<bool>(n));
        for(EventId i=0;i<n;++i)for(EventId j=i+1;j<n;++j)if(p.events[i].thread==p.events[j].thread)hb[i][j]=true;
        std::map<EventId,std::size_t> rank;
        for(const auto& [obj,ws]:candidate.modification_order)for(std::size_t i=0;i<ws.size();++i)rank[ws[i]]=i+1;
        auto source_rank=[&](EventId r){auto src=candidate.reads_from.at(r);return src?rank.at(*src):std::size_t{0};};
        for(auto r:reads){
            auto src=candidate.reads_from.at(r);const auto& re=p.events[r];
            if(re.kind==Kind::AtomicExchange&&source_rank(r)+1!=rank.at(r))return;
            if(!src)continue;
            if(re.order!=Order::Acquire&&re.order!=Order::SeqCst&&re.order!=Order::AcqRel)continue;
            const auto& mo=candidate.modification_order.at(re.object);
            // C11 release sequence: contiguous same-thread writes headed
            // by release, including cross-thread RMWs. Its synchronizing head may precede src.
            auto last=source_rank(r)-1;
            for(std::size_t head=0;head<=last;++head){
                auto w=mo[head];const auto& we=p.events[w];
                if(we.order!=Order::Release&&we.order!=Order::SeqCst&&we.order!=Order::AcqRel)continue;
                bool sequence=true;for(std::size_t k=head+1;k<=last;++k)if(p.events[mo[k]].thread!=we.thread&&p.events[mo[k]].kind!=Kind::AtomicExchange){sequence=false;break;}
                if(sequence)hb[w][r]=true;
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
        if(sc){
            auto order=hb;
            for(const auto& [obj,ws]:candidate.modification_order)for(std::size_t i=0;i<ws.size();++i)for(std::size_t j=i+1;j<ws.size();++j)order[ws[i]][ws[j]]=true;
            for(auto r:reads){
                auto src=candidate.reads_from.at(r);if(src)order[*src][r]=true;
                for(auto w:candidate.modification_order[p.events[r].object])if(w!=r&&rank.at(w)>source_rank(r))order[r][w]=true;
            }
            close(order);if(!acyclic(order))return;
        }
        auto execution=candidate;
        for(auto r:reads){auto src=candidate.reads_from.at(r);execution.observations[r]=src?p.events[*src].value:p.initial.at(p.events[r].object);}
        for(EventId i=0;i<n;++i)for(EventId j=0;j<n;++j)if(hb[i][j])execution.happens_before.emplace(i,j);
        for(EventId i=0;i<n;++i)for(EventId j=i+1;j<n;++j)
            if(!atomic(p.events[i])&&!atomic(p.events[j])&&p.events[i].object==p.events[j].object&&
               p.events[i].thread!=p.events[j].thread&&(!read(p.events[i])||!read(p.events[j]))&&!hb[i][j]&&!hb[j][i])
                execution.races.emplace(i,j);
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
}
