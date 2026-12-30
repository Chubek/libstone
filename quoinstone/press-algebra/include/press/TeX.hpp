#pragma once
#include "Constraints.hpp"

namespace press::tex {
// A profile adapter for TeX-like packing, not a byte-compatible TeX engine.
// Exact input scaled points; final device quantization is a host decision.
inline Dim sp(std::int64_t n){
    require(n>=-1073741823LL&&n<=1073741823LL,"TeX dimension range");return scaled_points(Q(n));
}
enum class Order{Normal,Fil,Fill,Filll};
inline Glue skip(Dim natural,Q stretch=0,Q shrink=0,
                 Order stretch_order=Order::Normal,Order shrink_order=Order::Normal){
    Glue g;g.natural=natural;
    auto a=static_cast<std::size_t>(stretch_order),b=static_cast<std::size_t>(shrink_order);
    require(a<4&&b<4,"invalid glue order");g.stretch[a]=stretch;g.shrink[b]=shrink;g.validate();return g;
}
inline PackPolicy policy(Reference ref=Reference::LastBaseline){
    PackPolicy p;p.reference=ref;p.limit_stretch=false;return p;
}
inline std::optional<Box> hbox(const Inline& a,std::optional<Dim> to={},Limits l={}){
    return pack(a,to,policy(),l);
}
inline std::optional<Box> vbox(const Block& a,std::optional<Dim> to={},Limits l={}){
    return pack(a,to,policy(Reference::LastBaseline),l);
}
inline std::optional<Box> vtop(const Block& a,std::optional<Dim> to={},Limits l={}){
    return pack(a,to,policy(Reference::FirstBaseline),l);
}
template<Axis A> std::optional<Box> spread(const Sequence<A>& s,Dim delta,Limits l={}){
    auto atoms=unbroken(s.items,l);auto natural=fit(atoms,A,{},policy(),l);
    return pack(s,natural->natural+delta,policy(),l);
}
// Order-preserving preference mapping, not TeX's exact squared demerits.
// Forced and prohibited thresholds retain their hard semantics.
inline Penalty penalty(int value,bool flagged=false){
    if(value>=10000)return {Break::Forbidden,0,flagged};
    if(value<=-10000)return {Break::Required,0,flagged};
    return {Break::Allowed,Q(static_cast<std::int64_t>(value)+10000),flagged};
}
enum class Leaders{Centered,Expanded};
// Resolved horizontal leader pattern. Empty space remains logical space.
// Not the original TeX alignment-to-page-origin leaders operation.
inline Box leaders(const Box& pattern,Dim span,Leaders style=Leaders::Centered,Limits l={}){
    pattern.validate(l);require(pattern.width>Q(0)&&span>=Q(0),"invalid leader extent");
    auto ratio=span/pattern.width;
    auto n=(ratio.numerator()/ratio.denominator()).to_int64();
    bounded(n>=0&&static_cast<std::uint64_t>(n)<=l.items,"leader count limit");
    Box result{span,pattern.height,pattern.depth,{},{}};
    Q left,gap;auto rest=span-Q(n)*pattern.width;
    if(style==Leaders::Centered)left=rest/Q(2);
    else {gap=rest/Q(n+1);left=gap;}
    for(std::int64_t i=0;i<n;++i){place(result,pattern,{left,0},l);left+=pattern.width+gap;}
    result.validate(l);return result;
}
}
