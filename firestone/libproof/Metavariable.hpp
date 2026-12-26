#pragma once
#include "Substitution.hpp"
#include "Theory.hpp"
namespace Firestone::proof {
// Metavariables are designated free terms in the elaborator only. They are
// never accepted as holes: a candidate may be exported only after resolution.
class Metavariables {
    std::set<Term> declarations_;
    Substitution bindings_;
public:
    Term declare(std::string name,Type type){
        auto t=Term::free(std::move(name),std::move(type));
        require(declarations_.insert(t).second,"duplicate metavariable");return t;
    }
    bool declared(const Term& t)const{return declarations_.count(t)!=0;}
    const auto& declarations()const noexcept{return declarations_;}
    const auto& bindings()const noexcept{return bindings_;}
    Term resolve(const Term& t,Budget& b)const{
        auto current=t;
        for(std::size_t i=0;i<=bindings_.size();++i){
            auto next=substitute(current,bindings_,b);
            if(next==current)return next;
            current=std::move(next);
        }
        throw Error("cyclic metavariable bindings");
    }
    void bind(const Theory& theory,const Term& meta,Term value,Budget& b){
        require(declared(meta)&&!bindings_.count(meta),"unknown or already solved metavariable");
        value=resolve(value,b);theory.validate(value,b);
        require(value.type()==meta.type(),"metavariable type mismatch");
        require(!occurs_free(value,meta,b),"metavariable occurs check");
        auto next=bindings_;next.emplace(meta,std::move(value));bindings_=std::move(next);
    }
    Term finalize(const Term& t,Budget& b)const{
        auto result=resolve(t,b);
        for(const auto& m:declarations_)require(!occurs_free(result,m,b),"unsolved metavariable");
        require(!result.contains_local(),"unbound elaborator local in finished term");
        return result;
    }
};
}
