#pragma once
#include "Flow.hpp"
#include <Core/Session.hpp>

namespace press::proof {
namespace lp=Firestone::proof;
using Term=lp::Term;
inline Term num(Integer n){return Term::number(std::move(n));}
inline Term plus(Term a,Term b){return lp::binary(lp::Op::Add,std::move(a),std::move(b));}
inline Term minus(Term a,Term b){return lp::binary(lp::Op::Sub,std::move(a),std::move(b));}
inline Term times(Term a,Term b){return lp::binary(lp::Op::Mul,std::move(a),std::move(b));}
inline Term le(Term a,Term b){return lp::binary(lp::Op::Le,std::move(a),std::move(b));}
inline Term lt(Term a,Term b){return lp::binary(lp::Op::Lt,std::move(a),std::move(b));}
inline Term sum(const std::vector<Term>& ts,std::size_t i,std::size_t j){
    if(i==j)return num(0);
    if(j==i+1)return ts[i];
    auto m=i+(j-i)/2;return plus(sum(ts,i,m),sum(ts,m,j));
}
inline Term rational_equal(const Q& a,const Q& b){
    return lp::equal(times(num(a.numerator()),num(b.denominator())),times(num(b.numerator()),num(a.denominator())));
}
// Reconstruct exact arithmetic propositions from the expected material and
// submitted witness. Rational quantities share a positive integral scale.
// No success flag, floating-point comparison or external target is trusted.
inline std::vector<Term> obligations(const std::vector<Atom>& material,Axis axis,const Fit& f,PackPolicy p={},Limits l={}){
    require(verify_fit(material,axis,f,p,l),"invalid fit");
    Integer scale(1);
    auto include=[&](const Q& q){
        scale=firestone::bignum::lcm(scale,q.denominator());
        bounded(scale.bit_length()<=1024,"proof common denominator limit");
    };
    include(f.target);include(f.natural);
    std::vector<Glue> g;
    for(std::size_t i=0;i<material.size();++i){
        auto x=measure(material[i],axis,l);include(x.natural);include(f.advances[i]);
        for(auto q:x.stretch)include(q);
        for(auto q:x.shrink)include(q);
        g.push_back(std::move(x));
    }
    auto dim=[&](const Q& q){return num(q.numerator()*(scale/q.denominator()));};
    auto rn=num(f.ratio.numerator()),rd=num(f.ratio.denominator());
    std::vector<Term> natural,actual,capacity,claims;
    claims.push_back(lt(num(0),num(scale)));
    claims.push_back(lt(num(0),rd));
    const bool stretching=f.target>f.natural;
    auto delta=minus(dim(f.target),dim(f.natural));
    for(std::size_t i=0;i<g.size();++i){
        auto v=dim(g[i].natural),w=dim(f.advances[i]);natural.push_back(v);actual.push_back(w);
        if(f.order<0)claims.push_back(lp::equal(v,w));
        else{
            const auto& weights=stretching?g[i].stretch:g[i].shrink;
            auto k=static_cast<std::size_t>(f.order);auto c=dim(weights[k]);capacity.push_back(c);
            claims.push_back(le(num(0),c));
            claims.push_back(lp::equal(times(minus(w,v),rd),times(rn,c)));
            for(auto j=k+1;j<4;++j)claims.push_back(lp::equal(dim(weights[j]),num(0)));
        }
    }
    claims.push_back(lp::equal(sum(natural,0,natural.size()),dim(f.natural)));
    claims.push_back(lp::equal(sum(actual,0,actual.size()),dim(f.target)));
    if(f.order<0){claims.push_back(lp::equal(delta,num(0)));claims.push_back(lp::equal(rn,num(0)));}
    else{
        auto c=sum(capacity,0,capacity.size());
        claims.push_back(lt(num(0),c));
        claims.push_back(lp::equal(times(delta,rd),times(rn,c)));
        claims.push_back(stretching?lt(num(0),rn):lt(rn,num(0)));
        if(f.order==0&&stretching&&p.limit_stretch)
            claims.push_back(le(times(rn,num(p.max_normal_stretch.denominator())),times(rd,num(p.max_normal_stretch.numerator()))));
        if(f.order==0&&!stretching&&p.limit_normal_shrink)claims.push_back(le(lp::unary(lp::Op::Neg,rd),rn));
    }
    if(f.order==0){
        auto r=num(f.ratio.numerator().abs());auto b=f.badness;
        claims.push_back(lp::equal(times(num(b.numerator()),times(rd,times(rd,rd))),
            times(num(b.denominator()),times(num(100),times(r,times(r,r))))));
    }else claims.push_back(rational_equal(f.badness,Q(0)));
    bounded(claims.size()<=l.work,"arithmetic proof count limit");
    return claims;
}
struct FitEvidence{std::vector<std::string> fsp;};
inline lp::Policy policy(){return {{},true};}
inline lp::Theory theory(){return lp::Theory(lp::Logic::ClassicalHOL);}
inline FitEvidence certify(const std::vector<Atom>& a,Axis axis,const Fit& f,PackPolicy p={},Limits l={},lp::Limits pl={}){
    auto goals=obligations(a,axis,f,p,l);
    // Henpeck owns the checked session. LibProof independently reflects
    // closed exact integer arithmetic with the axiom-free HOL policy.
    henpeck::Session session(theory(),policy(),pl);
    FitEvidence result;std::size_t bytes=0;
    for(std::size_t i=0;i<goals.size();++i){
        lp::Judgment j{{},goals[i]};
        auto c=lp::run_tactic(session.tactic("finite"),session.theory(),j,policy(),pl);
        require(bool(c),"Henpeck could not prove fit obligation");
        auto name="fit_"+std::to_string(i);
        session.admit(name,j,std::move(*c));
        auto text=lp::serialize(session.proofs().at(name).certificate,pl);
        bounded(text.size()<=l.bytes-bytes,"certificate byte limit");bytes+=text.size();
        result.fsp.push_back(std::move(text));
    }
    return result;
}
inline bool replay(const std::vector<Atom>& a,Axis axis,const Fit& f,const FitEvidence& ev,
                   PackPolicy p={},Limits l={},lp::Limits pl={}){
    try{
        auto goals=obligations(a,axis,f,p,l);
        if(goals.size()!=ev.fsp.size())return false;
        auto t=theory();std::size_t bytes=0;
        for(std::size_t i=0;i<goals.size();++i){
            auto& text=ev.fsp[i];bounded(text.size()<=l.bytes-bytes,"certificate byte limit");bytes+=text.size();
            auto c=lp::check_serialized(t,text,policy(),pl);
            if(!c||!c.theorem->dependencies().empty()||c.theorem->judgment()!=lp::Judgment{{},goals[i]})return false;
        }return true;
    }catch(const std::exception&){return false;}
}
struct LayoutEvidence{std::vector<FitEvidence> fragments;};
template<Axis A> LayoutEvidence certify(const Sequence<A>& s,Dim width,const Layout& a,FlowPolicy p={},Limits l={},lp::Limits pl={}){
    require(verify_layout(s,width,a,p,l),"invalid flow witness");
    LayoutEvidence r;std::size_t bytes=0;
    for(auto& f:a.fragments){
        auto ev=certify(f.atoms,A,f.witness,p.packing,l,pl);
        for(auto& text:ev.fsp){bounded(text.size()<=l.bytes-bytes,"layout certificate byte limit");bytes+=text.size();}
        r.fragments.push_back(std::move(ev));
    }return r;
}
template<Axis A> bool replay(const Sequence<A>& s,Dim width,const Layout& a,const LayoutEvidence& e,FlowPolicy p={},Limits l={},lp::Limits pl={}){
    try{
        if(!verify_layout(s,width,a,p,l)||a.fragments.size()!=e.fragments.size())return false;
        std::size_t bytes=0;
        for(std::size_t i=0;i<a.fragments.size();++i){
            for(auto& text:e.fragments[i].fsp){bounded(text.size()<=l.bytes-bytes,"layout certificate byte limit");bytes+=text.size();}
            auto& f=a.fragments[i];if(!replay(f.atoms,A,f.witness,e.fragments[i],p.packing,l,pl))return false;
        }return true;
    }catch(const std::exception&){return false;}
}
}
