#pragma once
#include <libproof/LibProof.hpp>
#include <smtlib2/bv_solver.hpp>
#include "HeadstoneScalarModels.hpp"

namespace henpeck::algorithms::synthesis::detail {
namespace p=Firestone::proof;

inline bool headstone_scalar(const p::Type& type){
    return type.kind()==p::Sort::Bool||type.kind()==p::Sort::BitVector;
}

// The input is already a validated, normalized candidate judgment. Assertions
// encode every assumption and the negated conclusion. Source variable names
// never enter the SMT term; the inverse map uses the original typed terms.
class HeadstoneTerms {
    p::Budget& budget_;
    std::size_t nodes_=0,bytes_=0;
    std::map<p::Term,std::string> names_;
    smtlib2::bv_solver::Environment declarations_;

    void account(std::size_t text=0){
        budget_.tick();
        const auto& limits=budget_.limits();
        p::bounded(nodes_<limits.nodes,"synthesis SMT term node limit");
        p::bounded(sizeof(smtlib2::SExpr)<=limits.bytes-bytes_,"synthesis SMT term byte limit");
        bytes_+=sizeof(smtlib2::SExpr);
        p::bounded(text<=limits.bytes-bytes_,"synthesis SMT term byte limit");
        bytes_+=text;
        ++nodes_;
    }
    smtlib2::SExpr atom(std::string text,smtlib2::TokenKind kind=smtlib2::TokenKind::atom){
        account(text.size());
        smtlib2::SExpr e;
        e.kind=kind;e.atom=std::move(text);
        return e;
    }
    smtlib2::SExpr application(std::string op){
        account();
        smtlib2::SExpr e;
        e.is_list=true;e.children.push_back(atom(std::move(op)));
        return e;
    }
    unsigned width(const p::Type& type)const{
        if(!headstone_scalar(type))throw p::Error("unsupported synthesis SMT sort",p::Status::Unknown);
        p::bounded(type.width()<=std::min<std::size_t>(4096,budget_.limits().bits),"synthesis SMT width limit");
        return static_cast<unsigned>(type.width());
    }
    smtlib2::SExpr encode(const p::Term& term,std::size_t depth){
        budget_.depth(depth);
        const auto w=width(term.type());
        const char* op;
        switch(term.op()){
        case p::Op::True:return atom("true");
        case p::Op::False:return atom("false");
        case p::Op::Free:{
            auto name=names_.find(term);
            if(name==names_.end())throw p::Error("undeclared synthesis SMT input",p::Status::Unknown);
            return atom(name->second);
        }
        case p::Op::Number:{
            auto e=application("_");
            e.children.push_back(atom("bv"+term.symbol()));
            e.children.push_back(atom(std::to_string(w),smtlib2::TokenKind::numeral));
            return e;
        }
        case p::Op::Not:op="not";break;
        case p::Op::And:op="and";break;
        case p::Op::Or:op="or";break;
        case p::Op::Imp:op="=>";break;
        case p::Op::Equal:op="=";break;
        case p::Op::Neg:op="bvneg";break;
        case p::Op::Add:op="bvadd";break;
        case p::Op::Sub:op="bvsub";break;
        case p::Op::Mul:op="bvmul";break;
        case p::Op::BvNot:op="bvnot";break;
        case p::Op::BvAnd:op="bvand";break;
        case p::Op::BvOr:op="bvor";break;
        case p::Op::BvXor:op="bvxor";break;
        case p::Op::BvShl:op="bvshl";break;
        case p::Op::BvLShr:op="bvlshr";break;
        case p::Op::BvUlt:op="bvult";break;
        case p::Op::BvUle:op="bvule";break;
        default:throw p::Error("unsupported synthesis SMT operator",p::Status::Unknown);
        }
        auto e=application(op);
        for(const auto& arg:term.args())e.children.push_back(encode(arg,depth+1));
        return e;
    }
public:
    HeadstoneTerms(const std::vector<p::Term>& inputs,p::Budget& budget):budget_(budget){
        for(const auto& input:inputs){
            const auto name="hp_input_"+std::to_string(names_.size());
            account(name.size());
            declarations_.emplace(name,width(input.type()));
            names_.emplace(input,name);
        }
    }
    std::vector<smtlib2::SExpr> assertions(const p::Judgment& goal){
        std::vector<smtlib2::SExpr> result;
        for(const auto& assumption:goal.assumptions)result.push_back(encode(assumption,1));
        auto negated=application("not");
        negated.children.push_back(encode(goal.conclusion,2));
        result.push_back(std::move(negated));
        return result;
    }
    const auto& declarations()const{return declarations_;}
    std::optional<p::Values> project(const smtlib2::bv_solver::WideModel& model){
        if(model.size()!=names_.size())return {};
        p::Values values;
        for(const auto& [term,name]:names_){
            auto value=model.find(name);
            if(value==model.end())return {};
            const auto bits=value->second.bit_length();
            if(bits>budget_.limits().bits)return {};
            budget_.tick(bits+1);
            values.emplace(term,p::Integer(value->second.to_string()));
        }
        return values;
    }
};

// This optional search has no authority over acceptance or exhaustion.
// Charge translation and backend work, withholding most of the remaining
// budget on every attempt for model replay and the existing search paths.
inline std::optional<p::Values> headstone_model(const p::Judgment& goal,
        const std::vector<p::Term>& inputs,p::Budget& budget){
    if(std::any_of(inputs.begin(),inputs.end(),[](const auto& input){return input.type().kind()==p::Sort::Int;}))
        return headstone_scalar_model(goal,inputs,budget);
    if(!std::all_of(inputs.begin(),inputs.end(),[](const auto& input){return headstone_scalar(input.type());}))
        return {};
    auto local=budget.limits();
    local.steps=std::min<std::size_t>((local.steps-budget.used())/8,50000);
    if(local.steps==0||local.bits==0)return {};
    p::Budget work(local);
    smtlib2::bv_solver::WorkStatistics stats;
    std::optional<p::Values> result;
    try{
        HeadstoneTerms terms(inputs,work);
        const auto assertions=terms.assertions(goal);
        const auto remaining=local.steps-work.used();
        const smtlib2::bv_solver::WideLimits wide{
            std::min<std::size_t>(local.bits,4096),std::min<std::size_t>(local.nodes,65536),remaining};
        auto sat=smtlib2::SatLimits{};
        sat.max_work=remaining;
        sat.max_depth=local.depth;
        sat.max_cnf_variables=std::min(sat.max_cnf_variables,local.nodes);
        sat.max_cnf_literals=std::min(sat.max_cnf_literals,local.bytes/sizeof(int));
        sat.max_bv_gates=std::min(sat.max_bv_gates,local.nodes);
        const auto found=smtlib2::bv_solver::check_arbitrary(terms.declarations(),assertions,wide,sat,&stats);
        work.tick(stats.work);
        stats.work=0;
        if(found.status==smtlib2::CheckResult::sat)result=terms.project(found.model);
    }catch(const p::Error& e){
        if(e.status()!=p::Status::Unknown&&e.status()!=p::Status::ResourceLimit)throw;
    }catch(const smtlib2::Error&){
        // A solver-side error or an unsupported encoding supplies no model.
    }catch(const std::bad_alloc&){
        // Allocation failure in this optional search cannot suppress fallback.
    }
    budget.tick(work.used()+stats.work);
    return result;
}
}
