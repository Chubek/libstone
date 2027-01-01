#include <archasm/archasm.hpp>
#include <iostream>
int main(int argc,char** argv){
    if(argc!=4)return 1;
    try{
        archasm::initialize();archasm::add_path(argv[1]);archasm::add_path(argv[2]);archasm::add_path(argv[3]);
        auto r=archasm::assemble("AMD64","mov rax,rbx");
        if(r.artifact!=std::vector<uint8_t>{0x48,0x89,0xd8}||r.manifest.find("target_sha256")==std::string::npos)return 2;
        bool rejected=false;try{(void)archasm::assemble("AMD64","mov r99,rax");}catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return 3;
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 4;}
}
