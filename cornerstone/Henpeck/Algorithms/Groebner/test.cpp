#include "Groebner.hpp"
#include <iostream>
#include <random>
using namespace Henpeck::Groebner;
static unsigned checks=0;
static void check(bool yes,const char* why){++checks;if(!yes)throw std::runtime_error(why);}
int main(){
    Ring r{2,Order::Lex,65535};Budget b;
    auto x=variable(r,0,b),y=variable(r,1,b);
    auto one=constant(r,Rational(Int(1)),b);
    auto m=[&](const Polynomial& a,const Polynomial& c){return product(r,a,c,b);};
    auto sub=[&](const Polynomial& a,const Polynomial& c){return subtract(r,a,c,b);};
    auto f=sub(m(x,y),one),g=sub(m(y,y),x);
    std::vector<Polynomial> inputs{f,g};
    auto result=buchberger(r,inputs);check(result.status==fp::Status::Checked,"basis result");
    auto basis=*result.certificate;check(verify_basis(r,inputs,basis),"basis certificate replay");
    check(basis.basis.size()>inputs.size(),"Buchberger generated nontrivial S-polynomial");
    auto reduced=reduce_basis(r,inputs,basis);check(reduced.certificate.has_value()&&verify_basis(r,inputs,*reduced.certificate),"reduced basis replay");
    auto reversed=buchberger(r,{g,f});
    check(reversed.certificate.has_value(),"reversed generator order");
    auto canonical=reduce_basis(r,{g,f},*reversed.certificate);
    check(canonical.certificate&&polynomials(canonical.certificate->basis)==polynomials(reduced.certificate->basis),"canonical reduced basis independent of generator order");
    auto query=sub(m(m(y,y),y),one);
    auto yes=membership(r,inputs,query,basis);
    check(yes.member&&verify_membership(r,inputs,query,basis,yes),"y^3-1 ideal member");
    auto no=membership(r,inputs,y,basis);
    check(no.status==fp::Status::Checked&&!no.member&&verify_membership(r,inputs,y,basis,no),"nonmember");
    auto forged=yes;forged.combination.assign(inputs.size(),{});
    check(!verify_membership(r,inputs,query,basis,forged),"reject forged identity");
    auto bad=basis;bad.basis[0].representation.assign(inputs.size(),{});
    check(!verify_basis(r,inputs,bad),"reject forged basis");
    bad=basis;bad.basis.resize(1);check(!verify_basis(r,inputs,bad),"reject incomplete basis");
    bad=basis;bad.basis.clear();check(!verify_membership(r,inputs,y,bad,no),"nonmembership requires certified basis");
    // A purported reduction using canceling terms above the source's leading
    // monomial is an algebraic identity but NOT a standard representation.
    Division bogus{one,{x,scale(r,x,Monomial(r.variables,0),Rational(Int(-1)),b)}};
    check(!verify_division(r,one,{x,x},bogus,b),"reject nonstandard reduction identity");
    auto half=Rational::make(Int(2),Int(-4),b);check(half.numerator()==Int(-1)&&half.denominator()==Int(2),"normalized rational");
    auto z=plus(half,Rational::make(Int(1),Int(2),b),b);check(z.zero()&&z.denominator()==Int(1),"canonical zero rational");
    auto big=Int("10000000000000000000000000000000000000000");
    auto huge=Rational::make(big,Int(3),b);
    check(times(huge,Rational::make(Int(3),big,b),b)==Rational(Int(1)),"arbitrary precision rational cancellation");
    // Unit ideal and zero ideal; no false nonmembership from empty basis.
    auto unit=buchberger(r,{x,sub(x,one)});check(unit.certificate.has_value(),"unit ideal basis");
    check(membership(r,{x,sub(x,one)},one,*unit.certificate).member,"1 in inconsistent ideal");
    auto empty=buchberger(r,{});check(empty.certificate&&empty.certificate->basis.empty(),"empty ideal basis");
    check(membership(r,{},Polynomial{},*empty.certificate).member&&!membership(r,{},one,*empty.certificate).member,"zero vs nonzero empty ideal");
    // Differential membership: ideal of x=a, y=b has evaluation at (a,b)
    // as its exact quotient. Build random rational quadratics.
    std::mt19937 gen(229);
    for(auto order:{Order::Lex,Order::GrLex,Order::GrevLex}){
        Ring q{2,order,65535};
        for(int iter=0;iter<24;++iter){
            Budget work;auto a=int(gen()%7)-3,c=int(gen()%7)-3;
            auto xi=variable(q,0,work),yi=variable(q,1,work);
            auto p=subtract(q,xi,constant(q,Rational(Int(a)),work),work);
            auto v=subtract(q,yi,constant(q,Rational(Int(c)),work),work);
            auto basis_result=buchberger(q,{p,v});check(basis_result.certificate.has_value(),"point ideal basis");
            Polynomial h;
            Rational value;
            for(unsigned i=0;i<=2;++i)for(unsigned j=0;j<=2-i;++j){
                auto coef=Rational::make(Int(int(gen()%11)-5),Int(1+gen()%4),work);
                accumulate(q,h,{i,j},coef,work);Int pow(1);
                for(unsigned k=0;k<i;++k)pow*=Int(a);
                for(unsigned k=0;k<j;++k)pow*=Int(c);
                value=plus(value,times(coef,Rational(pow),work),work);
            }
            auto member=membership(q,{p,v},h,*basis_result.certificate);
            check(member.status==fp::Status::Checked&&member.member==value.zero(),"point ideal differential");
            check(verify_membership(q,{p,v},h,*basis_result.certificate,member),"differential identity replay");
            if(!value.zero())check(member.remainder==constant(q,value,work),"point ideal normal form");
            auto in=subtract(q,h,constant(q,value,work),work);
            auto must=membership(q,{p,v},in,*basis_result.certificate);
            check(must.member&&verify_membership(q,{p,v},in,*basis_result.certificate,must),"constructed member");
        }
    }
    Limits tiny;tiny.assignments=0;check(buchberger(r,inputs,tiny).status==fp::Status::Unknown,"pair exhaustion unknown");
    Limits bits;bits.bits=2;check(buchberger(r,{constant(r,Rational(big),b)},bits).status==fp::Status::Unknown,"bit exhaustion unknown");
    // A reduced polynomial cannot be spuriously marked member by changing a
    // valid nonmember status without also supplying an exact ideal identity.
    auto altered=no;altered.member=true;altered.remainder={};
    check(!verify_membership(r,inputs,y,basis,altered),"false membership rejected");
    std::cout<<checks<<" Groebner checks passed\n";
}
