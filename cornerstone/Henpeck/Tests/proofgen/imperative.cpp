#include "../../Extraction/ProofGen/Targets/Imperative.hpp"
#include <iostream>
using namespace Henpeck::proofgen;
static Program scalar(){
    auto n=nat_type(),i=int_type(),w=bv64_type(),b=bool_type();
    auto result=pair_type(n,pair_type(i,w));
    auto step=Expr{Op::Lambda,function_type({n,n},n),"",{primitive("add",n,{variable("k",n),variable("acc",n)})},{"k","acc"}};
    auto rec=Expr{Op::NatRec,n,"",{variable("n",n),number(Integer(0)),step}};
    auto signed_result=Expr{Op::If,i,"",{variable("b",b),primitive("neg",i,{variable("i",i)}),primitive("mul",i,{variable("i",i),number(Integer(2),i)})}};
    auto word=primitive("shl",w,{variable("w",w),variable("s",w)});
    auto suffix=Expr{Op::Pair,pair_type(i,w),"",{signed_result,word}};
    return {{},{{"run",{{"n",n},{"i",i},{"w",w},{"s",w},{"b",b}},result,{Op::Pair,result,"",{rec,suffix}}}},"run"};
}
static Program data(){
    auto n=nat_type(),list=data_type("List");
    Datatype d{"List",{{"Nil",{}},{"Cons",{n,list}}}};
    auto zero=Expr{Op::Branch,n,"Nil",{number(Integer(0))},{}};
    auto cons=Expr{Op::Branch,n,"Cons",{primitive("add",n,{variable("head",n),variable("tailSum",n)})},{"head","tail","tailSum"}};
    auto fold=Expr{Op::Fold,n,"",{variable("xs",list),zero,cons}};
    auto closure=Expr{Op::Lambda,function_type({n},n),"",{primitive("add",n,{variable("sum",n),variable("x",n)})},{"x"}};
    auto apply=Expr{Op::Apply,n,"",{closure,number(Integer(5))}};
    return {{d},{{"run",{{"xs",list}},n,{Op::Let,n,"sum",{fold,apply}}}},"run"};
}
static Program exact(){
    auto n=nat_type();
    return {{},{{"run",{{"n",n}},n,primitive("mul",n,{variable("n",n),variable("n",n)})}},"run"};
}
int main(int argc,char** argv){
    try{
        if(argc==3){std::string mode=argv[2];auto p=mode=="scalar"?scalar():mode=="data"?data():exact();std::cout<<emit_imperative(p,argv[1]);return 0;}
        for(auto t:{"python","cpp","c","rust"})if(emit_imperative(scalar(),t).empty())return 1;
        for(auto t:{"python","cpp"})if(emit_imperative(data(),t).empty())return 1;
        for(auto t:{"c","rust"}){try{emit_imperative(data(),t);return 1;}catch(const Error&){}}
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
