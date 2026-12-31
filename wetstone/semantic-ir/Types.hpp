#pragma once
#include "SemanticIR.hpp"
#include <limits>
#include <string_view>

namespace wetstone::semantic {
// Constructors for the strict semantic profile. Existing Type aggregates and
// WIR2 metadata remain source/wire compatible.
inline Type integer_type(unsigned bits,bool is_signed=false) {
    if(!bits)throw std::invalid_argument("zero integer width");
    return {Kind::Integer,bits,is_signed,0,0,{}};
}
inline Type boolean_type(){return integer_type(1);}
inline Type floating_type(unsigned bits) {
    if(!bits)throw std::invalid_argument("zero floating width");
    return {Kind::Floating,bits,false,0,0,{}};
}
inline Type void_type(){return {};}
inline Type pointer_type(unsigned bits,unsigned address_space=0,std::optional<Type> pointee={}) {
    if(!bits)throw std::invalid_argument("zero pointer width");
    Type t{Kind::Pointer,bits,false,address_space,0,{}};
    if(pointee)t.members.push_back(std::move(*pointee));
    return t;
}
inline Type array_type(Type element,std::size_t count) {
    if(!count)throw std::invalid_argument("zero array count");
    return {Kind::Array,0,false,0,count,{std::move(element)}};
}
inline Type vector_type(Type element,std::size_t count) {
    if(!count)throw std::invalid_argument("zero vector count");
    return {Kind::Vector,0,false,0,count,{std::move(element)}};
}
inline Type structure_type(std::vector<Type> fields){return {Kind::Structure,0,false,0,0,std::move(fields)};}
inline Type union_type(std::vector<Type> fields){return {Kind::Union,0,false,0,0,std::move(fields)};}
inline const Type* pointee(const Type& t){
    return t.kind==Kind::Pointer&&t.members.size()==1&&t.members.front().kind!=Kind::Void?&t.members.front():nullptr;
}
inline bool is_boolean(const Type& t){return t==boolean_type();}
inline bool is_scalar(const Type& t){return t.kind==Kind::Integer||t.kind==Kind::Floating||t.kind==Kind::Pointer;}

// The old Type::validate is intentionally permissive for adapter metadata.
// This validation is a stronger opt-in contract, including recursion limits.
inline void verify_type(const Type& t,std::size_t& budget,unsigned depth=0) {
    if(depth>128||!budget)throw std::length_error("semantic type complexity limit");
    --budget;
    auto require=[](bool ok){if(!ok)throw std::invalid_argument("invalid strict semantic type");};
    switch(t.kind){
    case Kind::Integer:
        require(t.bits&&!t.address_space&&!t.count&&t.members.empty());break;
    case Kind::Floating:
        require(t.bits&&!t.signed_integer&&!t.address_space&&!t.count&&t.members.empty());break;
    case Kind::Pointer:
        require(t.bits&&!t.signed_integer&&!t.count&&t.members.size()<=1);break;
    case Kind::Array:case Kind::Vector:
        require(!t.bits&&!t.signed_integer&&!t.address_space&&t.count&&t.members.size()==1&&
                t.members[0].kind!=Kind::Void);
        if(t.kind==Kind::Vector)require(is_scalar(t.members[0]));
        break;
    case Kind::Structure:case Kind::Union:
        require(!t.bits&&!t.signed_integer&&!t.address_space&&!t.count);
        for(const auto& child:t.members)require(child.kind!=Kind::Void);
        break;
    case Kind::Void:
        require(!t.bits&&!t.signed_integer&&!t.address_space&&!t.count&&t.members.empty());break;
    default:throw std::invalid_argument("unknown semantic type kind");
    }
    for(const auto& child:t.members)verify_type(child,budget,depth+1);
}
inline void verify_type(const Type& t){std::size_t budget=100000;verify_type(t,budget);}

// WIR1/WIR2 immediate literals carry signed int64 values, not arbitrary
// bit patterns. A wider literal may be materialized by typed operations.
inline bool immediate_fits(std::int64_t n,const Type& t) {
    if(t.kind!=Kind::Integer||!t.bits)return false;
    if(!t.signed_integer)return n>=0&&(t.bits>=63||std::uint64_t(n)<(std::uint64_t{1}<<t.bits));
    if(t.bits>=64)return true;
    const auto bound=std::int64_t{1}<<(t.bits-1);
    return n>=-bound&&n<bound;
}
inline std::string type_name(const Type& t){
    switch(t.kind){
    case Kind::Integer:return std::string(t.signed_integer?"i":"u")+std::to_string(t.bits);
    case Kind::Floating:return "f"+std::to_string(t.bits);
    case Kind::Pointer:return "ptr"+std::to_string(t.bits)+"@"+std::to_string(t.address_space)+(pointee(t)?"<"+type_name(*pointee(t))+">":"");
    case Kind::Array:case Kind::Vector:return std::string(t.kind==Kind::Array?"array[":"vector[")+std::to_string(t.count)+"]"+(t.members.empty()?"?":"<"+type_name(t.members.front())+">");
    case Kind::Structure:case Kind::Union:{
        std::string out=t.kind==Kind::Structure?"struct{":"union{";
        for(std::size_t i=0;i<t.members.size();++i){if(i)out+=",";out+=type_name(t.members[i]);}
        return out+"}";
    }
    case Kind::Void:return "void";
    }return "?";
}
}
