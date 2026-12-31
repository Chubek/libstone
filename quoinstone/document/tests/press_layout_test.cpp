#include "../press_layout.hpp"
#include <cassert>
#include <iostream>
using namespace quoinstone::document;
int main(){
    texlayout::Flex f;f.natural=10;f.stretch[0]=2;f.shrink[0]=1;
    auto p=press_layout::pack(11,f,false);assert(p.fit.feasible&&p.fit.ratio==0.5);press_layout::verify(p,false);
    p=press_layout::pack(9,f,false);assert(p.fit.feasible&&p.fit.ratio==-1);press_layout::verify(p,false);
    assert(!press_layout::pack(8,f,false).fit.feasible);
    f.stretch[1]=1;p=press_layout::pack(12,f,false);assert(p.fit.order==1&&p.fit.ratio==2);
    press_layout::verify(p,false);
    p=press_layout::pack(12,f,true);assert(p.fit.ratio==0);press_layout::verify(p,false);
    p.witness->target=press::Q(0);bool rejected=false;try{press_layout::verify(p,false);}catch(const std::runtime_error&){rejected=true;}assert(rejected);
    std::cout<<"Press layout packing checks passed\n";
}
