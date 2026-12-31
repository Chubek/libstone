#include "../press_evidence.hpp"
#include <iostream>
using namespace quoinstone::document;
static void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static void rejects(std::string_view text){
    try{(void)press_layout::verify_evidence(text);}catch(const std::exception&){return;}
    throw std::runtime_error("invalid evidence accepted");
}
int main(int argc,char** argv){
    try{
        texlayout::Flex f;f.natural=10;f.stretch[0]=2;f.shrink[0]=1;
        std::string evidence;
        auto pack=press_layout::pack(11,f,false);
        press_layout::verify(pack,true,[&](std::string_view s){evidence+=s;});
        check(press_layout::verify_evidence(evidence)==1,"single certificate");
        check(press_layout::verify_evidence(evidence+evidence)==2,"concatenated certificates");
        auto tampered=evidence;auto pos=tampered.find("11000000");check(pos!=std::string::npos,"expected target");
        tampered[pos]='2';rejects(tampered);
        rejects(evidence.substr(0,evidence.size()-1));
        rejects(evidence+"junk");rejects("");
        if(argc==2&&std::string_view(argv[1])=="--emit")std::cout<<evidence;
        else std::cout<<"Press evidence checks passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
