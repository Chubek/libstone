#pragma once
#include "BitVector.hpp"
#include "Interval.hpp"
#include <vector>

namespace weighstone::ccint {
// A canonical finite union of inclusive unsigned intervals in Z/(2^w).
// Operations are sound hull transfers, not exact enumeration of products.
class WrappedInterval {
    unsigned width_;
    std::vector<Interval> parts_;
    static constexpr std::size_t part_limit=64;
    BigInt modulus() const { return power_of_two(width_); }
    void normalize(std::vector<Interval> parts,bool cap=true) {
        for(const auto& part:parts) if(!part.empty() && (!part.lower()||!part.upper()||
            *part.lower()<0||*part.upper()>=modulus())) throw std::invalid_argument("interval outside machine range");
        std::erase_if(parts,[](const auto& p){return p.empty();});
        std::sort(parts.begin(),parts.end(),[](const auto& a,const auto& b){return *a.lower()<*b.lower();});
        for(auto& part:parts) {
            if(!parts_.empty() && *part.lower()<=*parts_.back().upper()+1)
                parts_.back()=parts_.back().join(part);
            else parts_.push_back(std::move(part));
        }
        // Only widening transfers cap unions; meet must remain a subset of
        // both inputs even if their intersection is more fragmented.
        if(cap && parts_.size()>part_limit) parts_={Interval(0,modulus()-1)};
    }
    void compatible(const WrappedInterval& b)const {if(width_!=b.width_)throw std::invalid_argument("width mismatch");}
    template<class F> WrappedInterval transfer(const WrappedInterval& b,F f)const {
        compatible(b);std::vector<Interval> parts;
        for(const auto& a:parts_)for(const auto& rhs:b.parts_) {
            auto result=from_math(width_,f(a,rhs));
            parts.insert(parts.end(),result.parts_.begin(),result.parts_.end());
        }
        return {width_,std::move(parts)};
    }
public:
    WrappedInterval(unsigned width,std::vector<Interval> parts={},bool cap=true):width_(width) {
        (void)BitVector(width,0);normalize(std::move(parts),cap);
    }
    static WrappedInterval bottom(unsigned w){return WrappedInterval(w);}
    static WrappedInterval top(unsigned w){(void)BitVector(w,0);return {w,{Interval(0,power_of_two(w)-1)}};}
    static WrappedInterval point(const BitVector& value){return {value.width(),{Interval::point(value.unsigned_value())}};}
    // Mathematical interval mapped modulo 2^w; split once at the wrap point.
    static WrappedInterval from_math(unsigned w,const Interval& i) {
        (void)BitVector(w,0);if(i.empty())return bottom(w);
        const BigInt m=power_of_two(w);
        if(!i.lower()||!i.upper()||*i.upper()-*i.lower()+1>=m)return top(w);
        const BigInt lo=euclidean_mod(*i.lower(),m),hi=euclidean_mod(*i.upper(),m);
        if(lo<=hi)return {w,{Interval(lo,hi)}};
        return {w,{Interval(0,hi),Interval(lo,m-1)}};
    }
    unsigned width()const noexcept{return width_;}
    bool empty()const noexcept{return parts_.empty();}
    const auto& parts()const noexcept{return parts_;}
    bool contains(const BitVector& x)const {
        if(x.width()!=width_)throw std::invalid_argument("width mismatch");
        for(const auto& p:parts_)if(p.contains(x.unsigned_value()))return true;
        return false;
    }
    Interval unsigned_hull()const {
        if(empty())return Interval::bottom();
        return {*parts_.front().lower(),*parts_.back().upper()};
    }
    Interval signed_hull()const {
        Interval out=Interval::bottom();const BigInt mid=power_of_two(width_-1),m=modulus();
        for(const auto& p:parts_) {
            out=out.join(p.meet(Interval(0,mid-1)));
            out=out.join(p.meet(Interval(mid,m-1)).add(Interval::point(-m)));
        }
        return out;
    }
    WrappedInterval join(const WrappedInterval& b)const {
        compatible(b);auto parts=parts_;parts.insert(parts.end(),b.parts_.begin(),b.parts_.end());return {width_,std::move(parts)};
    }
    WrappedInterval meet(const WrappedInterval& b)const {
        compatible(b);std::vector<Interval> parts;
        for(const auto& a:parts_)for(const auto& rhs:b.parts_)parts.push_back(a.meet(rhs));
        return {width_,std::move(parts),false};
    }
    WrappedInterval add(const WrappedInterval& b)const{return transfer(b,[](const auto&a,const auto&rhs){return a.add(rhs);});}
    WrappedInterval sub(const WrappedInterval& b)const{return transfer(b,[](const auto&a,const auto&rhs){return a.sub(rhs);});}
    WrappedInterval mul(const WrappedInterval& b)const{return transfer(b,[](const auto&a,const auto&rhs){return a.mul(rhs);});}
    friend bool operator==(const WrappedInterval&,const WrappedInterval&)=default;
};
}
