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
static Program arithmetic(){
    auto i=int_type(),n=nat_type(),b=bool_type(),u=unit_type();
    auto a=variable("a",i),rhs=variable("b",i),flag=variable("alternate",b);
    auto add=primitive("add",i,{a,rhs}),sub=primitive("sub",i,{a,rhs});
    auto mul=primitive("mul",i,{a,rhs}),neg=primitive("neg",i,{a});
    auto first=Expr{Op::If,i,"",{flag,sub,add}};
    auto second=Expr{Op::If,i,"",{flag,neg,mul}};
    auto body=Expr{Op::If,i,"",{variable("other",b),second,first}};
    auto max=number(Integer("9223372036854775807"),i);
    auto min=number(Integer("-9223372036854775808"),i);
    auto unused=Expr{Op::Pair,pair_type(u,i),"",{Expr{Op::Unit,u},min}};
    return {{},{{"unused",{},unused.type,unused},
                {"run",{{"a",i},{"b",i},{"other",b},{"alternate",b},{"unused",n}},i,
                    {Op::Let,i,"unused",{max,body}}}},"run"};
}
static Program order(){
    auto n=nat_type(),b=bool_type(),u=unit_type(),pair=pair_type(u,n);
    auto x=Expr{Op::First,u,"",{variable("input",pair)}};
    auto y=Expr{Op::Second,n,"",{variable("input",pair)}};
    auto test=primitive("eq",b,{x,{Op::Unit,u}});
    auto checked=primitive("lt",b,{y,primitive("succ",n,{y})});
    auto strict=primitive("and",b,{boolean(false),checked});
    auto nat_sub=primitive("sub",n,{y,number(Integer(3))});
    auto result=Expr{Op::If,n,"",{strict,number(Integer(9)),nat_sub}};
    return {{},{{"run",{{"input",pair},{"lazy",b}},n,
                {Op::If,n,"",{primitive("and",b,{variable("lazy",b),test}),number(Integer(42)),result}}}},"run"};
}
static Program depth(){
    auto n=nat_type();
    Program p{{},{{"f0",{},n,number(Integer(0))}},"f132"};
    for(unsigned i=1;i<=132;++i) {
        p.functions.push_back({"f"+std::to_string(i),{},n,{Op::Call,n,"f"+std::to_string(i-1)}});
    }
    return p;
}
int main(int argc,char** argv){
    try{
        if(argc==3){
            std::string mode=argv[2];
            auto p=mode=="scalar"?scalar():mode=="data"?data():mode=="arith"?arithmetic():
                   mode=="order"?order():mode=="depth"?depth():exact();
            std::cout<<emit_imperative(p,argv[1]);return 0;
        }
        for(auto t:{"python","cpp","c","rust"})if(emit_imperative(scalar(),t).empty())return 1;
        for(auto t:{"python","cpp"})if(emit_imperative(data(),t).empty())return 1;
        for(auto t:{"c","rust"}){try{emit_imperative(data(),t);return 1;}catch(const Error&){}}
        auto short_output=Limits{};short_output.bytes=200;
        try{emit_imperative(scalar(),"python",short_output);return 1;}
        catch(const Error& e){if(e.status()!=Status::ResourceLimit)return 1;}
        auto n=nat_type();
        auto nested=number(Integer(0));
        for(unsigned i=0;i<100;++i)nested={Op::If,n,"",{boolean(true),std::move(nested),number(Integer(1))}};
        Program deep_syntax{{},{{"main",{},n,std::move(nested)}},"main"};
        try{emit_imperative(deep_syntax,"python");return 1;}
        catch(const Error& e){if(e.status()!=Status::ResourceLimit)return 1;}
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
