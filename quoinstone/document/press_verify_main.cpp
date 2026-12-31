#include "press_evidence.hpp"
#include <fstream>
#include <iostream>
#include <string>
int main(int argc,char** argv){
    using namespace quoinstone::document::press_layout;
    try{
        if(argc!=2){std::cerr<<"usage: quoinverify EVIDENCE.qpf|-\n";return 2;}
        std::ifstream file;
        std::istream* in=&std::cin;
        if(std::string_view(argv[1])!="-"){
            file.open(argv[1],std::ios::binary);
            if(!file)throw std::runtime_error("cannot open evidence file");
            in=&file;
        }
        std::string bytes;char buffer[8192];
        while(in->read(buffer,sizeof buffer)||in->gcount()){
            if(static_cast<std::size_t>(in->gcount())>evidence_limit-bytes.size())throw std::runtime_error("evidence file too large");
            bytes.append(buffer,static_cast<std::size_t>(in->gcount()));
        }
        if(!in->eof())throw std::runtime_error("evidence read failed");
        auto count=verify_evidence(bytes);
        std::cout<<"Verified "<<count<<" aggregate packing certificate(s)\n";return 0;
    }catch(const std::exception& e){std::cerr<<"quoinverify: "<<e.what()<<'\n';return 1;}
}
