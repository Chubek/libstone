#pragma once
#include "DifferenceBounds.hpp"

namespace weighstone::ccint {
// Integer octagon domain using signed-node difference constraints and
// coherent, integer-tight unary/strong closure. All operations are exact
// arithmetic; the API exposes conservative implication rather than guesses.
class Octagon {
    std::vector<std::string> vars_;
    std::map<std::string,std::size_t> ids_;
    DifferenceBounds dbm_;
    bool bottom_=false;
    static std::vector<std::string> nodes(std::size_t n,std::size_t max){
        if(n>max||n>128)throw std::length_error("octagon variable budget");
        std::vector<std::string> out;for(std::size_t i=0;i<2*n;++i)out.push_back(std::to_string(i));return out;
    }
    std::string node(const std::string& v,int sign)const{
        if(sign!=1&&sign!=-1)throw std::invalid_argument("octagon sign");
        return std::to_string(2*ids_.at(v)+(sign<0?1:0));
    }
    static std::string complement(const std::string& n){return std::to_string(std::stoull(n)^1u);}
    void tighten(){
        if(dbm_.empty()){bottom_=true;return;}
        const auto names=dbm_.variables();
        std::map<std::string,BigInt> half;
        for(const auto& n:names){
            auto b=dbm_.bound(n,complement(n));
            if(b)half.emplace(n,floor_div(*b,BigInt(2)));
        }
        for(const auto&[n,h]:half){
            auto it=half.find(complement(n));if(it!=half.end()&&h+it->second<0){bottom_=true;return;}
            dbm_.constrain_unclosed(n,complement(n),2*h);
        }
        dbm_.close();if(dbm_.empty()){bottom_=true;return;}
        for(const auto&[i,hi]:half)for(const auto&[j,hj]:half)
            dbm_.constrain_unclosed(i,complement(j),hi+hj);
        dbm_.close();bottom_=dbm_.empty();
    }
public:
    explicit Octagon(std::vector<std::string> vars,std::size_t max_variables=64):
        vars_(std::move(vars)),dbm_(nodes(vars_.size(),max_variables)){
        for(std::size_t i=0;i<vars_.size();++i)
            if(vars_[i].empty()||!ids_.emplace(vars_[i],i).second)throw std::invalid_argument("invalid octagon variable");
    }
    bool empty()const{return bottom_;}
    Octagon& constrain(const std::string& x,int sx,const std::string& y,int sy,const BigInt& c){
        const auto a=node(x,sx),b=node(y,sy);
        if(bottom_)return *this;
        dbm_.constrain_unclosed(a,complement(b),c);dbm_.constrain_unclosed(b,complement(a),c);dbm_.close();tighten();return *this;
    }
    Octagon& upper(const std::string& v,const BigInt& c){return constrain(v,1,v,1,2*c);}
    Octagon& lower(const std::string& v,const BigInt& c){return constrain(v,-1,v,-1,-2*c);}
    Interval range(const std::string& v)const{
        auto pos=node(v,1),neg=node(v,-1);if(bottom_)return Interval::bottom();
        Interval out;
        if(auto b=dbm_.bound(pos,neg))out=out.meet(Interval::upper_bounded(floor_div(*b,BigInt(2))));
        if(auto b=dbm_.bound(neg,pos))out=out.meet(Interval::lower_bounded(-floor_div(*b,BigInt(2))));
        return out;
    }
    bool implies(const std::string& x,int sx,const std::string& y,int sy,const BigInt& c)const{
        auto a=node(x,sx),b=node(y,sy);return bottom_||dbm_.implies(a,complement(b),c);
    }
    Octagon forget(const std::string& v)const{
        auto pos=node(v,1),neg=node(v,-1);if(bottom_)return *this;
        auto out=*this;out.dbm_=dbm_.forget(pos).forget(neg);out.tighten();return out;
    }
    Octagon join(const Octagon& b)const{
        if(vars_!=b.vars_)throw std::invalid_argument("octagon coordinate mismatch");
        if(bottom_)return b;
        if(b.bottom_)return *this;
        auto out=*this;out.dbm_=dbm_.join(b.dbm_);out.tighten();return out;
    }
    Octagon meet(const Octagon& b)const{
        if(vars_!=b.vars_)throw std::invalid_argument("octagon coordinate mismatch");
        if(bottom_)return *this;
        if(b.bottom_)return b;
        auto out=*this;out.dbm_=dbm_.meet(b.dbm_);out.tighten();return out;
    }
};
}
