#include "wetstone.h"
#include "Report.hpp"
#include <cstdlib>
#include <cstring>
extern "C" unsigned wetstone_abi_version(void){return 1;}
extern "C" int wetstone_analyze(const char *input,size_t length,unsigned long budget,char **output){
    if(!output)return 1;*output=nullptr;if(!input)return 1;
    try{
        std::istringstream in(std::string(input,length));auto s=wetstone::sdk::analyze_text(in,budget);
        auto p=static_cast<char*>(std::malloc(s.size()+1));if(!p)return 2;
        std::memcpy(p,s.c_str(),s.size()+1);*output=p;return 0;
    }catch(...){return 1;}
}
extern "C" void wetstone_free(char *output){std::free(output);}
