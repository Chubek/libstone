#include "Algorithms/Synthesis/Synthesis.hpp"
#include <iostream>
namespace s=henpeck::algorithms::synthesis;
namespace p=Firestone::proof;
using O=p::Op;
static unsigned checks=0;
static void compare(const p::Judgment& goal,const std::vector<p::Term>& inputs,
                    const s::simd::Domains& domains,unsigned bits){
    auto r=p::Term::free("r",p::Type::boolean());
    s::Query q{{},inputs,r,goal};
    p::Budget probe;
    p::require(s::simd::width(goal,inputs,domains,probe)==bits,"wrong SIMD profile");
    for(auto count:{0u,1u,2u,3u,4u,5u,7u,9u,15u,16u,17u,31u,65u}){
        p::Budget scalar,vector,direct;
        auto expected=s::scalar_sample_counterexample(goal,q,domains,count,scalar);
        auto actual=s::sample_counterexample(goal,q,domains,count,vector);
        p::require(expected==actual,"dispatched witness mismatch");
        if(bits){
            auto raw=bits<=32?s::simd::sample<std::uint32_t>(goal,inputs,domains,count,direct)
                             :s::simd::sample<std::uint64_t>(goal,inputs,domains,count,direct);
            p::require(raw==expected,"raw SIMD witness mismatch");
        }
        ++checks;
    }
}
int main(){
    auto B=p::Type::boolean();
    auto a=p::Term::free("a",B),b=p::Term::free("b",B);
    auto z=p::Integer(0),one=p::Integer(1);
    for(auto op:{O::And,O::Or,O::Imp,O::Equal})
        compare({{p::negate(a)},p::binary(op,a,b)},{a,b},{{z,one},{one,z}},1);
    for(auto w:{1u,3u,8u,16u,31u,32u,33u,63u,64u}){
        auto T=p::Type::bits(w);
        auto x=p::Term::free("x",T),y=p::Term::free("y",T);
        auto hi=one<<(w-1),max=(one<<w)-one;
        s::simd::Domains domains{{z,one,hi,max,hi-one},{max,one,z,hi}};
        auto constant=p::Term::number(max,T);
        for(auto op:{O::Add,O::Sub,O::Mul,O::BvAnd,O::BvOr,O::BvXor,O::BvUle,O::BvUlt}){
            auto expr=p::binary(op,x,y);
            auto prop=expr.type()==B?expr:p::equal(expr,constant);
            compare({{p::equal(x,constant)},prop},{x,y},domains,w);
            compare({{},p::equal(expr,expr)},{x,y},domains,w);
        }
        for(auto op:{O::Neg,O::BvNot})
            compare({{},p::equal(p::unary(op,x),y)},{x,y},domains,w);
        compare({{},p::equal(p::binary(O::BvShl,x,y),y)},{x,y},domains,0);
    }
    for(auto t:{p::Type::integer(),p::Type::natural(),p::Type::bits(65)}){
        auto x=p::Term::free("x",t);
        compare({{},p::equal(x,p::Term::number(z,t))},{x},{{z,one}},0);
    }
    std::cout<<checks<<" sampler comparisons passed, lanes "
             <<simdette::batch<std::uint32_t>::width<<"/"<<simdette::batch<std::uint64_t>::width<<"\n";
}
