#include "Normalize.hpp"
#include "../Extraction/Normalize.hpp"
#include <iostream>
namespace fs=std::filesystem;
std::string read_file(const fs::path&,std::size_t);
void write_file(const fs::path&,const std::string&);
namespace henpeck::cli {
int normalize(const std::vector<std::string>& files,const fs::path& output){
    namespace p=Firestone::proof;
    namespace dt=p::dtt;
    namespace ind=Henpeck::inductive;
    namespace ex=Henpeck::extraction;
    p::Limits limits;
    p::require(!files.empty()&&!output.empty(),"normalize requires source and output");
    p::bounded(files.size()<=64,"normalization argument limit");
    auto source=read_file(files[0],limits.bytes);
    std::vector<dt::Expr> args;
    ex::NormalForm r;
    const bool extended=source.compare(0,5,"FHI1;")==0;
    if(extended){
        const auto f=ind::check_serialized(source,limits);
        p::require(bool(f),"invalid source FHI1 term");
        for(std::size_t i=1;i<files.size();++i){
            auto a=ind::check_serialized_for(f.checked->signature(),read_file(files[i],limits.bytes),limits);
            p::require(bool(a),"argument is invalid or uses another signature");args.push_back(a.checked->term());
        }
        r=ex::normal_form(*f.checked,args,limits);
        p::require(ex::verify_normal_form(*f.checked,args,r,limits),"normalization equality replay failed");
    }else{
        const auto f=dt::check_serialized(source,limits);
        p::require(bool(f),"invalid source FSD1 term");
        for(std::size_t i=1;i<files.size();++i){
            auto a=dt::check_serialized(read_file(files[i],limits.bytes),limits);
            p::require(bool(a),"invalid FSD1 argument");args.push_back(a.checked->term());
        }
        r=ex::normal_form(*f.checked,args,limits);
        p::require(ex::verify_normal_form(*f.checked,args,r,limits),"normalization equality replay failed");
    }
    const auto suffix=extended?".fhi":".fsd";
    if(!fs::create_directory(output))throw p::Error("output directory already exists");
    write_file(output/(std::string("value")+suffix),r.value);
    write_file(output/(std::string("identity")+suffix),r.identity);
    std::cout<<"CHECKED normalized term and identity certificate\n";return 0;
}
}
