#pragma once
#include "Henpeck.hpp"
#include "../symbolic-exec/Solver.hpp"
namespace wetstone::proof::henpeck {
// A solver adapter with checked UNSAT and replayed concrete SAT. The finite
// candidate search is only a witness generator, not a decision procedure.
class Solver final:public symbolic::Solver {
    lp::Limits limits_;
    std::size_t candidates_;
    std::optional<Artifact> last_certificate_;
    std::map<std::string,std::int64_t> last_model_;
public:
    explicit Solver(lp::Limits limits={},std::size_t candidates=4096):limits_(limits),candidates_(candidates){}
    const auto& last_certificate()const{return last_certificate_;}
    const auto& last_model()const{return last_model_;}
    symbolic::CheckReport check(const symbolic::PathCondition& path)override{
        using symbolic::CheckResult;using symbolic::Kind;
        last_certificate_.reset();last_model_.clear();
        // Reject operations whose mathematical semantics differ from the
        // typed evaluator before issuing a certificate or witness.
        std::map<std::string,symbolic::Sort> types;
        std::set<std::int64_t> literals{-1,0,1};std::size_t steps=limits_.steps;
        std::function<bool(const symbolic::Expr&,std::size_t)> gather=[&](const auto& e,std::size_t depth){
            if(!steps||depth>limits_.depth)return false;--steps;
            if(e.kind==Kind::Div||e.kind==Kind::Mod)return false;
            if(e.kind==Kind::Variable){auto [it,inserted]=types.emplace(e.symbol,e.sort);if(!inserted&&it->second!=e.sort)return false;}
            if(e.kind==Kind::Integer){literals.insert(e.literal);if(e.literal<INT64_MAX)literals.insert(e.literal+1);if(e.literal>INT64_MIN)literals.insert(e.literal-1);}
            return (!e.lhs||gather(*e.lhs,depth+1))&&(!e.rhs||gather(*e.rhs,depth+1));
        };
        for(const auto& e:path)if(e.sort!=symbolic::Sort::Boolean||!gather(e,0))return {};
        // Validate the expression trees against the independent typed
        // translation before evaluating user-constructed Expr objects.
        Obligation claim{path,symbolic::Expr::boolean(false)};
        try{(void)Translator(limits_).judgment(claim);}catch(const lp::Error&){return {};}catch(const std::invalid_argument&){return {};}
        std::map<std::string,std::int64_t> env;
        std::size_t budget=candidates_;
        std::function<bool(decltype(types)::const_iterator)> search=[&](auto it){
            if(!budget)return false;--budget;
            if(it==types.end()){
                for(const auto& e:path){auto v=symbolic::evaluate(e,env);if(!v||!*v)return false;}
                last_model_=env;return true;
            }
            if(it->second==symbolic::Sort::Boolean){
                for(auto v:{0,1}){env[it->first]=v;if(search(std::next(it)))return true;}
            }else for(auto v:literals){if(!budget)break;env[it->first]=v;if(search(std::next(it)))return true;}
            return false;
        };
        if(types.size()<=limits_.depth&&search(types.begin())){
            symbolic::CheckReport result;result.status=CheckResult::Sat;
            for(const auto& [name,type]:types)if(type==symbolic::Sort::Boolean)result.booleans[name]=last_model_.at(name)!=0;
            return result;
        }
        last_certificate_=certify(claim,limits_);
        if(last_certificate_&&replay(claim,*last_certificate_,limits_))return {CheckResult::Unsat,{}};
        return {};
    }
};
}
