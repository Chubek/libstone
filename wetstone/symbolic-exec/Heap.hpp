#pragma once
#include "Constraint.hpp"
#include <variant>
#include <optional>
#include <cstddef>
namespace wetstone::symbolic::memory {
using ObjectId=std::size_t;
struct Pointer {ObjectId object=0;Expr offset=Expr::integer(0);};
using Value=std::variant<Expr,Pointer>;
enum class Fault { None, Null, Dangling, Bounds, Uninitialized, InvalidFree };
struct Object {bool live=true;std::vector<std::optional<Value>> cells;};
class Heap {
    std::map<ObjectId,Object> objects_;
    ObjectId next_=1;
public:
    const auto& objects()const{return objects_;}
    Pointer allocate(std::size_t cells,std::size_t limit=4096){
        if(!cells||cells>limit||next_==std::numeric_limits<ObjectId>::max())throw std::invalid_argument("unsupported allocation size");
        auto id=next_++;objects_[id]={true,std::vector<std::optional<Value>>(cells)};return {id,Expr::integer(0)};
    }
    const Object* lookup(ObjectId id)const{auto it=objects_.find(id);return it==objects_.end()?nullptr:&it->second;}
    std::optional<Value> get(ObjectId id,std::size_t index)const{return objects_.at(id).cells.at(index);}
    void set(ObjectId id,std::size_t index,Value value){
        auto& obj=objects_.at(id);if(!obj.live)throw std::invalid_argument("store to dead object");obj.cells.at(index)=std::move(value);
    }
    void release(ObjectId id){auto& obj=objects_.at(id);if(!obj.live)throw std::invalid_argument("double release");obj.live=false;}
};
inline Expr equal_offset(const Expr& a,std::size_t i){
    if(i>static_cast<std::size_t>(INT64_MAX))throw std::invalid_argument("oversized heap object");
    return Expr::binary(Kind::Eq,a,Expr::integer(static_cast<std::int64_t>(i)));
}
struct Location {PathCondition guard;Fault fault;std::size_t index=0;};
// Symbolic offset splits into all in-bounds cases and two out-of-bounds
// cases. This is exhaustive over mathematical integer offsets.
inline std::vector<Location> locations(const Heap& h,const Pointer& p){
    if(p.offset.sort!=Sort::Integer)throw std::invalid_argument("noninteger pointer offset");
    if(!p.object)return {{{},Fault::Null,0}};
    auto obj=h.lookup(p.object);
    if(!obj||!obj->live)return {{{},Fault::Dangling,0}};
    auto size=obj->cells.size();std::vector<Location> out;
    if(auto v=evaluate(p.offset)){
        if(*v<0||static_cast<std::uint64_t>(*v)>=size)return {{{},Fault::Bounds,0}};
        return {{{},Fault::None,static_cast<std::size_t>(*v)}};
    }
    for(std::size_t j=0;j<size;++j)out.push_back({{equal_offset(p.offset,j)},Fault::None,j});
    auto lower=Expr::binary(Kind::Lt,p.offset,Expr::integer(0));
    auto upper=Expr::binary(Kind::Ge,p.offset,Expr::integer(static_cast<std::int64_t>(size)));
    out.push_back({{std::move(lower)},Fault::Bounds,0});out.push_back({{std::move(upper)},Fault::Bounds,0});return out;
}
inline std::vector<Location> releases(const Heap& h,const Pointer& p){
    if(p.offset.sort!=Sort::Integer)throw std::invalid_argument("noninteger pointer offset");
    // Null free is valid only for the null pointer (offset zero).
    if(p.object&&(!h.lookup(p.object)||!h.lookup(p.object)->live))return {{{},Fault::Dangling,0}};
    if(auto v=evaluate(p.offset))return {{{},*v==0?Fault::None:Fault::InvalidFree,0}};
    auto zero=equal_offset(p.offset,0);
    return {{{zero},Fault::None,0},
        {{Expr::binary(Kind::Lt,p.offset,Expr::integer(0))},Fault::InvalidFree,0},
        {{Expr::binary(Kind::Gt,p.offset,Expr::integer(0))},Fault::InvalidFree,0}};
}
}
