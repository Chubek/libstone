#pragma once
#include "Judgment.hpp"
namespace Firestone::proof {
inline std::string print(const Type& type){
    switch(type.kind()){
    case Sort::Bool:return "Bool";case Sort::Int:return "Int";case Sort::Nat:return "Nat";
    case Sort::BitVector:return "BV"+std::to_string(type.width());case Sort::Named:return type.name();
    case Sort::Arrow:return "("+print(type.children()[0])+" -> "+print(type.children()[1])+")";
    }
    throw Error("unknown sort");
}
inline const char* operator_text(Op op){
    switch(op){
    case Op::Apply:return "@";case Op::Imp:return "->";case Op::And:return "/\\";case Op::Or:return "\\/";
    case Op::Not:return "!";case Op::Equal:return "=";case Op::Add:return "+";case Op::Sub:return "-";case Op::Mul:return "*";
    case Op::Neg:return "-";case Op::Le:return "<=";case Op::Lt:return "<";case Op::Succ:return "succ";
    case Op::BvAnd:return "bvand";case Op::BvOr:return "bvor";case Op::BvXor:return "bvxor";case Op::BvNot:return "bvnot";
    case Op::BvShl:return "bvshl";case Op::BvLShr:return "bvlshr";case Op::BvUlt:return "bvult";case Op::BvUle:return "bvule";
    default:throw Error("no operator text");
    }
}
inline std::string print(const Term& t){
    switch(t.op()){
    case Op::Free:return "?"+t.symbol()+":"+print(t.type());case Op::Constant:return t.symbol()+":"+print(t.type());
    case Op::Bound:return "#"+std::to_string(t.index());
    case Op::True:return "true";case Op::False:return "false";case Op::Number:return t.symbol()+":"+print(t.type());
    case Op::Lambda:case Op::Forall:case Op::Exists:
        return std::string("(")+(t.op()==Op::Lambda?"lambda ":t.op()==Op::Forall?"forall ":"exists ")+print(t.binder_type())+". "+print(t.args()[0])+")";
    default:
        if(t.args().size()==1)return std::string("(")+operator_text(t.op())+" "+print(t.args()[0])+")";
        return "("+print(t.args()[0])+" "+operator_text(t.op())+" "+print(t.args()[1])+")";
    }
}
inline std::string print(const Judgment& j){
    std::string text;for(const auto& a:j.assumptions){if(!text.empty())text+=", ";text+=print(a);}return text+" |- "+print(j.conclusion);
}
inline const char* status_name(Status status){
    switch(status){
    case Status::Checked:return "CHECKED";case Status::AxiomDependent:return "AXIOM_DEPENDENT";
    case Status::Counterexample:return "COUNTEREXAMPLE";case Status::Unknown:return "UNKNOWN";case Status::Incomplete:return "INCOMPLETE";
    case Status::ResourceLimit:return "RESOURCE_LIMIT";case Status::Error:return "ERROR";
    }
    return "ERROR";
}
}
