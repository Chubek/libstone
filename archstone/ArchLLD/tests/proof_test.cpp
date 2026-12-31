#include <archlld/proof.hpp>
#include <archlld/rewrite.hpp>
#include <iostream>
#include <limits>
using namespace archlld;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<'\n';return 1;}}while(false)
int main(){
 auto rejects=[](auto fn){try{fn();}catch(const std::exception&){return true;}return false;};
 RelocationClaim c{100,110,-2,32,true,true,0xfffffff4};auto proof=prove_relocation(c);CHECK(verify_relocation(c,proof));auto bad=c;bad.encoded++;CHECK(!verify_relocation(bad,proof));CHECK(rejects([&]{(void)prove_relocation(bad);}));CHECK(!verify_relocation(c,proof+"!"));
 RelocationClaim limit{std::numeric_limits<std::uint64_t>::max(),0,0,64,false,false,std::numeric_limits<std::uint64_t>::max()};CHECK(verify_relocation(limit,prove_relocation(limit)));limit.addend=1;CHECK(rejects([&]{(void)prove_relocation(limit);}));
 RelocationClaim signed_bound{128,0,0,8,false,true,128};CHECK(rejects([&]{(void)prove_relocation(signed_bound);}));signed_bound.symbol=0;signed_bound.addend=-128;CHECK(verify_relocation(signed_bound,prove_relocation(signed_bound)));
 LayoutClaim l{4096,42,4138,4096,4000};auto layout=prove_layout(l);CHECK(verify_layout(l,layout));auto invalid=l;invalid.prior_end=4097;CHECK(!verify_layout(invalid,layout));CHECK(rejects([&]{(void)prove_layout(invalid);}));invalid=l;invalid.start++;CHECK(rejects([&]{(void)prove_layout(invalid);}));invalid=l;invalid.end++;CHECK(rejects([&]{(void)prove_layout(invalid);}));
 auto bank="(rules (rule (+ ?x 0) ?x) (rule (- ?x ?x) 0) (rule (+ ?x (neg ?x)) 0))";auto expr="(+ (- S S) (+ P 0))";auto rewritten=rewrite_expression(expr,bank);CHECK(rewritten.expression=="(+ 0 P)");CHECK(rewritten.certificates.size()==1);CHECK(verify_equivalence(expr,rewritten.expression,rewritten.certificates.front()));CHECK(!verify_equivalence(expr,"S",rewritten.certificates.front()));CHECK(!verify_equivalence(expr,rewritten.expression,rewritten.certificates.front()+"!"));
  CHECK(rejects([&]{(void)rewrite_expression("S","(rules (rule (+ ?x 1) ?x))");}));CHECK(rejects([&]{(void)rewrite_expression("S","(rules (rule ?x ?y))");}));CHECK(rejects([&]{(void)rewrite_expression("(* S P)",bank);}));CHECK(rejects([&]{(void)rewrite_expression("S P",bank);}));CHECK(rejects([&]{(void)rewrite_expression("(S",bank);}));CHECK(rejects([&]{(void)rewrite_expression("S", "(rules) (rules)");}));
  CHECK(!verify_equivalence(expr,rewritten.expression,""));CHECK(!verify_equivalence(expr,rewritten.expression,layout));
  auto other=rewrite_expression("(+ S 0)","(rules (rule (+ ?x 0) ?x))");
  CHECK(verify_equivalence("(+ S 0)","S",other.certificates.front()));
  CHECK(!verify_equivalence("(+ P 0)","P",other.certificates.front()));
  CHECK(rejects([&]{(void)rewrite_expression("S","(rules (rule (+ ?x ?y) ?x))");}));
 for(std::uint64_t i=0;i<100;++i){RelocationClaim x{i,0,5,16,false,false,i+5};CHECK(verify_relocation(x,prove_relocation(x)));}
 std::cout<<"ArchLLD relocation/layout and LLX-A checked rewriting passed\n";
}
