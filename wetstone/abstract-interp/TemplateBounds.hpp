#pragma once
#include "Interval.hpp"
#include <map>
#include <vector>
namespace wetstone::ai {
// Template linear forms with independent interval bounds. Saturation is
// avoided: arithmetic outside int64 yields top.
using LinearForm=std::map<unsigned,std::int64_t>;
struct TemplateBounds {
    std::map<LinearForm,Interval> bounds;
    bool empty=false;
    Interval get(const LinearForm& f)const{if(empty)return Interval::bottom();auto it=bounds.find(f);return it==bounds.end()?Interval::top():it->second;}
    void constrain(const LinearForm& f,Interval value){if(empty)return;auto n=get(f).meet(value);if(n.is_bottom()){empty=true;bounds.clear();}else bounds[f]=n;}
    TemplateBounds join(const TemplateBounds& other)const{
        if(empty)return other;if(other.empty)return *this;
        TemplateBounds out;for(const auto& [f,i]:bounds)if(other.bounds.contains(f))out.bounds[f]=i.join(other.get(f));return out;
    }
    TemplateBounds widen(const TemplateBounds& other)const{
        if(empty)return other;if(other.empty)return *this;
        TemplateBounds out;for(const auto& [f,i]:bounds)if(other.bounds.contains(f))out.bounds[f]=i.widen(other.get(f));return out;
    }
    void forget(unsigned x){for(auto it=bounds.begin();it!=bounds.end();)if(it->first.contains(x))it=bounds.erase(it);else ++it;}
};
inline Interval linear_range(const LinearForm& form,const std::map<unsigned,Interval>& env){
    __int128 lo=0,hi=0;
    for(const auto& [v,c]:form){if(!c)continue;auto it=env.find(v);if(it==env.end())return Interval::top();
        auto i=it->second;if(i.is_bottom())return Interval::bottom();
        __int128 a=static_cast<__int128>(c)*i.lo,b=static_cast<__int128>(c)*i.hi;
        a=std::min(a,b);b=std::max(static_cast<__int128>(c)*i.lo,b);
        // Keep each accumulator representable before proceeding.
        if(a<INT64_MIN||b>INT64_MAX)return Interval::top();
        lo+=a;hi+=b;if(lo<INT64_MIN||hi>INT64_MAX)return Interval::top();
    }return {static_cast<std::int64_t>(lo),static_cast<std::int64_t>(hi)};
}
}
