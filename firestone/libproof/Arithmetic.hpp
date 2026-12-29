#pragma once
#include "Reflection.hpp"
namespace Firestone::proof {
struct Affine {
    std::map<Term,Integer> coefficients;
    Integer constant;
};
inline Integer bounded_product(const Integer& x,const Integer& y,Budget& budget){
    budget.tick(1+x.bit_length()/16*(1+y.bit_length()/16));
    return checked_integer(x*y,budget);
}
inline Affine scale(Affine a,const Integer& k,Budget& budget){
    a.constant=bounded_product(a.constant,k,budget);
    for(auto& p:a.coefficients){budget.tick();p.second=bounded_product(p.second,k,budget);}
    for(auto i=a.coefficients.begin();i!=a.coefficients.end();)
        if(i->second.is_zero())i=a.coefficients.erase(i);else ++i;
    return a;
}
inline Affine sum(Affine a,const Affine& b,Budget& budget){
    a.constant=checked_integer(a.constant+b.constant,budget);
    for(const auto& p:b.coefficients){
        budget.tick();auto& c=a.coefficients[p.first];c=checked_integer(c+p.second,budget);
        if(c.is_zero())a.coefficients.erase(p.first);
    }
    return a;
}
inline Affine affine(const Term& t,Budget& budget){
    budget.tick();require(t.type().kind()==Sort::Int,"linear integer term required");
    if(t.op()==Op::Number)return {{},checked_integer(Integer(t.symbol()),budget)};
    if(t.op()==Op::Neg)return scale(affine(t.args()[0],budget),Integer(-1),budget);
    if(t.op()==Op::Add||t.op()==Op::Sub){
        auto a=affine(t.args()[0],budget),b=affine(t.args()[1],budget);
        return sum(std::move(a),t.op()==Op::Add?b:scale(std::move(b),Integer(-1),budget),budget);
    }
    if(t.op()==Op::Mul){
        auto a=affine(t.args()[0],budget),b=affine(t.args()[1],budget);
        if(a.coefficients.empty())return scale(std::move(b),a.constant,budget);
        if(b.coefficients.empty())return scale(std::move(a),b.constant,budget);
        throw Error("nonlinear arithmetic",Status::Unknown);
    }
    // Any other integer term is a symbolic atom; equal syntax shares an atom.
    return {{{t,Integer(1)}},Integer(0)};
}
// Normalize to affine <= 0. Integer strictness is encoded using +1.
inline Affine inequality(const Term& p,bool complement,Budget& budget){
    require(p.op()==Op::Le||p.op()==Op::Lt,"linear inequality required");
    auto a=affine(p.args()[0],budget),b=affine(p.args()[1],budget);
    auto f=complement?sum(std::move(b),scale(std::move(a),Integer(-1),budget),budget)
                     :sum(std::move(a),scale(std::move(b),Integer(-1),budget),budget);
    if((p.op()==Op::Lt)!=complement)f.constant=checked_integer(f.constant+Integer(1),budget);
    return f;
}
// Negated integer order predicates are exact complementary halfspaces.
// This uses the same mathematical Int semantics as the existing +1 encoding.
inline Affine signed_inequality(const Term& p,bool complement,Budget& budget){
    if(p.op()==Op::Not)return inequality(p.args()[0],!complement,budget);
    return inequality(p,complement,budget);
}
inline std::vector<Affine> linear_rows(const Judgment& j,Budget& budget){
    std::vector<Affine> rows;
    for(const auto& a:j.assumptions){
        if(a.op()==Op::Equal){
            auto x=affine(a.args()[0],budget),y=affine(a.args()[1],budget);
            auto diff=sum(std::move(x),scale(std::move(y),Integer(-1),budget),budget);
            rows.push_back(diff);rows.push_back(scale(std::move(diff),Integer(-1),budget));
        }else rows.push_back(signed_inequality(a,false,budget));
    }
    if(j.conclusion.op()!=Op::False)rows.push_back(signed_inequality(j.conclusion,true,budget));
    return rows;
}
inline bool verify_linear_rows(std::vector<Affine> rows,const std::vector<Integer>& weights,
                               std::size_t offset,Budget& budget){
    require(offset<=weights.size()&&rows.size()<=weights.size()-offset,"linear certificate dimension mismatch");
    Affine total;
    for(std::size_t i=0;i<rows.size();++i){
        const auto& w=weights[offset+i];
        budget.tick();require(w.sign()>=0,"negative inequality weight");
        checked_integer(w,budget);
        total=sum(std::move(total),scale(std::move(rows[i]),w,budget),budget);
    }
    return total.coefficients.empty()&&total.constant.sign()>0;
}
inline bool verify_linear(const Judgment& j,const std::vector<Integer>& weights,Budget& budget){
    if(j.conclusion.op()==Op::Equal){
        // Equality requires BOTH independent refutations, one for each
        // orientation of <=. Do not treat equality as a single inequality.
        const auto& a=j.conclusion.args()[0];const auto& b=j.conclusion.args()[1];
        require(a.type()==Type::integer()&&b.type()==Type::integer(),"linear equality requires Int");
        auto left=linear_rows({j.assumptions,binary(Op::Le,a,b)},budget);
        auto right=linear_rows({j.assumptions,binary(Op::Le,b,a)},budget);
        require(left.size()<=weights.size()&&right.size()==weights.size()-left.size(),"linear equality certificate dimension mismatch");
        auto offset=left.size();
        return verify_linear_rows(std::move(left),weights,0,budget)&&verify_linear_rows(std::move(right),weights,offset,budget);
    }
    auto rows=linear_rows(j,budget);
    require(rows.size()==weights.size(),"linear certificate dimension mismatch");
    return verify_linear_rows(std::move(rows),weights,0,budget);
}
inline Integer gcd(Integer a,Integer b,Budget& budget){
    a=a.abs();b=b.abs();
    while(!b.is_zero()){budget.tick();auto r=a%b;a=std::move(b);b=std::move(r);}return a;
}
// A signed linear combination of integer equalities may have an impossible
// residue even when its rational relaxation is feasible.
inline bool verify_divisibility(const Judgment& j,const std::vector<Integer>& weights,Budget& budget){
    require(j.conclusion.op()==Op::False && j.assumptions.size()==weights.size(),"divisibility certificate shape");
    Affine total;std::size_t i=0;
    for(const auto& p:j.assumptions){
        require(p.op()==Op::Equal,"divisibility needs equalities");
        auto a=affine(p.args()[0],budget),b=affine(p.args()[1],budget);
        checked_integer(weights[i],budget);
        total=sum(std::move(total),scale(sum(std::move(a),scale(std::move(b),Integer(-1),budget),budget),weights[i++],budget),budget);
    }
    Integer divisor;
    for(const auto& p:total.coefficients)divisor=gcd(divisor,p.second,budget);
    return divisor.is_zero() ? !total.constant.is_zero() : !(total.constant%divisor).is_zero();
}
}
