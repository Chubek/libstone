#include <pascalp8/compiler.hpp>
#include <fstream>
#include <iostream>
int main(int argc,char** argv){
    using namespace p8code;
    try{
        if(argc==2&&std::string_view(argv[1])=="--help"){
            std::cout<<"pascal-p8 compile INPUT OUTPUT | assembly INPUT | check INPUT | run INPUT\n";return 0;
        }
        require(argc>=3,"expected command and source file");std::ifstream in(argv[2],std::ios::binary);require(bool(in),"cannot open source");
        std::string src;char buf[4096];while(in.read(buf,sizeof buf)||in.gcount()){require(src.size()+static_cast<std::size_t>(in.gcount())<=1024*1024,"source limit");src.append(buf,static_cast<std::size_t>(in.gcount()));}
        require(in.eof()&&!in.bad(),"source read error");auto m=pascalp8::compile(src);std::string cmd=argv[1];
        if(cmd=="compile"&&argc==4){auto bytes=encode(m);std::ofstream out(argv[3],std::ios::binary);require(bool(out),"cannot open output");out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));out.close();require(bool(out),"cannot write output");}
        else if(cmd=="assembly"&&argc==3)std::cout<<disassemble(m);
        else if(cmd=="check"&&argc==3)std::cout<<"verified\n";
        else if(cmd=="run"&&argc==3){for(auto& v:Interpreter(m).run({}).results){auto t=m.types[v.type];if(t.kind==Kind::sint)std::cout<<dynamo::sem::sext_i64(v.bits,t.arg)<<'\n';else if(t.kind==Kind::boolean)std::cout<<(v.bits?"true":"false")<<'\n';else if(scalar(t))std::cout<<v.bits<<'\n';else std::cout<<"type"<<v.type<<'\n';}}
        else throw Error("unknown command or incorrect argument count");
        return 0;
    }catch(const std::exception& e){std::cerr<<"pascal-p8: "<<e.what()<<'\n';return 1;}
}
