#include "Presburger.hpp"
#include <iostream>
#include <random>
using namespace Henpeck::Presburger;
static unsigned checks=0;
static void check(bool yes,const char* why){++checks;if(!yes)throw std::runtime_error(why);}
int main(){
    Budget b;
    auto x=Linear::variable(0),y=Linear::variable(1);
    auto eq=[&](Linear a,Int n){a.constant-=n;return Formula::equal(a,b);};
    auto even=Formula::divides(Int(2),x,b);
    auto f=Formula::join(Kind::And,{Formula::equal(add(x,scale(y,Int(-1),b),b),b),even});
    auto e=eliminate(f,0);
    check(e.status==fp::Status::Checked&&verify(f,0,false,*e.certificate),"projection parity replay");
    for(int i=-20;i<=20;++i){Budget c;check(evaluate(e.certificate->output,{{1,Int(i)}},c)==(i%2==0),"projection parity");}
    auto tampered=*e.certificate;tampered.period+=Int(1);check(!verify(f,0,false,tampered),"period forgery");
    tampered=*e.certificate;tampered.output=Formula::truth(true);check(!verify(f,0,false,tampered),"output forgery");
    auto solved=witness(f,0,{{1,Int(-12)}});check(solved.value&&*solved.value==Int(-12),"negative witness");
    check(witness(f,0,{{1,Int(3)}}).status==fp::Status::Counterexample,"no odd witness");
    // Huge values do not need bounded-domain search.
    auto big=Int("1000000000000000000000000000000000");
    auto w=witness(eq(scale(x,Int(3),b),big*Int(3)),0,{});
    check(w.value&&*w.value==big,"arbitrary precision unbounded witness");
    auto impossible=eq(scale(x,Int(2),b),Int(1));
    auto no=eliminate(impossible,0);check(no.certificate&&no.certificate->output.kind()==Kind::False,"2x=1");
    // For every y exists x, 2x=y or 2x=y+1.
    auto odd=Formula::equal(add(add(scale(x,Int(2),b),scale(y,Int(-1),b),b),Linear::value(Int(-1)),b),b);
    auto cover=Formula::join(Kind::Or,{Formula::equal(add(scale(x,Int(2),b),scale(y,Int(-1),b),b),b),odd});
    auto all=eliminate_prefix(cover,{{0,false},{1,true}});
    check(all.status==fp::Status::Checked&&verify_prefix(cover,{{0,false},{1,true}},all)&&all.output.kind()==Kind::True,"forall-exists parity");
    auto negall=eliminate_prefix(f,{{0,false},{1,true}});check(negall.status==fp::Status::Checked&&negall.output.kind()==Kind::False,"false forall-exists parity");
    // Differential test arbitrary Boolean combinations with a finite guard.
    // The guard is part of the formula; brute force then is an exact oracle.
    std::mt19937 rng(2912);
    auto lower=Formula::le(add(scale(x,Int(-1),b),Linear::value(Int(-8)),b),b);
    auto upper=Formula::le(add(x,Linear::value(Int(-8)),b),b);
    for(int iter=0;iter<100;++iter){
        Budget local;auto atom=[&]{
            int a=int(rng()%5)-2,c=int(rng()%5)-2,n=int(rng()%11)-5;
            auto t=add(add(scale(x,Int(a),local),scale(y,Int(c),local),local),Linear::value(Int(n)),local);
            return rng()%2?Formula::le(t,local):Formula::divides(Int(2+rng()%3),t,local);
        };
        auto r=Formula::join(Kind::And,{lower,upper,Formula::join(Kind::Or,{atom(),Formula::negate(atom())}),atom()});
        auto proj=eliminate(r,0);check(proj.status==fp::Status::Checked&&verify(r,0,false,*proj.certificate),"differential elimination replay");
        for(int yi=-4;yi<=4;++yi){
            bool expected=false;for(int xi=-8;xi<=8;++xi){Budget c;expected|=evaluate(r,{{0,Int(xi)},{1,Int(yi)}},c);}
            Budget c;auto result=evaluate(proj.certificate->output,{{1,Int(yi)}},c);
            check(result==expected,"differential formula semantics");
            auto wit=witness(r,0,{{1,Int(yi)}});check(bool(wit.value)==expected,"differential witness");
            if(wit.value){Budget z;check(evaluate(r,{{0,*wit.value},{1,Int(yi)}},z),"returned valid witness");}
        }
    }
    Limits tiny;tiny.assignments=2;
    auto wide=Formula::divides(Int(100),x,b);check(eliminate(wide,0,false,tiny).status==fp::Status::Unknown,"period exhaustion is unknown");
    // HOL proof requiring a signed equality combination; rational relaxation
    // of x+y=0, x-y=1 is feasible, but integer residue is impossible.
    fp::Theory t;auto a=fp::Term::free("a",fp::Type::integer()),c=fp::Term::free("c",fp::Type::integer());
    fp::Judgment j{{fp::equal(fp::binary(fp::Op::Add,a,c),fp::integer(0)),
                    fp::equal(fp::binary(fp::Op::Sub,a,c),fp::integer(1))},fp::Term::truth(false)};
    auto cert=fp::run_tactic(tactic(),t,j);check(cert.has_value(),"HOL divisibility certificate");
    check(bool(fp::Kernel().check(t,*cert)),"HOL independent replay");
    cert->nodes[0].weights.assign(cert->nodes[0].weights.size(),Int(0));check(!fp::Kernel().check(t,*cert),"forged divisibility rejected");
    std::cout<<checks<<" Presburger checks passed\n";
}
