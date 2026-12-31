#include <asdl/rewrite.hpp>
#include <iostream>
#include <stdexcept>
using namespace asdl::rewrite;
void check(bool b){if(!b)throw std::runtime_error("rewrite term assertion");}
template<class F> void reject(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed);}
int main(){
    check(print(parse("  (x (y 1) ()) "))=="(x (y 1) ())");
    check(print(parse("atom"))=="atom");
    for(auto invalid:{"","(",")","(x) (y)","a b","(a 'b)","(a ;b)","(a \"b\")"})
        reject([&]{parse(invalid);});
    check(pattern(parse("(add (add n 0) 0)"),rules("(rules (rule (add ?x 0) ?x))"))==parse("n"));
    check(pattern(parse("(same x y)"),rules("(rules (rule (same ?x ?x) 1))"))==parse("(same x y)"));
    check(pattern(parse("(same x x)"),rules("(rules (rule (same ?x ?x) 1))"))==parse("1"));
    reject([]{pattern(parse("x"),rules("(rules (rule x ?missing))"));});
    reject([]{pattern(parse("x"),rules("(rules (rule x y) (rule y x))"),{100,10,100,4});});
    reject([]{parse("(a (b c))",{100,2,100,4});});
    reject([]{pattern(parse("(a x)"),rules("(rules (rule (a ?x) (a (b ?x))))"),{100,10,100,50});});
    std::cout<<"sfsexp parse, repeated bindings, fixpoint and rejection passed\n";
}
