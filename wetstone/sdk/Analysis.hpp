#pragma once
#include "../semantic-ir/SemanticIR.hpp"
#include <any>
#include <functional>
#include <typeindex>
namespace wetstone::sdk {
enum class Status { Verified, Refuted, Unknown };
struct Evidence {
    Status status=Status::Unknown;
    std::vector<std::string> assumptions;
    std::string explanation;
    bool complete=false;
};
struct Facts {
    std::map<std::string,std::any> values;
    template<class T> void put(std::string key,T value){values.insert_or_assign(std::move(key),std::any(std::move(value)));}
    template<class T> const T& get(const std::string& key)const{return std::any_cast<const T&>(values.at(key));}
};
struct Context { const semantic::Function& function; Facts facts; std::size_t remaining;
    bool spend(std::size_t n=1){if(n>remaining)return false;remaining-=n;return true;} };
struct Pass {
    std::string name; std::vector<std::string> dependencies;
    std::function<Evidence(Context&)> run;
};
struct Report { Facts facts; std::map<std::string,Evidence> results; };
class Registry {
    std::map<std::string,Pass> passes;
public:
    void add(Pass p){if(p.name.empty()||!p.run||passes.contains(p.name))throw std::invalid_argument("invalid or duplicate analysis");auto name=p.name;passes.emplace(std::move(name),std::move(p));}
    Report analyze(const semantic::Function& f,const std::vector<std::string>& requested,std::size_t budget=10000)const{
        f.validate();Context c{f,{},budget};Report report;std::set<std::string> active;
        std::function<void(const std::string&)> visit=[&](const std::string& n){
            if(report.results.contains(n))return;
            if(!active.insert(n).second)throw std::logic_error("cyclic analysis dependency");
            const auto& p=passes.at(n);for(const auto& d:p.dependencies)visit(d);
            if(!c.spend())report.results[n]={Status::Unknown,{},"budget exhausted",false};
            else {
                auto allocation=c.remaining / std::max<std::size_t>(1,passes.size()-report.results.size());
                auto reserve=c.remaining-allocation;c.remaining=allocation;
                report.results[n]=p.run(c);c.remaining+=reserve;
            }
            active.erase(n);
        };
        for(const auto& n:requested)visit(n);
        report.facts=std::move(c.facts);return report;
    }
};
}
