#include <archlld/policy.hpp>
#include <stdexcept>
#include <iostream>
using namespace archlld;
int main(){
    LinkResult l;l.sections.push_back({"one.o",".text.hot",1,4096,0,9,16,5});l.sections.push_back({"two.o",".text.cold",2,4128,32,1,16,5});
    auto rules="(policies (rule (section ?name ?module ?size ?flags) (when ge ?size 8) (align ?name 32)) (rule (section .text.cold ?module ?size ?flags) (order .text.cold 1)))";
    auto p=rewrite_policy(l,rules);
    if(p.size()!=2||p[0].target!=".text.hot"||p[1].target!=".text.cold")throw std::runtime_error("graph rewrite mismatch");
    bool rejected=false;try{(void)rewrite_policy(l,"(policies (rule (section ?a ?b ?c ?d) (discard ?unbound)))");}catch(...){rejected=true;}
    if(!rejected)throw std::runtime_error("accepted unbound rule");
    std::cout<<"checked graph pattern-actions passed\n";
}
