#pragma once
#include "PersistentCache.hpp"
#include "Analysis.hpp"
namespace wetstone::sdk {
// Persistent products are explicitly serialized by their producer. Each
// dependency's graph descriptor, version and product are recorded exactly
// once in a key, so transitive changes invalidate downstream work without
// recursively duplicating the keys of shared dependencies.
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
        std::map<std::string,std::set<std::string>> ancestors;std::set<std::string> active;
        std::function<void(const std::string&)> visit=[&](const std::string& name){
            if(products.contains(name))return;
            if(!active.insert(name).second)throw std::invalid_argument("incremental dependency cycle");
            const auto& p=passes_.at(name);bool ready=true;
            CacheKey key{p.name,p.version,settings,{"wetstone.incremental-dag/v2"},budget};
            std::map<std::string,Product> deps;
            for(const auto& d:p.dependencies){
                visit(d);const auto& value=products.at(d);ready&=value.complete;
                deps.emplace(d,value);
                ancestors[name].insert(d);
                ancestors[name].insert(ancestors[d].begin(),ancestors[d].end());
            }
            // The input function, settings and budget are already encoded
            // once by CacheKey. Distinct ancestor names are sorted for stable
            // persistence. Preserve each declared edge list as well as payload.
            key.dependencies.push_back(std::to_string(p.dependencies.size()));
            for(const auto& d:p.dependencies)key.dependencies.push_back(d);
            for(const auto& d:ancestors[name]){
                const auto& dep=passes_.at(d);
                key.dependencies.push_back(dep.name);
                key.dependencies.push_back(dep.version);
                key.dependencies.push_back(std::to_string(dep.dependencies.size()));
                for(const auto& child:dep.dependencies)key.dependencies.push_back(child);
                key.dependencies.push_back(products.at(d).payload);
            }
            auto canonical=key.canonical(f);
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
