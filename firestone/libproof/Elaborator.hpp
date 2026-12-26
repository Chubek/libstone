#pragma once
#include "Unification.hpp"
#include "Binder.hpp"
#include <atomic>
namespace Firestone::proof {
// Frontends supply source positions and notation independently. This helper
// resolves lexically scoped names and performs checked typed constructions.
class Elaborator {
    Theory theory_;
    std::vector<std::pair<std::string,Term>> locals_;
    Metavariables metas_;
    static std::size_t next_serial(){
        static std::atomic<std::size_t> serial{0};
        auto current=serial.load(std::memory_order_relaxed);
        do {
            bounded(current<std::numeric_limits<std::size_t>::max(),"elaborator local name limit");
        } while(!serial.compare_exchange_weak(current,current+1,std::memory_order_relaxed));
        return current;
    }
public:
    explicit Elaborator(Theory theory):theory_(std::move(theory)){}
    Term push(std::string name,Type type){
        check_name(name);
        auto serial=next_serial();
        auto v=Term::local("$local"+std::to_string(serial),std::move(type),serial+1);
        locals_.emplace_back(std::move(name),v);return v;
    }
    // Retained for source compatibility; external free terms cannot collide.
    Term push(std::string name,Type type,const std::vector<Term>& avoid){
        (void)avoid;
        return push(std::move(name),std::move(type));
    }
    Term lookup(const std::string& name)const{
        for(auto i=locals_.rbegin();i!=locals_.rend();++i)if(i->first==name)return i->second;
        auto found=theory_.constants().find(name);
        require(found!=theory_.constants().end(),"unresolved name");return Term::constant(found->first,found->second);
    }
    Term pop_bind(Op op,Term body,Budget& budget){
        require(!locals_.empty(),"no lexical scope");
        auto result=abstract(op,locals_.back().second,body,budget);locals_.pop_back();return result;
    }
    Metavariables& metas()noexcept{return metas_;}
    const Theory& theory()const noexcept{return theory_;}
    Term finish(const Term& term,Limits limits={})const{
        Budget b(limits);auto result=metas_.finalize(term,b);theory_.validate(result,b);return result;
    }
};
}
