#pragma once
#include "Types.hpp"
#include <bit>
namespace wetstone::semantic {
enum class Endian { Little, Big };
struct PointerLayout {
    unsigned bits=64;
    std::uint64_t alignment=8;
    friend bool operator==(const PointerLayout&,const PointerLayout&)=default;
};
struct ObjectLayout {
    std::uint64_t size=0;       // allocated bytes, including tail padding
    std::uint64_t alignment=1;
    std::uint64_t store_size=0; // bytes used by value before tail padding
    std::uint64_t stride=0;     // element stride for arrays/vectors
    std::vector<std::uint64_t> field_offsets;
    friend bool operator==(const ObjectLayout&,const ObjectLayout&)=default;
};
inline std::uint64_t checked_add(std::uint64_t a,std::uint64_t b){
    if(b>UINT64_MAX-a)throw std::overflow_error("semantic layout size overflow");
    return a+b;
}
inline std::uint64_t checked_mul(std::uint64_t a,std::uint64_t b){
    if(a&&b>UINT64_MAX/a)throw std::overflow_error("semantic layout size overflow");
    return a*b;
}
inline std::uint64_t align_up(std::uint64_t size,std::uint64_t align){
    if(!std::has_single_bit(align))throw std::invalid_argument("alignment is not power of two");
    const auto rem=size&(align-1);return rem?checked_add(size,align-rem):size;
}
struct DataLayout {
    Endian endian=Endian::Little;
    std::map<unsigned,PointerLayout> pointers{{0,{64,8}}};
    std::map<unsigned,std::uint64_t> integer_alignments,floating_alignments;
    std::uint64_t max_scalar_alignment=8,max_vector_alignment=16;
    friend bool operator==(const DataLayout&,const DataLayout&)=default;
    static DataLayout ilp32(Endian e=Endian::Little){DataLayout d;d.endian=e;d.pointers[0]={32,4};d.max_scalar_alignment=4;return d;}
    static DataLayout lp64(Endian e=Endian::Little){DataLayout d;d.endian=e;return d;}
    void validate()const{
        if(endian!=Endian::Little&&endian!=Endian::Big)throw std::invalid_argument("invalid endianness");
        if(!std::has_single_bit(max_scalar_alignment)||!std::has_single_bit(max_vector_alignment)||!pointers.contains(0))
            throw std::invalid_argument("invalid target layout");
        for(const auto& [space,p]:pointers)
            if(!p.bits||p.bits%8||!std::has_single_bit(p.alignment))throw std::invalid_argument("invalid pointer layout");
        for(const auto* table:{&integer_alignments,&floating_alignments})
            for(const auto& [bits,align]:*table)if(!bits||!std::has_single_bit(align))throw std::invalid_argument("invalid scalar alignment");
    }
    const PointerLayout& pointer(unsigned space)const{
        auto i=pointers.find(space);if(i==pointers.end())throw std::invalid_argument("unknown address space");return i->second;
    }
private:
    static std::uint64_t natural(std::uint64_t bytes,std::uint64_t cap){
        // bit_ceil may overflow for very large aggregates. Clamp first.
        return bytes>=cap?cap:std::bit_ceil(std::max(std::uint64_t{1},bytes));
    }
    ObjectLayout calculate(const Type& t) const {
        ObjectLayout r;
        switch(t.kind){
        case Kind::Void:throw std::invalid_argument("void has no object layout");
        case Kind::Integer:case Kind::Floating:{
            r.store_size=(std::uint64_t(t.bits)+7)/8;
            const auto& table=t.kind==Kind::Integer?integer_alignments:floating_alignments;
            auto i=table.find(t.bits);r.alignment=i==table.end()?natural(r.store_size,max_scalar_alignment):i->second;
            r.size=align_up(r.store_size,r.alignment);break;
        }
        case Kind::Pointer:{
            const auto& p=pointer(t.address_space);
            if(t.bits!=p.bits)throw std::invalid_argument("pointer width disagrees with address space layout");
            r.store_size=p.bits/8;r.alignment=p.alignment;r.size=align_up(r.store_size,r.alignment);break;
        }
        case Kind::Array:case Kind::Vector:{
            auto element=calculate(t.members[0]);r.stride=element.size;
            r.store_size=checked_mul(r.stride,t.count);r.alignment=element.alignment;
            if(t.kind==Kind::Vector)r.alignment=std::max(r.alignment,natural(r.store_size,max_vector_alignment));
            r.size=align_up(r.store_size,r.alignment);break;
        }
        case Kind::Structure:
            for(const auto& field:t.members){
                auto f=calculate(field);auto offset=align_up(r.store_size,f.alignment);
                r.field_offsets.push_back(offset);r.store_size=checked_add(offset,f.size);r.alignment=std::max(r.alignment,f.alignment);
            }
            r.size=align_up(r.store_size,r.alignment);break;
        case Kind::Union:
            for(const auto& field:t.members){
                auto f=calculate(field);r.field_offsets.push_back(0);
                r.store_size=std::max(r.store_size,f.size);r.alignment=std::max(r.alignment,f.alignment);
            }
            r.size=align_up(r.store_size,r.alignment);break;
        }
        return r;
    }
public:
    void verify(const Type& t)const{
        validate();verify_type(t);
        std::vector<const Type*> todo{&t};
        while(!todo.empty()){
            auto p=todo.back();todo.pop_back();
            if(p->kind==Kind::Pointer&&p->bits!=pointer(p->address_space).bits)
                throw std::invalid_argument("pointer type disagrees with target layout");
            for(const auto& child:p->members)todo.push_back(&child);
        }
    }
    ObjectLayout layout(const Type& t)const{verify(t);return calculate(t);}
    std::uint64_t field_offset(const Type& t,std::size_t field)const{
        if(t.kind!=Kind::Structure&&t.kind!=Kind::Union)throw std::invalid_argument("not a record");
        return layout(t).field_offsets.at(field);
    }
};
}
