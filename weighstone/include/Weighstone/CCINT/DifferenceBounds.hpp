#pragma once
#include "Interval.hpp"
#include <map>
#include <vector>
#include <set>

namespace weighstone::ccint {
// Difference-bound matrix: d[i][j] bounds x_i-x_j. Index zero is the
// distinguished constant 0; nullopt is positive infinity. Closure is exact
// for satisfiable integer difference constraints.
class DifferenceBounds {
public:
    using Bound=std::optional<BigInt>;
private:
    std::vector<std::string> vars_;
    std::map<std::string,std::size_t> ids_;
    std::vector<std::vector<Bound>> d_;
    bool bottom_=false;
    std::size_t index(const std::string& name)const{return name.empty()?0:ids_.at(name);}
    void compatible(const DifferenceBounds& b)const{if(vars_!=b.vars_)throw std::invalid_argument("difference coordinate mismatch");}
    static void tighten(Bound& a,const Bound& b){if(b&&(!a||*b<*a))a=b;}
public:
    explicit DifferenceBounds(std::vector<std::string> vars,std::size_t max_variables=256):vars_(std::move(vars)){
        if(vars_.size()>max_variables)throw std::length_error("difference variable budget");
        for(std::size_t i=0;i<vars_.size();++i)
            if(vars_[i].empty()||!ids_.emplace(vars_[i],i+1).second)throw std::invalid_argument("invalid difference variable");
        d_.resize(vars_.size()+1,std::vector<Bound>(vars_.size()+1));
        for(std::size_t i=0;i<d_.size();++i)d_[i][i]=0;
    }
    const auto& variables()const{return vars_;}
    bool empty()const{return bottom_;}
    Bound bound(const std::string& x,const std::string& y)const{return d_[index(x)][index(y)];}
    DifferenceBounds& constrain(const std::string& x,const std::string& y,BigInt bound){
        constrain_unclosed(x,y,std::move(bound));return close();
    }
private:
    friend class Octagon;
    void constrain_unclosed(const std::string& x,const std::string& y,BigInt bound){
        auto i=index(x),j=index(y);tighten(d_[i][j],Bound(std::move(bound)));
    }
public:
    DifferenceBounds& close(){
        if(bottom_)return *this;
        const auto n=d_.size();
        for(std::size_t k=0;k<n;++k)for(std::size_t i=0;i<n;++i)if(d_[i][k])
            for(std::size_t j=0;j<n;++j)if(d_[k][j]){
                const BigInt candidate=*d_[i][k]+*d_[k][j];tighten(d_[i][j],Bound(candidate));
            }
        for(std::size_t i=0;i<n;++i)if(*d_[i][i]<0){bottom_=true;break;}
        return *this;
    }
    Interval range(const std::string& v)const{
        auto i=index(v);if(bottom_)return Interval::bottom();
        Interval out;
        if(d_[i][0])out=out.meet(Interval::upper_bounded(*d_[i][0]));
        if(d_[0][i])out=out.meet(Interval::lower_bounded(-*d_[0][i]));
        return out;
    }
    bool implies(const std::string& x,const std::string& y,const BigInt& c)const{
        auto b=bound(x,y);return bottom_||(b&&*b<=c);
    }
    DifferenceBounds meet(const DifferenceBounds& b)const{
        compatible(b);if(bottom_)return *this;if(b.bottom_)return b;
        auto out=*this;for(std::size_t i=0;i<d_.size();++i)for(std::size_t j=0;j<d_.size();++j)tighten(out.d_[i][j],b.d_[i][j]);
        return out.close();
    }
    DifferenceBounds join(const DifferenceBounds& b)const{
        compatible(b);if(bottom_)return b;if(b.bottom_)return *this;
        auto out=*this;
        for(std::size_t i=0;i<d_.size();++i)for(std::size_t j=0;j<d_.size();++j){
            if(!d_[i][j]||!b.d_[i][j])out.d_[i][j].reset();
            else out.d_[i][j]=std::max(*d_[i][j],*b.d_[i][j]);
        }
        return out.close();
    }
    DifferenceBounds forget(const std::string& v)const{
        if(v.empty())throw std::invalid_argument("cannot forget zero");
        auto i=index(v);if(bottom_)return *this;auto out=*this;
        for(std::size_t j=0;j<d_.size();++j){out.d_[i][j].reset();out.d_[j][i].reset();}
        out.d_[i][i]=0;return out;
    }
};
}
