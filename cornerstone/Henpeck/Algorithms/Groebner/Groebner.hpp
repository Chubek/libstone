#pragma once
#include <libproof/LibProof.hpp>
#include <deque>
#include <numeric>

namespace Henpeck::Groebner {
namespace fp = Firestone::proof;
using Int=fp::Integer;
using fp::Budget;
using fp::Limits;

class Rational{
    Int numerator_,denominator_{1};
    Rational(Int n,Int d):numerator_(std::move(n)),denominator_(std::move(d)){}
public:
    Rational()=default;
    explicit Rational(Int n):numerator_(std::move(n)){}
    static Rational make(Int n,Int d,Budget& b){
        fp::require(!d.is_zero(),"zero rational denominator");
        fp::checked_integer(n,b);fp::checked_integer(d,b);
        if(d.sign()<0){n=-n;d=-d;}
        auto g=fp::gcd(n,d,b);return Rational(n/g,d/g);
    }
    const Int& numerator()const{return numerator_;}
    const Int& denominator()const{return denominator_;}
    bool zero()const{return numerator_.is_zero();}
    Rational negate()const{return Rational(-numerator_,denominator_);}
    friend bool operator==(const Rational& a,const Rational& c){return a.numerator_==c.numerator_&&a.denominator_==c.denominator_;}
    friend bool operator!=(const Rational& a,const Rational& c){return !(a==c);}
};
inline Rational plus(const Rational& a,const Rational& c,Budget& b){
    auto d=fp::gcd(a.denominator(),c.denominator(),b);
    auto l=a.denominator()/d,r=c.denominator()/d;
    auto n=fp::checked_integer(fp::bounded_product(a.numerator(),r,b)+fp::bounded_product(c.numerator(),l,b),b);
    return Rational::make(std::move(n),fp::bounded_product(a.denominator(),r,b),b);
}
inline Rational times(const Rational& a,const Rational& c,Budget& b){
    auto g1=fp::gcd(a.numerator(),c.denominator(),b),g2=fp::gcd(c.numerator(),a.denominator(),b);
    return Rational::make(fp::bounded_product(a.numerator()/g1,c.numerator()/g2,b),
                          fp::bounded_product(a.denominator()/g2,c.denominator()/g1,b),b);
}
inline Rational divide(const Rational& a,const Rational& c,Budget& b){
    fp::require(!c.zero(),"rational division by zero");
    return times(a,Rational::make(c.denominator(),c.numerator(),b),b);
}

enum class Order{ Lex, GrLex, GrevLex };
struct Ring{
    std::size_t variables=1;
    Order order=Order::GrevLex;
    unsigned degree_limit=65535;
    friend bool operator==(const Ring& x,const Ring& y){return x.variables==y.variables&&x.order==y.order&&x.degree_limit==y.degree_limit;}
};
using Monomial=std::vector<unsigned>;
inline void validate(const Ring& r){
    fp::require(r.variables>0&&r.variables<=32,"polynomial ring supports 1..32 variables");
    fp::require(r.order==Order::Lex||r.order==Order::GrLex||r.order==Order::GrevLex,"unknown monomial order");
    fp::require(r.degree_limit>0&&r.degree_limit<=1000000,"invalid degree limit");
}
inline std::uint64_t degree(const Monomial& a){return std::accumulate(a.begin(),a.end(),std::uint64_t(0));}
inline void validate(const Ring& r,const Monomial& m,Budget& b){
    b.tick();fp::require(m.size()==r.variables,"monomial arity mismatch");
    fp::bounded(degree(m)<=r.degree_limit,"monomial degree limit");
}
inline bool less(const Ring& r,const Monomial& a,const Monomial& c){
    // Variables x0 > x1 > ... . Each order is admissible and well-founded.
    fp::require(a.size()==r.variables&&c.size()==r.variables,"monomial order arity mismatch");
    if(r.order==Order::Lex)return a<c;
    auto da=degree(a),dc=degree(c);if(da!=dc)return da<dc;
    if(r.order==Order::GrLex)return a<c;
    for(std::size_t i=a.size();i>0;--i)if(a[i-1]!=c[i-1])return a[i-1]>c[i-1];
    return false;
}
inline bool divides(const Monomial& a,const Monomial& c){
    if(a.size()!=c.size())return false;
    for(std::size_t i=0;i<a.size();++i)if(a[i]>c[i])return false;
    return true;
}
inline Monomial mul(const Ring& r,const Monomial& a,const Monomial& c,Budget& b){
    validate(r,a,b);validate(r,c,b);
    Monomial ans;ans.reserve(r.variables);
    for(std::size_t i=0;i<r.variables;++i){
        auto sum=std::uint64_t(a[i])+c[i];
        fp::bounded(sum<=r.degree_limit,"monomial exponent limit");ans.push_back(static_cast<unsigned>(sum));
    }validate(r,ans,b);return ans;
}
inline Monomial quotient(const Ring& r,const Monomial& a,const Monomial& c,Budget& b){
    validate(r,a,b);validate(r,c,b);fp::require(divides(c,a),"monomial is not divisible");
    auto q=a;for(std::size_t i=0;i<q.size();++i)q[i]-=c[i];return q;
}
inline Monomial lcm(const Ring& r,const Monomial& a,const Monomial& c,Budget& b){
    validate(r,a,b);validate(r,c,b);Monomial m=a;
    for(std::size_t i=0;i<m.size();++i)m[i]=std::max(a[i],c[i]);
    validate(r,m,b);return m;
}

struct Polynomial{
    // Storage is canonical lexicographic map; leading term uses ring order.
    std::map<Monomial,Rational> terms;
    bool zero()const{return terms.empty();}
    friend bool operator==(const Polynomial& a,const Polynomial& c){return a.terms==c.terms;}
    friend bool operator!=(const Polynomial& a,const Polynomial& c){return !(a==c);}
};
inline std::size_t storage(const Polynomial& p,Budget& b){
    std::size_t used=0;fp::bounded(p.terms.size()<=b.limits().nodes,"polynomial terms limit");
    for(const auto& term:p.terms){
        b.tick();fp::checked_integer(term.second.numerator(),b);fp::checked_integer(term.second.denominator(),b);
        auto n=128+term.first.size()*sizeof(unsigned)+(term.second.numerator().bit_length()+7)/8+(term.second.denominator().bit_length()+7)/8;
        fp::bounded(n<=b.limits().bytes-used,"polynomial byte limit");used+=n;
    }return used;
}
inline void validate(const Ring& r,const Polynomial& p,Budget& b){
    validate(r);(void)storage(p,b);
    for(const auto& t:p.terms){validate(r,t.first,b);fp::require(!t.second.zero(),"explicit zero polynomial coefficient");}
}
inline void accumulate(const Ring& r,Polynomial& p,Monomial m,Rational c,Budget& b){
    validate(r,m,b);fp::checked_integer(c.numerator(),b);fp::checked_integer(c.denominator(),b);
    if(c.zero())return;
    auto i=p.terms.find(m);
    if(i==p.terms.end()){fp::bounded(p.terms.size()<b.limits().nodes,"polynomial term limit");p.terms.emplace(std::move(m),std::move(c));}
    else{
        auto value=plus(i->second,c,b);
        if(value.zero())p.terms.erase(i);else i->second=std::move(value);
    }
}
inline Polynomial term(const Ring& r,Monomial m,Rational c,Budget& b){Polynomial p;accumulate(r,p,std::move(m),std::move(c),b);return p;}
inline Polynomial constant(const Ring& r,Rational c,Budget& b){validate(r);return term(r,Monomial(r.variables,0),std::move(c),b);}
inline Polynomial variable(const Ring& r,std::size_t v,Budget& b){
    validate(r);fp::require(v<r.variables,"variable outside polynomial ring");
    Monomial m(r.variables,0);m[v]=1;return term(r,std::move(m),Rational(Int(1)),b);
}
inline Polynomial sum(const Ring& r,Polynomial a,const Polynomial& c,Budget& b){
    validate(r,a,b);validate(r,c,b);
    for(const auto& v:c.terms)accumulate(r,a,v.first,v.second,b);
    (void)storage(a,b);return a;
}
inline Polynomial scale(const Ring& r,const Polynomial& a,const Monomial& m,const Rational& c,Budget& b){
    validate(r,a,b);validate(r,m,b);Polynomial p;
    for(const auto& v:a.terms)accumulate(r,p,mul(r,v.first,m,b),times(v.second,c,b),b);
    (void)storage(p,b);return p;
}
inline Polynomial subtract(const Ring& r,Polynomial a,const Polynomial& c,Budget& b){
    validate(r,a,b);validate(r,c,b);
    for(const auto& v:c.terms)accumulate(r,a,v.first,v.second.negate(),b);
    (void)storage(a,b);return a;
}
inline Polynomial product(const Ring& r,const Polynomial& a,const Polynomial& c,Budget& b){
    validate(r,a,b);validate(r,c,b);Polynomial p;
    for(const auto& x:a.terms)for(const auto& y:c.terms){
        b.tick();accumulate(r,p,mul(r,x.first,y.first,b),times(x.second,y.second,b),b);
    }
    (void)storage(p,b);return p;
}
using Leading=std::pair<Monomial,Rational>;
inline Leading leading(const Ring& r,const Polynomial& a,Budget& b){
    fp::require(!a.zero(),"zero polynomial has no leading monomial");
    auto it=a.terms.begin();for(auto p=a.terms.begin();p!=a.terms.end();++p){
        b.tick();if(less(r,it->first,p->first))it=p;
    }return {it->first,it->second};
}

inline void bound_polynomials(const std::vector<Polynomial>& ps,Budget& b,std::size_t used=0){
    fp::bounded(ps.size()<=256&&ps.size()<=b.limits().nodes&&used<=b.limits().bytes,"polynomial vector limit");
    for(const auto& p:ps){
        b.tick();auto n=storage(p,b);
        fp::bounded(n<=b.limits().bytes-used,"polynomial vector byte limit");used+=n;
    }
}
struct Division{
    Polynomial remainder;
    std::vector<Polynomial> quotients;
};
// Standard ordered multivariate division: move irreducible leading terms to
// the remainder, and reduce the current leading term using a dividing LM.
// Separate replay checks identities rather than trusting this routine.
inline Division reduce(const Ring& r,Polynomial p,const std::vector<Polynomial>& basis,Budget& b){
    validate(r,p,b);fp::bounded(basis.size()<=256&&basis.size()<=b.limits().nodes,"basis count limit");
    std::vector<Leading> leads;leads.reserve(basis.size());
    for(const auto& g:basis){validate(r,g,b);leads.push_back(leading(r,g,b));}
    Division output{{},std::vector<Polynomial>(basis.size())};
    while(!p.zero()){
        b.tick();auto lm=leading(r,p,b);bool did=false;
        for(std::size_t i=0;i<basis.size();++i){
            b.tick();if(!divides(leads[i].first,lm.first))continue;
            auto m=quotient(r,lm.first,leads[i].first,b);auto c=divide(lm.second,leads[i].second,b);
            auto lower=scale(r,basis[i],m,c,b);p=subtract(r,std::move(p),lower,b);
            accumulate(r,output.quotients[i],std::move(m),std::move(c),b);
            fp::require(p.zero()||less(r,leading(r,p,b).first,lm.first),"polynomial reduction did not decrease");
            did=true;break;
        }
        if(!did){accumulate(r,output.remainder,lm.first,lm.second,b);p.terms.erase(lm.first);}
        bound_polynomials(output.quotients,b,storage(output.remainder,b));
    }return output;
}
inline bool irreducible(const Ring& r,const Polynomial& remainder,const std::vector<Polynomial>& basis,Budget& b){
    validate(r,remainder,b);
    for(const auto& g:basis){
        validate(r,g,b);auto l=leading(r,g,b);
        for(const auto& t:remainder.terms){b.tick();if(divides(l.first,t.first))return false;}
    }return true;
}
inline bool verify_division(const Ring& r,const Polynomial& original,const std::vector<Polynomial>& basis,const Division& proof,Budget& b){
    if(basis.size()!=proof.quotients.size())return false;
    validate(r,original,b);validate(r,proof.remainder,b);
    bound_polynomials(proof.quotients,b,storage(proof.remainder,b));
    auto total=proof.remainder;
    // A standard representation cannot use terms above the original leading
    // monomial. Checking the bound separately is essential for Buchberger's
    // criterion: an arbitrary ideal representation of S(g,h) is trivial and
    // would not establish a Gröbner basis.
    auto standard=[&](const Polynomial& part){
        return part.zero()||(!original.zero()&&!less(r,leading(r,original,b).first,leading(r,part,b).first));
    };
    if(!standard(total))return false;
    for(std::size_t i=0;i<basis.size();++i){
        auto part=product(r,basis[i],proof.quotients[i],b);
        if(!standard(part))return false;
        total=sum(r,std::move(total),part,b);
    }
    return total==original&&irreducible(r,proof.remainder,basis,b);
}

struct SPair{
    Polynomial difference;
    Monomial left_monomial,right_monomial;
    Rational left_scalar,right_scalar;
};
inline SPair s_polynomial(const Ring& r,const Polynomial& a,const Polynomial& c,Budget& b){
    auto x=leading(r,a,b),y=leading(r,c,b);auto m=lcm(r,x.first,y.first,b);
    auto u=quotient(r,m,x.first,b),v=quotient(r,m,y.first,b);
    auto k=divide(Rational(Int(1)),x.second,b),q=divide(Rational(Int(1)),y.second,b);
    auto diff=subtract(r,scale(r,a,u,k,b),scale(r,c,v,q,b),b);
    return {std::move(diff),std::move(u),std::move(v),std::move(k),std::move(q)};
}

struct Entry{
    Polynomial polynomial;
    std::vector<Polynomial> representation; // polynomial = sum repr_i*input_i
};
struct Certificate{
    Ring ring;
    std::vector<Polynomial> inputs;
    std::vector<Entry> basis;
};
inline std::vector<Polynomial> polynomials(const std::vector<Entry>& entries){
    std::vector<Polynomial> out;out.reserve(entries.size());for(const auto& e:entries)out.push_back(e.polynomial);return out;
}
inline void validate_generators(const Ring& r,const std::vector<Polynomial>& inputs,Budget& b){
    validate(r);fp::bounded(inputs.size()<=64&&inputs.size()<=b.limits().nodes,"generator count limit");
    std::size_t used=0;
    for(const auto& p:inputs){validate(r,p,b);auto n=storage(p,b);fp::bounded(n<=b.limits().bytes-used,"generator byte limit");used+=n;}
}
inline bool identity(const Ring& r,const Polynomial& original,const std::vector<Polynomial>& inputs,
                     const std::vector<Polynomial>& coefficients,Budget& b){
    if(inputs.size()!=coefficients.size())return false;
    validate(r,original,b);
    Polynomial total;
    for(std::size_t i=0;i<inputs.size();++i)total=sum(r,std::move(total),product(r,inputs[i],coefficients[i],b),b);
    return total==original;
}
inline std::vector<Polynomial> combine(const Ring& r,const std::vector<Entry>& basis,
                                       const std::vector<Polynomial>& quotients,std::size_t n,Budget& b){
    fp::require(basis.size()==quotients.size(),"basis quotient dimension");
    std::vector<Polynomial> coefficients(n);
    for(std::size_t i=0;i<basis.size();++i){
        fp::require(basis[i].representation.size()==n,"basis representation dimension");
        for(std::size_t j=0;j<n;++j)coefficients[j]=sum(r,std::move(coefficients[j]),product(r,quotients[i],basis[i].representation[j],b),b);
        bound_polynomials(coefficients,b);
    }return coefficients;
}
inline void monic(const Ring& r,Entry& e,Budget& b){
    auto k=divide(Rational(Int(1)),leading(r,e.polynomial,b).second,b);Monomial m(r.variables,0);
    e.polynomial=scale(r,e.polynomial,m,k,b);for(auto& p:e.representation)p=scale(r,p,m,k,b);
}
inline void bound_entries(const std::vector<Entry>& entries,Budget& b){
    fp::bounded(entries.size()<=256&&entries.size()<=b.limits().nodes,"basis count limit");
    std::size_t bytes=0;
    for(const auto& e:entries){
        b.tick();fp::bounded(e.representation.size()<=64&&e.representation.size()<=b.limits().nodes,"representation dimension limit");
        auto n=storage(e.polynomial,b);fp::bounded(n<=b.limits().bytes-bytes,"basis byte limit");bytes+=n;
        for(const auto& p:e.representation){b.tick();n=storage(p,b);fp::bounded(n<=b.limits().bytes-bytes,"representation byte limit");bytes+=n;}
    }
}
// Independent basis checker: verify every basis polynomial's original-input
// identity, every original's zero reduction, and every S-pair's zero
// reduction. The last condition is Buchberger's criterion. There is no
// reliance on generator order, success flags, or an external CAS oracle.
inline bool verify_basis_budget(const Ring& r,const std::vector<Polynomial>& inputs,const Certificate& proof,Budget& b){
    validate_generators(r,inputs,b);
    if(!(r==proof.ring)||inputs!=proof.inputs)return false;
    bound_entries(proof.basis,b);
    for(const auto& e:proof.basis){
        if(e.polynomial.zero()||!identity(r,e.polynomial,inputs,e.representation,b))return false;
    }
    auto basis=polynomials(proof.basis);
    for(const auto& in:inputs){
        auto d=reduce(r,in,basis,b);
        if(!d.remainder.zero()||!verify_division(r,in,basis,d,b))return false;
    }
    for(std::size_t i=0;i<basis.size();++i)for(std::size_t j=0;j<i;++j){
        auto s=s_polynomial(r,basis[i],basis[j],b).difference;
        auto pair_lcm=lcm(r,leading(r,basis[i],b).first,leading(r,basis[j],b).first,b);
        if(!s.zero()&&!less(r,leading(r,s,b).first,pair_lcm))return false;
        auto d=reduce(r,s,basis,b);
        if(!d.remainder.zero()||!verify_division(r,s,basis,d,b))return false;
    }
    return true;
}
inline bool verify_basis(const Ring& r,const std::vector<Polynomial>& inputs,const Certificate& proof,Limits l={}){
    try{Budget b(l);return verify_basis_budget(r,inputs,proof,b);}catch(const fp::Error&){return false;}
}
struct BasisResult{
    fp::Status status=fp::Status::Unknown;
    std::optional<Certificate> certificate;
    std::string diagnostic;
};
inline BasisResult buchberger(const Ring& r,const std::vector<Polynomial>& inputs,Limits l={}){
    try{
        Budget b(l);validate_generators(r,inputs,b);Certificate cert{r,inputs,{}};
        for(std::size_t i=0;i<inputs.size();++i){
            if(inputs[i].zero())continue;
            Entry entry{inputs[i],std::vector<Polynomial>(inputs.size())};
            entry.representation[i]=constant(r,Rational(Int(1)),b);
            monic(r,entry,b);cert.basis.push_back(std::move(entry));
        }
        bound_entries(cert.basis,b);
        std::deque<std::pair<std::size_t,std::size_t>> queue;
        auto enqueue=[&](std::size_t i){
            for(std::size_t j=0;j<i;++j){b.tick();fp::bounded(queue.size()<l.assignments,"critical pair limit");queue.emplace_back(i,j);}
        };
        for(std::size_t i=0;i<cert.basis.size();++i)enqueue(i);
        while(!queue.empty()){
            b.tick();auto ij=queue.front();queue.pop_front();auto i=ij.first,j=ij.second;
            const auto& left=cert.basis[i];const auto& right=cert.basis[j];
            auto s=s_polynomial(r,left.polynomial,right.polynomial,b);
            if(s.difference.zero())continue;
            auto div=reduce(r,s.difference,polynomials(cert.basis),b);
            if(div.remainder.zero())continue;
            auto contribution=combine(r,cert.basis,div.quotients,inputs.size(),b);
            Entry fresh{std::move(div.remainder),std::vector<Polynomial>(inputs.size())};
            for(std::size_t k=0;k<inputs.size();++k){
                auto a=scale(r,left.representation[k],s.left_monomial,s.left_scalar,b);
                auto c=scale(r,right.representation[k],s.right_monomial,s.right_scalar,b);
                fresh.representation[k]=subtract(r,subtract(r,std::move(a),c,b),contribution[k],b);
            }
            monic(r,fresh,b);fp::bounded(cert.basis.size()<256&&cert.basis.size()<l.nodes,"basis count limit");
            const auto index=cert.basis.size();cert.basis.push_back(std::move(fresh));
            bound_entries(cert.basis,b);enqueue(index);
        }
        if(!verify_basis_budget(r,inputs,cert,b))return {fp::Status::Error,{},"Buchberger output failed replay"};
        return {fp::Status::Checked,std::move(cert),"Buchberger basis and input identities replayed"};
    }catch(const fp::Error& e){return {e.status()==fp::Status::ResourceLimit?fp::Status::Unknown:e.status(),{},e.what()};}
}

// Produce the unique reduced monic basis for the selected monomial order,
// with original-generator identities intact. Leading terms of a minimal
// basis are not divisible by each other, so division by other retained
// elements reduces only the tail. Independent basis replay is still required.
inline BasisResult reduce_basis(const Ring& r,const std::vector<Polynomial>& inputs,
                                const Certificate& original,Limits l={}){
    try{
        Budget b(l);
        if(!verify_basis_budget(r,inputs,original,b))return {fp::Status::Error,{},"source basis failed replay"};
        Certificate result{r,inputs,{}};
        auto all=polynomials(original.basis);
        std::vector<Leading> leads;for(const auto& g:all)leads.push_back(leading(r,g,b));
        for(std::size_t i=0;i<all.size();++i){
            bool redundant=false;
            for(std::size_t j=0;j<all.size();++j){
                b.tick();if(i!=j&&divides(leads[j].first,leads[i].first)&&
                   (leads[j].first!=leads[i].first||j<i)){redundant=true;break;}
            }
            if(!redundant)result.basis.push_back(original.basis[i]);
        }
        // Every tail is reduced against the other elements of the unchanged
        // minimal basis. The leading monomials remain fixed throughout.
        auto retained=result.basis;
        for(std::size_t i=0;i<retained.size();++i){
            std::vector<Entry> others;for(std::size_t j=0;j<retained.size();++j)if(i!=j)others.push_back(retained[j]);
            auto d=reduce(r,retained[i].polynomial,polynomials(others),b);
            auto combination=combine(r,others,d.quotients,inputs.size(),b);
            Entry reduced{std::move(d.remainder),retained[i].representation};
            fp::require(!reduced.polynomial.zero()&&leading(r,reduced.polynomial,b).first==leading(r,retained[i].polynomial,b).first,"minimal basis leading monomial changed");
            for(std::size_t k=0;k<inputs.size();++k)reduced.representation[k]=subtract(r,std::move(reduced.representation[k]),combination[k],b);
            monic(r,reduced,b);result.basis[i]=std::move(reduced);
        }
        std::sort(result.basis.begin(),result.basis.end(),[&](const Entry& a,const Entry& c){
            b.tick();return less(r,leading(r,a.polynomial,b).first,leading(r,c.polynomial,b).first);
        });
        if(!verify_basis_budget(r,inputs,result,b))return {fp::Status::Error,{},"reduced basis failed replay"};
        for(std::size_t i=0;i<result.basis.size();++i){
            std::vector<Polynomial> others;for(std::size_t j=0;j<result.basis.size();++j)if(i!=j)others.push_back(result.basis[j].polynomial);
            if(!irreducible(r,result.basis[i].polynomial,others,b)||leading(r,result.basis[i].polynomial,b).second!=Rational(Int(1)))
                return {fp::Status::Error,{},"basis is not reduced and monic"};
        }
        return {fp::Status::Checked,std::move(result),"reduced monic basis replayed"};
    }catch(const fp::Error& e){return {e.status()==fp::Status::ResourceLimit?fp::Status::Unknown:e.status(),{},e.what()};}
}

struct Membership{
    fp::Status status=fp::Status::Unknown;
    bool member=false;
    Polynomial remainder;
    std::vector<Polynomial> combination; // query - remainder = sum combo*input
    std::string diagnostic;
};
inline bool verify_membership(const Ring& r,const std::vector<Polynomial>& inputs,const Polynomial& query,
                              const Certificate& basis,const Membership& proof,Limits l={}){
    try{
        Budget b(l);validate_generators(r,inputs,b);validate(r,query,b);validate(r,proof.remainder,b);
        if(proof.status!=fp::Status::Checked||proof.member!=proof.remainder.zero())return false;
        if(!identity(r,subtract(r,query,proof.remainder,b),inputs,proof.combination,b))return false;
        // A zero remainder + explicit combination proves membership by itself.
        // For nonmembership we must additionally prove that this truly is a
        // normal form modulo a verified Gröbner basis of the exact input ideal.
        return proof.member||(verify_basis_budget(r,inputs,basis,b)&&irreducible(r,proof.remainder,polynomials(basis.basis),b));
    }catch(const fp::Error&){return false;}
}
inline Membership membership(const Ring& r,const std::vector<Polynomial>& inputs,const Polynomial& query,const Certificate& cert,Limits l={}){
    try{
        Budget b(l);
        if(!verify_basis_budget(r,inputs,cert,b))return {fp::Status::Error,false,{},{},"basis failed independent replay"};
        auto d=reduce(r,query,polynomials(cert.basis),b);
        auto c=combine(r,cert.basis,d.quotients,inputs.size(),b);
        bool in=d.remainder.zero();
        auto exact=identity(r,subtract(r,query,d.remainder,b),inputs,c,b);
        if(!exact||!irreducible(r,d.remainder,polynomials(cert.basis),b))return {fp::Status::Error,false,{},{},"membership identity replay failed"};
        return {fp::Status::Checked,in,std::move(d.remainder),std::move(c),in?"ideal-membership identity checked":"nonzero normal form over checked basis"};
    }catch(const fp::Error& e){return {e.status()==fp::Status::ResourceLimit?fp::Status::Unknown:e.status(),false,{},{},e.what()};}
}
} // namespace Henpeck::Groebner
