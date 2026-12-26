#include "libproof/LibProof.hpp"
#include <fstream>
#include <iostream>

using namespace Firestone::proof;
static std::string read_file(const std::string& path,Limits limits){
    std::ifstream in(path,std::ios::binary);if(!in)throw Error("cannot open "+path);
    std::string text;char buffer[4096];
    while(in){
        in.read(buffer,sizeof buffer);auto n=static_cast<std::size_t>(in.gcount());
        bounded(n<=limits.bytes&&text.size()<=limits.bytes-n,"input file limit");
        text.append(buffer,n);
    }
    require(in.eof()&&!in.bad(),"input read error");return text;
}
int main(int argc,char** argv){
    try{
        Limits limits;Policy policy;std::vector<std::string> paths;bool dependent=false;
        for(int i=1;i<argc;++i){
            std::string arg=argv[i];
            if(arg=="--help"){
                std::cout<<"usage: hencheck [--allow-axiom NAME] [--no-classical] THEORY PROOF\n"
                           "       hencheck --dtt TERM\n";return 0;
            }
            if(arg=="--allow-axiom"){require(i+1<argc,"missing axiom name");std::string name=argv[++i];check_name(name);policy.allowed_axioms.insert(name);}
            else if(arg=="--no-classical")policy.allow_classical=false;
            else if(arg=="--dtt")dependent=true;
            else if(!arg.empty()&&arg[0]=='-')throw Error("unknown option: "+arg);
            else paths.push_back(arg);
        }
        if(dependent){
            require(paths.size()==1&&policy.allowed_axioms.empty()&&policy.allow_classical,"DTT requires exactly one input and no HOL policy");
            auto result=dtt::check_serialized(read_file(paths[0],limits),limits);
            std::cout<<status_name(result.diagnostic.status)<<": "<<result.diagnostic.message<<"\n";
            return result?0:1;
        }
        require(paths.size()==2,"expected theory and proof files (see --help)");
        auto theory=deserialize_theory(read_file(paths[0],limits),limits);
        auto result=check_serialized(theory,read_file(paths[1],limits),policy,limits);
        std::cout<<status_name(result.diagnostic.status)<<": "<<result.diagnostic.message;
        if(result.diagnostic.node)std::cout<<" at node "<<*result.diagnostic.node;
        std::cout<<"\n";
        if(!result)return 1;
        std::cout<<print(result.theorem->judgment())<<"\n";
        for(const auto& axiom:result.theorem->dependencies())std::cout<<"axiom "<<axiom<<"\n";
        return 0;
    }catch(const Error& e){std::cerr<<status_name(e.status())<<": "<<e.what()<<"\n";return 1;}
    catch(const std::exception& e){std::cerr<<"ERROR: "<<e.what()<<"\n";return 1;}
}
