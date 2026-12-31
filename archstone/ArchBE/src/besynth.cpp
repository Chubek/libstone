#include <archbe/BESynth.hpp>
#include <iostream>
int main(int argc,char** argv){
    try{
        if(argc!=4)throw std::runtime_error("usage: besynth synthesize|verify QUERY DIRECTORY");
        std::string cmd=argv[1];auto q=archbe::request(archbe::read(argv[2],65536));std::filesystem::path dir=argv[3];
        if(cmd=="synthesize"){
            auto a=archbe::synthesize(q);archbe::verify(q,a);
            std::filesystem::create_directories(dir);archbe::write_artifact(dir,a);std::cout<<a.candidate;
        }else if(cmd=="verify"){archbe::verify(q,archbe::read_artifact(dir));std::cout<<"verified\n";}
        else throw std::runtime_error("unknown BESynth command");
        return 0;
    }catch(const std::exception& e){std::cerr<<"besynth: "<<e.what()<<'\n';return 1;}
}
