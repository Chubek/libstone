#pragma once
#include "PersistentCache.hpp"
#include "Analysis.hpp"
namespace wetstone::sdk {
// Persistent products are explicitly serialized by their producer. Full
// dependency keys AND products are included, so transitive changes invalidate
// downstream work even if filenames/functions are unchanged.
struct Product {
    std::string payload;bool complete=false;bool cached=false;
};
struct IncrementalPass {
    std::string name,version;
    std::vector<std::string> dependencies;
    std::function<Product(const semantic::Function&,const std::map<std::string,Product>&,std::size_t)> run;
};
class IncrementalRegistry {
    std::map<std::string,IncrementalPass> passes_;
public:
    void add(IncrementalPass pass){
        if(pass.name.empty()||pass.version.empty()||!pass.run)throw std::invalid_argument("invalid incremental pass");
        auto key=pass.name;if(!passes_.emplace(std::move(key),std::move(pass)).second)throw std::invalid_argument("duplicate incremental pass");
    }
    std::map<std::string,Product> analyze(PersistentCache& cache,const semantic::Function& f,
        const std::vector<std::string>& requested,std::string settings={},std::size_t budget=10000)const{
        f.validate();std::map<std::string,Product> products;
        std::map<std::string,std::string> keys;std::set<std::string> active;
        std::function<void(const std::string&)> visit=[&](const std::string& name){
            if(products.contains(name))return;
            if(!active.insert(name).second)throw std::invalid_argument("incremental dependency cycle");
            const auto& p=passes_.at(name);bool ready=true;
            CacheKey key{p.name,p.version,settings,{},budget};
            std::map<std::string,Product> deps;
            for(const auto& d:p.dependencies){
                visit(d);const auto& value=products.at(d);ready&=value.complete;
                deps.emplace(d,value);key.dependencies.push_back(keys.at(d));key.dependencies.push_back(value.payload);
            }
            auto canonical=key.canonical(f);keys[name]=canonical;
            if(!ready){products[name]={"dependency incomplete",false,false};}
            else if(auto hit=cache.lookup(canonical))products[name]={std::move(*hit),true,true};
            else {
                auto value=p.run(f,deps,budget);value.cached=false;
                cache.put(canonical,value.payload,value.complete);products[name]=std::move(value);
            }
            active.erase(name);
        };
        for(const auto& n:requested)visit(n);return products;
    }
};
}
