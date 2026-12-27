#include <edir/serialization.hpp>
#include <edir/reference.hpp>
#include <iostream>
int main(int argc,char** argv){
    try{
        if(argc==2&&std::string_view(argv[1])=="--list"){
            for(auto& n:edir::reference_profiles())std::cout<<n<<'\n';
            return 0;
        }
        if(argc<2||argc>3){
            std::cerr<<"usage: edir-reference --list | PROFILE [OUTPUT.edir.json]\n";return 2;
        }
        auto p=edir::reference_profile(argv[1]);
        if(argc==3)edir::save_profile(argv[2],p,false);
        else std::cout<<edir::to_json(p,true)<<'\n';
        return 0;
    } catch(const std::exception& e){std::cerr<<"edir-reference: "<<e.what()<<'\n';return 1;}
}
