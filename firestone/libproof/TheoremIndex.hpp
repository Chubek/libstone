#pragma once
#include "Kernel.hpp"
namespace Firestone::proof {
class TheoremIndex {
    struct Entry{Theorem theorem;Certificate certificate;std::set<std::string> attributes;};
    std::map<std::string,Entry> entries_;
    std::multimap<Term,std::string> statements_;
public:
    void insert(std::string name,const Theory& theory,Certificate cert,std::set<std::string> attributes={},const Policy& policy={},Limits limits={}){
        check_name(name);require(!entries_.count(name),"duplicate theorem name");
        auto checked=Kernel().check(theory,cert,policy,limits);require(bool(checked),"cannot index unchecked theorem");
        statements_.emplace(cert.claim.conclusion,name);
        entries_.emplace(std::move(name),Entry{*checked.theorem,std::move(cert),std::move(attributes)});
    }
    const Theorem& get(const std::string& name)const{return entries_.at(name).theorem;}
    const Certificate& proof(const std::string& name)const{return entries_.at(name).certificate;}
    std::vector<std::string> find(const Term& conclusion,const std::string& attribute={})const{
        std::vector<std::string> out;auto range=statements_.equal_range(conclusion);
        for(auto i=range.first;i!=range.second;++i)
            if(attribute.empty()||entries_.at(i->second).attributes.count(attribute))out.push_back(i->second);
        return out;
    }
};
}
