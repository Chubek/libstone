#pragma once
#include "Constraint.hpp"
#include <variant>
#include <optional>
#include <cstddef>
#include <algorithm>
#include <set>
namespace wetstone::symbolic::memory {
using ObjectId=std::size_t;
struct Pointer {ObjectId object=0;Expr offset=Expr::integer(0);};
using Value=std::variant<Expr,Pointer>;
enum class Fault { None, Null, Dangling, Bounds, Uninitialized, InvalidFree, InvalidAllocation };
struct Write {Expr index;Value value;};
// Extent is a mathematical integer term, constrained positive at allocation.
// The chronological write log is sparse, even for an unbounded symbolic extent.
struct Object {
    bool live=true;
    Expr extent=Expr::integer(0);
    std::vector<Write> writes;
    bool releasable=true;
};
inline bool same_expression(const Expr& a,const Expr& b){
    return a.kind==b.kind&&a.sort==b.sort&&a.literal==b.literal&&a.symbol==b.symbol&&
        bool(a.lhs)==bool(b.lhs)&&bool(a.rhs)==bool(b.rhs)&&
        (!a.lhs||same_expression(*a.lhs,*b.lhs))&&(!a.rhs||same_expression(*a.rhs,*b.rhs));
}
inline Expr index_comparison(Kind k,const Expr& a,const Expr& b){
    if(same_expression(a,b))return Expr::boolean(k==Kind::Eq||k==Kind::Le||k==Kind::Ge);
    return Expr::binary(k,a,b);
}
inline Expr index_literal(std::size_t i){
    if(i>static_cast<std::uint64_t>(INT64_MAX))throw std::invalid_argument("oversized heap index");
    return Expr::integer(static_cast<std::int64_t>(i));
}
inline Expr equal_offset(const Expr& a,std::size_t i){return index_comparison(Kind::Eq,a,index_literal(i));}
class Heap {
    std::map<ObjectId,Object> objects_;
    ObjectId next_=1;
public:
    const auto& objects()const{return objects_;}
    ObjectId next_id()const{return next_;}
    // Caller establishes extent > 0 in its path condition.
    Pointer allocate_symbolic(Expr extent,bool releasable=true){
        if(extent.sort!=Sort::Integer||next_==std::numeric_limits<ObjectId>::max())
            throw std::invalid_argument("unsupported allocation");
        if(auto n=evaluate(extent);n&&*n<=0)throw std::invalid_argument("nonpositive allocation");
        auto id=next_++;objects_[id]={true,std::move(extent),{},releasable};
        return {id,Expr::integer(0)};
    }
    Pointer allocate(std::size_t cells,std::size_t limit=static_cast<std::size_t>(INT64_MAX)){
        if(!cells||cells>limit)throw std::invalid_argument("unsupported allocation size");
        return allocate_symbolic(index_literal(cells));
    }
    Pointer allocate_global(std::size_t cells){return allocate_symbolic(index_literal(cells),false);}
    const Object* lookup(ObjectId id)const{auto it=objects_.find(id);return it==objects_.end()?nullptr:&it->second;}
    void mark_global(ObjectId id){objects_.at(id).releasable=false;}
    // Concrete convenience API. A possibly aliasing symbolic write cannot be
    // resolved without a path condition; use read_cases for such objects.
    std::optional<Value> get(ObjectId id,std::size_t index)const{
        const auto& o=objects_.at(id);auto n=evaluate(o.extent);
        if(!o.live||!n||*n<=0||index>=static_cast<std::uint64_t>(*n))
            throw std::out_of_range("unresolved or invalid concrete heap access");
        for(auto it=o.writes.rbegin();it!=o.writes.rend();++it){
            auto v=evaluate(index_comparison(Kind::Eq,it->index,index_literal(index)));
            if(!v)throw std::invalid_argument("possibly aliasing symbolic write");
            if(*v)return it->value;
        }
        return {};
    }
    // Guarded store: caller has checked that index lies in [0, extent).
    void store(ObjectId id,Expr index,Value value){
        auto& o=objects_.at(id);
        if(!o.live||index.sort!=Sort::Integer)throw std::invalid_argument("invalid store");
        auto at=evaluate(index),n=evaluate(o.extent);
        if((at&&*at<0)||(at&&n&&*at>=*n))throw std::out_of_range("heap store out of bounds");
        // Identical offsets always alias; removing an overwritten entry
        // preserves the most-recent matching write semantics.
        std::erase_if(o.writes,[&](const Write& w){return same_expression(w.index,index);});
        o.writes.push_back({std::move(index),std::move(value)});
    }
    void set(ObjectId id,std::size_t index,Value value){store(id,index_literal(index),std::move(value));}
    void release(ObjectId id){auto& o=objects_.at(id);if(!o.live||!o.releasable)throw std::invalid_argument("invalid release");o.live=false;}
};
struct Location {PathCondition guard;Fault fault;std::size_t index=0;};
// Three disjoint cases independent of object size. On the success branch the
// caller retains the original symbolic index, not a concretized offset.
inline std::vector<Location> access(const Heap& h,const Pointer& p){
    if(p.offset.sort!=Sort::Integer)throw std::invalid_argument("noninteger pointer offset");
    if(!p.object)return {{{},Fault::Null,0}};
    auto obj=h.lookup(p.object);
    if(!obj||!obj->live)return {{{},Fault::Dangling,0}};
    const auto& n=obj->extent;
    auto lo=Expr::binary(Kind::Ge,p.offset,Expr::integer(0));
    auto hi=index_comparison(Kind::Lt,p.offset,n);
    return {{{lo,hi},Fault::None,0},
            {{Expr::binary(Kind::Lt,p.offset,Expr::integer(0))},Fault::Bounds,0},
            {{lo,index_comparison(Kind::Ge,p.offset,n)},Fault::Bounds,0}};
}
// Backwards-compatible explicit enumeration for clients needing concrete
// locations. Symbolic/large extents should use access and read_cases instead.
inline std::vector<Location> locations(const Heap& h,const Pointer& p,std::size_t limit=4096){
    auto branches=access(h,p);
    if(branches.size()==1)return branches;
    auto n=evaluate(h.lookup(p.object)->extent);
    if(auto at=evaluate(p.offset);at&&n){
        return {{{},(*at<0||*at>=*n)?Fault::Bounds:Fault::None,
            *at>=0&&*at<*n?static_cast<std::size_t>(*at):0}};
    }
    if(!n||*n<0||static_cast<std::uint64_t>(*n)>limit)
        throw std::invalid_argument("explicit location enumeration requires bounded extent");
    std::vector<Location> out;
    for(std::size_t j=0;j<static_cast<std::uint64_t>(*n);++j)out.push_back({{equal_offset(p.offset,j)},Fault::None,j});
    out.push_back(std::move(branches[1]));out.push_back(std::move(branches[2]));return out;
}
struct ReadCase {PathCondition guard;std::optional<Value> value;};
// Last-write-wins: branch on each potential alias, guarded by non-alias with
// every newer write. The final case denotes uninitialized memory. No array
// theory or finite enumeration of the index/extent is required.
inline std::vector<ReadCase> read_cases(const Heap& h,const Pointer& p){
    auto obj=h.lookup(p.object);
    if(!obj||!obj->live)throw std::invalid_argument("invalid object read");
    PathCondition residual;std::vector<ReadCase> out;
    // If every concrete cell has been written, the in-bounds load cannot
    // be uninitialized, even if a solver cannot prove a disjunction of
    // all written indices. This is a finite coverage check, not a heuristic.
    std::set<std::int64_t> initialized;
    auto extent=evaluate(obj->extent);
    if(extent)for(const auto& w:obj->writes)
        if(auto i=evaluate(w.index);i&&*i>=0&&*i<*extent)initialized.insert(*i);
    const bool covered=extent&&*extent>0&&initialized.size()==static_cast<std::uint64_t>(*extent);
    for(auto it=obj->writes.rbegin();it!=obj->writes.rend();++it){
        auto match=index_comparison(Kind::Eq,p.offset,it->index);
        auto definite=evaluate(match);
        if(definite&&!*definite)continue;
        if(definite&&*definite){out.push_back({std::move(residual),it->value});return out;}
        auto guard=residual;guard.push_back(std::move(match));
        out.push_back({std::move(guard),it->value});
        residual.push_back(index_comparison(Kind::Ne,p.offset,it->index));
    }
    if(!covered)out.push_back({std::move(residual),{}});
    return out;
}
inline std::vector<Location> releases(const Heap& h,const Pointer& p){
    if(p.offset.sort!=Sort::Integer)throw std::invalid_argument("noninteger pointer offset");
    if(p.object){
        auto obj=h.lookup(p.object);
        if(!obj||!obj->live)return {{{},Fault::Dangling,0}};
        if(!obj->releasable)return {{{},Fault::InvalidFree,0}};
    }
    if(auto v=evaluate(p.offset))return {{{},*v==0?Fault::None:Fault::InvalidFree,0}};
    return {{{equal_offset(p.offset,0)},Fault::None,0},
        {{Expr::binary(Kind::Lt,p.offset,Expr::integer(0))},Fault::InvalidFree,0},
        {{Expr::binary(Kind::Gt,p.offset,Expr::integer(0))},Fault::InvalidFree,0}};
}
}
