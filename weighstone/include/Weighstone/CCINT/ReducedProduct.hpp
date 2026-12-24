#pragma once
#include "AbstractBitVector.hpp"
#include "Abstract.hpp"

namespace weighstone::ccint {
// Congruence is over unsigned representatives. Modular transfers reduce its
// modulus by gcd(modulus,2^width). Bounded reduction checks all surviving
// residues when affordable; otherwise preserves a sound overapproximation.
class ReducedProduct {
    AbstractBitVector abstract_;
    Congruence congruence_;
    void reduce(std::size_t budget) {
        std::vector<Interval> parts;
        BigInt count=0;
        for(const auto& p:abstract_.range().parts()) {
            auto intersection=AbstractInteger(p,congruence_);
            if(intersection.empty())continue;
            const auto& r=intersection.interval();parts.push_back(r);
            count+=congruence_.modulus()==0?BigInt(1):floor_div(*r.upper()-*r.lower(),congruence_.modulus())+1;
        }
        abstract_=abstract_.meet(AbstractBitVector(WrappedInterval(width(),parts,false),KnownBits(width())));
        if(count>budget||abstract_.empty())return;
        auto exact=AbstractBitVector::bottom(width());
        std::optional<Congruence> joined;
        for(const auto& p:parts) {
            for(BigInt x=*p.lower();x<=*p.upper();) {
                BitVector v(width(),x);
                if(abstract_.contains(v)&&congruence_.contains(x)) {
                    exact=exact.join(AbstractBitVector::point(v));
                    auto c=Congruence::point(x);joined=joined?joined->join(c):c;
                }
                if(congruence_.modulus()==0)break;
                x+=congruence_.modulus();
            }
        }
        abstract_=abstract_.meet(exact);
        if(joined)congruence_=*joined;
    }
    Congruence modular(Congruence c)const{
        if(c.modulus()==0)return Congruence::point(euclidean_mod(c.residue(),power_of_two(width())));
        return {c.residue(),gcd(c.modulus(),power_of_two(width()))};
    }
public:
    ReducedProduct(AbstractBitVector a,Congruence c=Congruence::top(),std::size_t budget=256):
        abstract_(std::move(a)),congruence_(std::move(c)){reduce(budget);}
    unsigned width()const{return abstract_.width();}
    bool empty()const{return abstract_.empty();}
    const auto& abstract()const{return abstract_;}
    const auto& congruence()const{return congruence_;}
    bool contains(const BitVector& v)const{return abstract_.contains(v)&&congruence_.contains(v.unsigned_value());}
    ReducedProduct meet(const ReducedProduct& b,std::size_t budget=256)const{
        auto a=abstract_.meet(b.abstract_);auto c=congruence_.meet(b.congruence_);
        return c?ReducedProduct(a,*c,budget):ReducedProduct(AbstractBitVector::bottom(width()));
    }
    ReducedProduct join(const ReducedProduct& b,std::size_t budget=256)const{
        auto a=abstract_.join(b.abstract_);if(empty())return b;if(b.empty())return *this;
        return {a,congruence_.join(b.congruence_),budget};
    }
    ReducedProduct add(const ReducedProduct& b,std::size_t budget=256)const{return {abstract_.add(b.abstract_),modular(congruence_.add(b.congruence_)),budget};}
    ReducedProduct sub(const ReducedProduct& b,std::size_t budget=256)const{return {abstract_.sub(b.abstract_),modular(congruence_.sub(b.congruence_)),budget};}
    ReducedProduct mul(const ReducedProduct& b,std::size_t budget=256)const{
        const auto&m=congruence_.modulus();const auto&n=b.congruence_.modulus();
        const auto&a=congruence_.residue();const auto&c=b.congruence_.residue();
        return {abstract_.mul(b.abstract_),modular(Congruence(a*c,gcd(gcd(m*n,m*c),n*a))),budget};
    }
};
}
