#include <archlld/embedding.hpp>
#include <cstring>
#include <iostream>
using namespace archlld::embed;
int main(int argc,char** argv){
    if(argc!=3)return 1;
    Engine engine(argv[1]);
    auto library=engine.system_library(argv[2]);
    auto address=library.symbol("archlld_fixture_answer");
    int(*fn)(int)=nullptr;
    static_assert(sizeof(fn)==sizeof(address));
    std::memcpy(&fn,&address,sizeof(fn));
    if(!fn||fn(8)!=50)return 2;
    bool rejected=false;try{(void)library.symbol("archlld_missing_fixture");}catch(const Error&){rejected=true;}
    if(!rejected)return 3;
    std::cout<<"Native operating-system library lease passed\n";
}
