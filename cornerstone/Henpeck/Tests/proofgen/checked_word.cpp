#include "../../Extraction/ProofGen/Targets.hpp"
#include <fstream>
#include <filesystem>
#include <iostream>
using namespace Henpeck::proofgen;
static void check(bool b,const char* why){if(!b)throw Error(why);}
int main(int argc,char** argv){
    auto w=bv64_type();auto a=variable("x",w),b=variable("y",w);
    auto expr=primitive("xor",w,{primitive("mul",w,{a,b}),primitive("shr",w,{a,number(Integer(31),w)})});
    Program p{{},{{"word",{{"x",w},{"y",w}},w,expr}},"word"};
    for(bool cpp:{false,true}){
        auto artifact=checked_word::emit(p,cpp);check(checked_word::replay(p,artifact,cpp),"checked source equality replay");
        auto wrong=artifact;auto pos=wrong.code.find(" * ");wrong.code.replace(pos,3," + ");
        check(!checked_word::replay(p,wrong,cpp),"mutated source accepted");
        wrong=artifact;wrong.evidence+="x";check(!checked_word::replay(p,wrong,cpp),"mutated source evidence accepted");
        wrong=artifact;wrong.code+="\nextern int malicious;";check(!checked_word::replay(p,wrong,cpp),"trailing source accepted");
        auto registry=standard_targets();auto out=registry.emit(p,cpp?"cpp-bv64":"c-bv64");check(registry.replay(p,out)&&out.assurance==Assurance::CheckedSource,"target assurance");
        if(argc==2){auto dir=std::filesystem::path(argv[1]);std::filesystem::create_directories(dir);std::ofstream f(dir/(cpp?"word.cpp":"word.c"));f<<artifact.code;}
    }
    auto shift=primitive("shl",w,{a,number(Integer(64),w)});auto invalid=p;invalid.functions[0].body=shift;
    bool rejected=false;try{(void)checked_word::emit(invalid);}catch(const Error&){rejected=true;}check(rejected,"undefined C shift accepted");
    std::cout<<"checked C/C++ source decoding and exact HOL replay passed\n";
}
