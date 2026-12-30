#pragma once
#include "Geometry.hpp"
#include <variant>

namespace press {
enum class Axis{Inline,Block};
enum class Reference{Top,Bottom,FirstBaseline,LastBaseline};
struct Glue{
    Dim natural;
    std::array<Q,4> stretch{},shrink{};
    void validate()const{
        for(auto q:stretch)require(q>=Q(0),"negative stretch capacity");
        for(auto q:shrink)require(q>=Q(0),"negative shrink capacity");
    }
};
inline Glue operator+(Glue a,const Glue&b){
    a.validate();b.validate();a.natural+=b.natural;
    for(std::size_t i=0;i<4;++i){a.stretch[i]+=b.stretch[i];a.shrink[i]+=b.shrink[i];}return a;
}
struct Kern{Dim size;};
using Atom=std::variant<Box,Glue,Kern>;
enum class Break{Allowed,Forbidden,Required};
struct Penalty{
    Break kind=Break::Allowed;
    Q cost;
    bool flagged=false;
    void validate()const{require(cost>=Q(0),"negative break cost");}
};
struct Discretionary{
    std::vector<Atom> unbroken,before,after;
    Penalty penalty;
};
using Item=std::variant<Box,Glue,Kern,Penalty,Discretionary>;
template<Axis A> struct Sequence {
    std::vector<Item> items;
    static constexpr Axis axis=A;
};
using Inline=Sequence<Axis::Inline>;
using Block=Sequence<Axis::Block>;
template<Axis A> Sequence<A> concat(Sequence<A> a,const Sequence<A>& b,Limits l={}){
    bounded(a.items.size()<=l.items&&b.items.size()<=l.items-a.items.size(),"sequence size limit");
    a.items.insert(a.items.end(),b.items.begin(),b.items.end());return a;
}
inline Glue measure(const Atom& a,Axis axis,Limits l={}){
    if(auto*b=std::get_if<Box>(&a)){b->validate(l);return Glue{axis==Axis::Inline?b->width:b->height+b->depth,{},{}};}
    if(auto*g=std::get_if<Glue>(&a)){g->validate();return *g;}
    return Glue{std::get<Kern>(a).size,{},{}};
}
inline std::vector<Atom> unbroken(const std::vector<Item>& seq,Limits l={}){
    bounded(seq.size()<=l.items,"sequence size limit");std::vector<Atom> r;
    for(auto&i:seq){
        if(auto*d=std::get_if<Discretionary>(&i)){
            d->penalty.validate();require(d->penalty.kind!=Break::Required,"forced break in packed material");
            bounded(d->unbroken.size()<=l.items-r.size(),"discretionary expansion limit");
            r.insert(r.end(),d->unbroken.begin(),d->unbroken.end());
        }else if(auto*p=std::get_if<Penalty>(&i)){
            p->validate();require(p->kind!=Break::Required,"forced break in packed material");
        }else{
            bounded(r.size()<l.items,"sequence expansion limit");
            if(auto*b=std::get_if<Box>(&i))r.push_back(*b);
            else if(auto*g=std::get_if<Glue>(&i))r.push_back(*g);
            else r.push_back(std::get<Kern>(i));
        }
    }return r;
}
struct PackPolicy{
    Q max_normal_stretch{3};
    bool limit_stretch=true,limit_normal_shrink=true;
    Reference reference=Reference::LastBaseline;
    void validate()const{require(max_normal_stretch>=Q(0),"negative stretch tolerance");}
};
struct Fit{
    Dim natural,target;
    int order=-1;
    Q ratio; // signed: positive stretch, negative shrink
    std::vector<Dim> advances;
    Q badness;
};
inline bool operator==(const Fit&a,const Fit&b){
    return a.natural==b.natural&&a.target==b.target&&a.order==b.order&&a.ratio==b.ratio&&a.advances==b.advances&&a.badness==b.badness;
}
inline std::optional<Fit> fit(const std::vector<Atom>& a,Axis axis,std::optional<Dim> target={},PackPolicy p={},Limits l={}){
    p.validate();bounded(a.size()<=l.items,"fit item limit");
    Glue total;std::vector<Glue> g;
    for(auto&i:a){g.push_back(measure(i,axis,l));total=total+g.back();}
    Fit r;r.natural=total.natural;r.target=target.value_or(r.natural);
    auto delta=r.target-r.natural;
    if(delta!=Q(0)){
        const auto& c=delta>Q(0)?total.stretch:total.shrink;
        for(int i=3;i>=0;--i)if(c[static_cast<std::size_t>(i)]>Q(0)){r.order=i;break;}
        if(r.order<0)return std::nullopt;
        r.ratio=delta/c[static_cast<std::size_t>(r.order)];
        if(r.order==0){
            if(delta>Q(0)&&p.limit_stretch&&r.ratio>p.max_normal_stretch)return std::nullopt;
            if(delta<Q(0)&&p.limit_normal_shrink&&r.ratio<Q(-1))return std::nullopt;
            auto z=abs(r.ratio);r.badness=Q(100)*z*z*z;
        }
    }
    for(auto& x:g){
        auto v=x.natural;
        if(r.order>=0)v+=r.ratio*(delta>Q(0)?x.stretch:x.shrink)[static_cast<std::size_t>(r.order)];
        r.advances.push_back(v);
    }
    return r;
}
inline bool verify_fit(const std::vector<Atom>& a,Axis axis,const Fit& f,PackPolicy p={},Limits l={}){
    // Reconstruct algebraic obligations, not the producer's selected order.
    p.validate();bounded(a.size()<=l.items,"fit replay item limit");
    if(a.size()!=f.advances.size()||f.order< -1||f.order>3)return false;
    Glue aggregate;
    std::vector<Glue> weights;
    for(auto& i:a){auto v=measure(i,axis,l);aggregate=aggregate+v;weights.push_back(v);}
    if(aggregate.natural!=f.natural)return false;
    auto delta=f.target-f.natural;
    if(delta==Q(0)){
        if(f.order!=-1||f.ratio!=Q(0)||f.badness!=Q(0))return false;
    }else{
        if(f.order<0)return false;
        const auto& c=delta>Q(0)?aggregate.stretch:aggregate.shrink;
        auto k=static_cast<std::size_t>(f.order);
        if(c[k]<=Q(0)||f.ratio*c[k]!=delta)return false;
        for(auto j=k+1;j<4;++j)if(c[j]!=Q(0))return false;
        auto r=abs(f.ratio);
        if(f.order==0){
            if(delta>Q(0)&&p.limit_stretch&&r>p.max_normal_stretch)return false;
            if(delta<Q(0)&&p.limit_normal_shrink&&r>Q(1))return false;
            if(f.badness!=Q(100)*r*r*r)return false;
        }else if(f.badness!=Q(0))return false;
    }
    Q sum;
    for(std::size_t i=0;i<a.size();++i){
        auto w=weights[i].natural;
        if(f.order>=0)w+=f.ratio*(delta>Q(0)?weights[i].stretch:weights[i].shrink)[static_cast<std::size_t>(f.order)];
        if(w!=f.advances[i])return false;
        sum+=w;
    }return sum==f.target;
}
inline Box materialize(const std::vector<Atom>& a,Axis axis,const Fit& f,PackPolicy p={},Limits l={}){
    require(verify_fit(a,axis,f,p,l),"invalid fit witness");
    Box out;Q cursor,maximum,minimum;std::optional<Q> first,last;
    std::vector<std::pair<const Box*,Point>> placed;
    for(std::size_t i=0;i<a.size();++i){
        if(auto* box=std::get_if<Box>(&a[i])){
            if(axis==Axis::Inline){
                out.height=max(out.height,box->height);out.depth=max(out.depth,box->depth);
                placed.push_back({box,{cursor,0}});
            }else{
                auto baseline=-cursor-box->height;
                if(!first)first=baseline;
                last=baseline;
                out.width=max(out.width,box->width);
                maximum=max(maximum,baseline+box->height);
                minimum=min(minimum,baseline-box->depth);
                placed.push_back({box,{0,baseline}});
            }
        }
        cursor+=f.advances[i];
        if(axis==Axis::Block){maximum=max(maximum,-cursor);minimum=min(minimum,-cursor);}
    }
    Q reference;
    if(axis==Axis::Inline)out.width=f.target;
    else{
        require(f.target>=Q(0),"negative block target");
        if(p.reference==Reference::Bottom)reference=-f.target;
        else if(p.reference==Reference::FirstBaseline)reference=first.value_or(Q(0));
        else if(p.reference==Reference::LastBaseline)reference=last.value_or(-f.target);
        out.height=max(Q(0),maximum-reference);out.depth=max(Q(0),reference-minimum);
    }
    for(auto& entry:placed)place(out,*entry.first,{entry.second.x,entry.second.y-reference},l);
    out.validate(l);return out;
}
template<Axis A> std::optional<Box> pack(const Sequence<A>& s,std::optional<Dim> target={},PackPolicy p={},Limits l={}){
    auto a=unbroken(s.items,l);auto witness=fit(a,A,target,p,l);
    if(!witness)return std::nullopt;
    return materialize(a,A,*witness,p,l);
}
}
