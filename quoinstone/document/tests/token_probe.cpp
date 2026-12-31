#include "../token_machine.hpp"
#include <iostream>
#include <iterator>
using namespace quoinstone::document;
int main(){
    try{
        std::string source((std::istreambuf_iterator<char>(std::cin)),{});
        for(auto& t:TokenMachine(source).run())
            if(t.cat!=Cat::begin&&t.cat!=Cat::end)std::cout<<t.text;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
