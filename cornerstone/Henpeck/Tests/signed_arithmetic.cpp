#include "Algorithms/SMT/SMT.hpp"
#include <iostream>
namespace p=Firestone::proof;
namespace s=henpeck::algorithms::smt;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    p::Theory t;
    auto x=p::Term::free("x",p::Type::integer()),y=p::Term::free("y",x.type());
    auto le=[](auto a,auto b){return p::binary(p::Op::Le,a,b);};
    auto lt=[](auto a,auto b){return p::binary(p::Op::Lt,a,b);};
    auto zero=p::integer(0);
    std::vector<p::Judgment> claims{
        {{p::negate(le(x,y)),p::negate(lt(y,x))},p::Term::truth(false)},
        {{le(zero,x),p::negate(lt(zero,x))},p::equal(x,zero)},
        {{p::negate(le(x,y))},lt(y,x)},
        {{le(x,y)},p::negate(lt(y,x))}
    };
    for(const auto& j:claims){
        auto cert=p::run_tactic(p::linarith(),t,j);
        CHECK(cert&&p::Kernel().check(t,*cert));
        auto replay=p::deserialize(p::serialize(*cert));
        CHECK(p::Kernel().check(t,replay));
        auto bad=*cert;bad.nodes.back().weights.assign(bad.nodes.back().weights.size(),p::Integer(0));
        CHECK(!p::Kernel().check(t,bad));
        auto answer=s::Solver().solve(t,j);
        CHECK(answer.certificate&&answer.status==p::Status::Checked);
    }
    auto f=p::Term::free("f",p::Type::arrow(x.type(),x.type()));
    auto e=s::Solver().solve(t,{{le(x,y),le(y,x)},p::equal(p::apply(f,x),p::apply(f,y))});
    CHECK(e.certificate&&e.status==p::Status::Checked);
    CHECK(!p::run_tactic(p::linarith(),t,{{le(x,y)},p::equal(x,y)}));
    CHECK(!p::run_tactic(p::linarith(),t,{{p::negate(le(x,y))},lt(x,y)}));
    CHECK(!p::run_tactic(p::linarith(),t,{{},p::negate(p::equal(x,y))}));
    auto cert=p::run_tactic(p::linarith(),t,claims[1]);
    CHECK(cert);auto bad=*cert;bad.nodes.back().weights.resize(bad.nodes.back().weights.size()/2);CHECK(!p::Kernel().check(t,bad));
    std::cout<<"signed linear certificates, equality directions and axiom-free DPLL(T) passed\n";
}
