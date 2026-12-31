#include <extens1bl.hpp>
#include <iostream>
static void echo(ex1_call* c,void*,const ex1_tree* a,size_t n){
    if(n==1)ex1_return_tree(c,a);
    else ex1_fail(c,"expected one argument");
}
int main(){
    extens1bl::Registry registry;
    registry.add(ex1_tree_function{"copy","(list<i64>)->list<i64>",echo,nullptr});
    const char* scripts[]={"return extens1bl('copy',{1,2})","extens1bl('copy',[1,2])","extens1bl copy {1 2}"};
    for(int i=EX1_CCAMR;i<=EX1_XTL;++i){
        auto l=static_cast<ex1_language>(i);
        if(!ex1_available(l))continue;
        extens1bl::Session session(registry,l);
        auto result=session.eval(scripts[i-1],"list<i64>");
        auto& list=std::get<extens1bl::Tree::List>(result.data);
        if(list.size()!=2||std::get<int64_t>(list[0].data)!=1||std::get<int64_t>(list[1].data)!=2)return 1;
        auto other=session.eval(scripts[i-1],"list<i64>");(void)other;
        if(std::get<int64_t>(list[1].data)!=2)return 2;
    }
    std::cout<<"C++ SDK ownership checks passed\n";
}
