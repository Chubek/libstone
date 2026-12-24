#pragma once
#include "Counterexample.hpp"
#include <tuple>
#include <functional>
#include <list>

namespace weighstone::ccint {
// All semantic identities, assumptions and budgets are caller-supplied
// canonical values (not merely hashes). Revisions identify immutable IR
// snapshots; cache keys cannot cross distinct semantics or analysis limits.
struct QueryKey {
    std::string revision,query,semantics,assumptions,budget;
    auto key()const{return std::tie(revision,query,semantics,assumptions,budget);}
    bool operator<(const QueryKey& b)const{return key()<b.key();}
    bool operator==(const QueryKey& b)const{return key()==b.key();}
};
template<class T> class QueryCache {
    using Entry=std::pair<QueryKey,T>;
    using Iterator=typename std::list<Entry>::iterator;
    std::size_t capacity_,hits_=0,misses_=0;
    std::list<Entry> recent_;
    std::map<QueryKey,Iterator> index_;
public:
    explicit QueryCache(std::size_t capacity=1024):capacity_(capacity){}
    // Iterator-indexed cache must not be copied with stale iterators.
    QueryCache(const QueryCache&)=delete;QueryCache& operator=(const QueryCache&)=delete;
    QueryCache(QueryCache&&)=delete;QueryCache& operator=(QueryCache&&)=delete;
    std::optional<T> find(const QueryKey& key){
        auto it=index_.find(key);if(it==index_.end()){++misses_;return {};}
        ++hits_;recent_.splice(recent_.begin(),recent_,it->second);return it->second->second;
    }
    void insert(QueryKey key,T value){
        if(!capacity_)return;
        if(key.revision.empty()||key.query.empty()||key.semantics.empty())throw std::invalid_argument("incomplete query identity");
        auto it=index_.find(key);
        if(it!=index_.end()){it->second->second=std::move(value);recent_.splice(recent_.begin(),recent_,it->second);return;}
        recent_.emplace_front(std::move(key),std::move(value));
        try{index_.emplace(recent_.front().first,recent_.begin());}catch(...){recent_.pop_front();throw;}
        if(index_.size()>capacity_){index_.erase(recent_.back().first);recent_.pop_back();}
    }
    template<class Compute> T get_or_compute(const QueryKey& key,Compute&& compute){
        if(auto value=find(key))return *value;
        T value=std::invoke(std::forward<Compute>(compute));insert(key,value);return value;
    }
    void invalidate_revision(const std::string& revision){
        for(auto it=recent_.begin();it!=recent_.end();){
            if(it->first.revision==revision){index_.erase(it->first);it=recent_.erase(it);}else ++it;
        }
    }
    void clear(){index_.clear();recent_.clear();}
    std::size_t size()const{return index_.size();}
    std::size_t hits()const{return hits_;}
    std::size_t misses()const{return misses_;}
};
}
