#pragma once
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
namespace wetstone::query {
using Tuple=std::vector<std::string>;
struct Atom {std::string predicate;Tuple terms;}; // ?name denotes a variable
struct Rule {Atom head;std::vector<Atom> body;};
using Relation=std::set<Tuple>;
using Database=std::map<std::string,Relation>;
using Bindings=std::map<std::string,std::string>;
inline bool variable(const std::string& s){return !s.empty()&&s[0]=='?';}
struct Result {Database facts;bool complete;};
inline Result evaluate(Database db,const std::vector<Rule>& rules,std::size_t budget=100000){
    std::map<std::string,std::size_t> arities;
    auto arity=[&](const std::string& p,std::size_t n){auto [it,new_]=arities.emplace(p,n);if(!new_&&it->second!=n)throw std::invalid_argument("predicate arity mismatch");};
    for(const auto& [p,rows]:db)for(const auto& row:rows)arity(p,row.size());
    for(const auto& r:rules){
        std::set<std::string> bound;
        for(const auto& a:r.body){arity(a.predicate,a.terms.size());for(const auto& t:a.terms)if(variable(t))bound.insert(t);}
        arity(r.head.predicate,r.head.terms.size());
        for(const auto& t:r.head.terms)if(variable(t)&&!bound.contains(t))throw std::invalid_argument("unsafe rule");
    }
    bool changed=true;
    while(changed){
        changed=false;
        for(const auto& r:rules){
            std::vector<Bindings> envs(1);
            for(const auto& a:r.body){
                std::vector<Bindings> next;
                for(const auto& e:envs)for(const auto& row:db[a.predicate]){
                    if(!budget)return {std::move(db),false};
                    --budget;auto b=e;bool match=true;
                    for(std::size_t i=0;i<row.size();++i){
                        const auto& t=a.terms[i];
                        if(variable(t)){auto [it,inserted]=b.emplace(t,row[i]);if(it->second!=row[i])match=false;}
                        else if(t!=row[i])match=false;
                    }
                    if(match)next.push_back(std::move(b));
                }
                envs=std::move(next);
            }
            for(const auto& e:envs){
                if(!budget)return {std::move(db),false};
                --budget;Tuple row;for(const auto& t:r.head.terms)row.push_back(variable(t)?e.at(t):t);
                changed|=db[r.head.predicate].insert(std::move(row)).second;
            }
        }
    }
    return {std::move(db),true};
}
}
