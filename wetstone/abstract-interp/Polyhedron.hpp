#pragma once
#include <gmpxx.h>
#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <vector>

namespace wetstone::ai::poly {
using Rational=mpq_class;
using Variable=unsigned;
using Form=std::map<Variable,Rational>;
// Strict inequalities are necessary for exact implication checks.
struct Constraint {Form coefficients; Rational rhs=0; bool strict=false;};
struct Budget {
    std::size_t remaining=100000;
    bool spend(){if(!remaining)return false;--remaining;return true;}
};
inline void canonicalize(Rational& r){if(r.get_den()==0)throw std::invalid_argument("zero rational denominator");r.canonicalize();}
inline void normalize(Constraint& c){
    canonicalize(c.rhs);for(auto& [x,v]:c.coefficients)canonicalize(v);
    for(auto it=c.coefficients.begin();it!=c.coefficients.end();)
        if(it->second==0)it=c.coefficients.erase(it);else ++it;
    if(!c.coefficients.empty()){
        Rational scale=c.coefficients.begin()->second;if(scale<0)scale=-scale;
        for(auto& [x,v]:c.coefficients)v/=scale;
        c.rhs/=scale;
    }
}
inline bool contradiction(const Constraint& c){
    return c.coefficients.empty()&&(c.rhs<0||(c.rhs==0&&c.strict));
}
inline Constraint negate(Constraint c){
    canonicalize(c.rhs);for(auto& [x,v]:c.coefficients)canonicalize(v);
    for(auto& [x,v]:c.coefficients)v=-v;
    c.rhs=-c.rhs;c.strict=!c.strict;return c;
}
class Polyhedron {
    std::vector<Constraint> constraints_;
    bool bottom_=false;
public:
    const auto& constraints()const{return constraints_;}
    bool syntactic_bottom()const{return bottom_;}
    static Polyhedron bottom(){Polyhedron p;p.bottom_=true;return p;}
    void add(Constraint c){
        if(bottom_)return;
        normalize(c);
        if(c.coefficients.empty()){if(contradiction(c)){bottom_=true;constraints_.clear();}return;}
        for(auto& old:constraints_)if(old.coefficients==c.coefficients){
            if(c.rhs<old.rhs||(c.rhs==old.rhs&&c.strict))old=std::move(c);
            return;
        }
        constraints_.push_back(std::move(c));
    }
    void equal(Form f,Rational rhs){add({f,rhs,false});for(auto& [x,v]:f)v=-v;add({std::move(f),-rhs,false});}
    std::set<Variable> variables()const{
        std::set<Variable> r;for(const auto& c:constraints_)for(const auto& [x,v]:c.coefficients)r.insert(x);return r;
    }
    Polyhedron meet(const Polyhedron& p)const{
        if(bottom_||p.bottom_)return bottom();
        auto r=*this;for(const auto& c:p.constraints_)r.add(c);return r;
    }
    // Fourier-Motzkin elimination is exact over the rationals, including
    // strict inequalities. nullopt denotes a resource limit, never bottom.
    std::optional<Polyhedron> project(Variable var,Budget& budget)const{
        if(bottom_)return bottom();
        Polyhedron r;std::vector<const Constraint*> positive,negative;
        for(const auto& c:constraints_){
            if(!budget.spend())return {};
            auto it=c.coefficients.find(var);
            if(it==c.coefficients.end())r.add(c);
            else if(it->second>0)positive.push_back(&c);else negative.push_back(&c);
        }
        for(const auto* p:positive)for(const auto* n:negative){
            if(!budget.spend())return {};
            Rational a=-n->coefficients.at(var),b=p->coefficients.at(var);
            Constraint c;c.rhs=a*p->rhs+b*n->rhs;c.strict=p->strict||n->strict;
            for(const auto& [v,k]:p->coefficients)if(v!=var)c.coefficients[v]+=a*k;
            for(const auto& [v,k]:n->coefficients)if(v!=var)c.coefficients[v]+=b*k;
            r.add(std::move(c));if(r.bottom_)return r;
        }
        return r;
    }
    // Choose the next variable by estimated Fourier-Motzkin pair count.
    // The heuristic only changes elimination order, never the meaning of
    // projection. Saturating costs avoid overflow on large constraint sets.
    std::optional<Polyhedron> project_many(std::set<Variable> eliminate,Budget& budget)const{
        auto p=*this;
        while(!eliminate.empty()&&!p.bottom_){
            std::map<Variable,std::pair<std::size_t,std::size_t>> signs;
            for(const auto& c:p.constraints_)for(const auto& [v,k]:c.coefficients){
                if(!budget.spend())return {};
                if(!eliminate.contains(v))continue;
                auto& n=signs[v];if(k>0)++n.first;else ++n.second;
            }
            auto cost=[&](Variable v){
                auto [a,b]=signs[v];
                if(a&&b>std::numeric_limits<std::size_t>::max()/a)return std::numeric_limits<std::size_t>::max();
                return a*b;
            };
            auto chosen=std::min_element(eliminate.begin(),eliminate.end(),[&](auto a,auto b){
                return cost(a)<cost(b);
            });
            auto next=p.project(*chosen,budget);if(!next)return {};
            eliminate.erase(chosen);p=std::move(*next);
        }
        return p;
    }
    std::optional<bool> empty(Budget& budget)const{
        if(bottom_)return true;
        auto p=project_many(variables(),budget);if(!p)return {};return p->bottom_;
    }
    std::optional<bool> entails(const Constraint& c,Budget& budget)const{
        auto p=*this;p.add(negate(c));return p.empty(budget);
    }
    std::optional<bool> subset(const Polyhedron& p,Budget& budget)const{
        if(p.bottom_)return empty(budget);
        for(const auto& c:p.constraints_){auto ans=entails(c,budget);if(!ans||!*ans)return ans;}
        return true;
    }
    // Exact affine assignment, including x := x + y. The fresh variable
    // is an old copy of x, eliminated after adding the assignment equality.
    std::optional<Polyhedron> assign(Variable x,Form expression,Rational offset,Budget& budget)const{
        if(bottom_)return bottom();
        canonicalize(offset);for(auto& [v,k]:expression)canonicalize(k);
        auto used=variables();used.insert(x);for(const auto& [v,k]:expression)used.insert(v);
        Variable fresh=0;while(used.contains(fresh)){if(fresh==std::numeric_limits<Variable>::max())throw std::overflow_error("variable identifiers exhausted");++fresh;}
        Polyhedron r;
        for(auto c:constraints_){auto it=c.coefficients.find(x);if(it!=c.coefficients.end()){c.coefficients[fresh]=it->second;c.coefficients.erase(it);}r.add(std::move(c));}
        Form relation{{x,1}};
        for(const auto& [v,k]:expression)relation[v==x?fresh:v]-=k;
        r.equal(std::move(relation),std::move(offset));return r.project(fresh,budget);
    }
    // Closed convex hull via homogenized extended formulation. For
    // unbounded inputs this returns the closure of the convex hull.
    std::optional<Polyhedron> hull(const Polyhedron& other,Budget& budget)const{
        auto a=empty(budget),b=other.empty(budget);if(!a||!b)return {};
        if(*a)return other;if(*b)return *this;
        auto used=variables();auto v2=other.variables();used.insert(v2.begin(),v2.end());
        auto original=used;
        auto fresh=[&](){Variable v=0;while(used.contains(v)){if(v==std::numeric_limits<Variable>::max())throw std::overflow_error("variable identifiers exhausted");++v;}used.insert(v);return v;};
        Variable lambda=fresh();
        std::map<Variable,Variable> y,z;for(auto v:original){y[v]=fresh();z[v]=fresh();}
        Polyhedron r;r.add({{{lambda,-1}},0,false});r.add({{{lambda,1}},1,false});
        for(const auto& c:constraints_){
            Constraint d;for(const auto& [v,k]:c.coefficients)d.coefficients[y.at(v)]=k;
            d.coefficients[lambda]-=c.rhs;r.add(std::move(d));
        }
        for(const auto& c:other.constraints_){
            Constraint d;for(const auto& [v,k]:c.coefficients)d.coefficients[z.at(v)]=k;
            d.coefficients[lambda]+=c.rhs;d.rhs=c.rhs;r.add(std::move(d));
        }
        for(auto v:original)r.equal({{v,1},{y.at(v),-1},{z.at(v),-1}},0);
        for(auto v:original)used.erase(v);
        return r.project_many(std::move(used),budget);
    }
    // Cousot-Halbwachs constraint widening. Dropping undecided constraints
    // is conservative and ensures finite stabilization.
    Polyhedron widen(const Polyhedron& next,Budget& budget)const{
        auto e=empty(budget);if(e&&*e)return next;
        Polyhedron r;for(const auto& c:constraints_){auto ans=next.entails(c,budget);if(ans&&*ans)r.add(c);}
        return r;
    }
};
}
