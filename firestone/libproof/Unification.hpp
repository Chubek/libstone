#pragma once
#include "Metavariable.hpp"
namespace Firestone::proof {
inline bool unify(const Theory& theory,Metavariables& metas,Term left,Term right,Budget& budget){
    // Transactional, typed, first-order structural unification over explicitly
    // declared metavariables (no higher-order pattern guessing).
    auto trial=metas;
    std::vector<std::pair<Term,Term>> todo{{std::move(left),std::move(right)}};
    try{
        while(!todo.empty()){
            budget.tick();auto pair=std::move(todo.back());todo.pop_back();
            auto a=trial.resolve(pair.first,budget),b=trial.resolve(pair.second,budget);
            if(a==b)continue;
            if(a.type()!=b.type())return false;
            if(trial.declared(a)){trial.bind(theory,a,b,budget);continue;}
            if(trial.declared(b)){trial.bind(theory,b,a,budget);continue;}
            if(a.op()!=b.op()||a.args().empty()||a.args().size()!=b.args().size())return false;
            if(is_binder(a.op())&&a.binder_type()!=b.binder_type())return false;
            for(std::size_t i=0;i<a.args().size();++i)todo.emplace_back(a.args()[i],b.args()[i]);
        }
    }catch(const Error& e){if(e.status()==Status::ResourceLimit)throw;return false;}
    metas=std::move(trial);return true;
}
}
