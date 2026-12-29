#include "Frontend/Frontend.hpp"
#include "Frontend/Dependent.hpp"
#include "Frontend/Language.hpp"
#include "Plugins/QuoinTeX/Constructive.hpp"
#include "Extraction/Extract.hpp"
#include <fstream>
#include <filesystem>
#include <iostream>

namespace fs=std::filesystem;
namespace lp=Firestone::proof;
std::string read_file(const fs::path& path, std::size_t limit){
    std::ifstream in(path,std::ios::binary);
    if(!in)throw std::runtime_error("cannot open "+path.string());
    std::string result;char buffer[4096];
    while(in){
        in.read(buffer,sizeof buffer);
        auto n=static_cast<std::size_t>(in.gcount());
        if(n>limit-result.size())throw std::runtime_error("file exceeds byte limit: "+path.string());
        result.append(buffer,n);
    }
    if(!in.eof())throw std::runtime_error("read failed");
    return result;
}
void write_file(const fs::path& path,const std::string& data){
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    if(!out)throw std::runtime_error("cannot create "+path.string());
    out.write(data.data(),static_cast<std::streamsize>(data.size()));
    out.close();
    if(!out)throw std::runtime_error("write failed: "+path.string());
}
void help(){
    std::cout << "henpeck check [--intuitionistic] [--allow-axiom NAME] [--out NEW-DIRECTORY] FILE...\n"
                 "henpeck replay [--no-classical] [--allow-axiom NAME] THEORY.fst PROOF.fsp\n"
                 "henpeck dependent [--out NEW-DIRECTORY] FILE.hdt\n"
                 "henpeck dtt PROOF.fsd|PROOF.fhi\n"
                 "henpeck witness PROOF.fsd|PROOF.fhi\n"
                 "henpeck generate --out NEW-DIRECTORY FILE.hlang\n"
                 "henpeck eval FILE.hlang EXPRESSION\n"
                 "henpeck tex --out NEW-DIRECTORY THEORY.fst PROOF.fsp...\n"
                 "henpeck dtt-tex --out NEW-DIRECTORY PROOF.fsd|PROOF.fhi\n";
}
int main(int argc,char** argv){
    if(argc==1||std::string(argv[1])=="--help"){help();return argc==1?2:0;}
    try{
        std::string command=argv[1];
        lp::Limits limits;
        lp::Policy policy;
        lp::Logic logic=lp::Logic::ClassicalHOL;
        std::vector<std::string> files;fs::path output;
        for(int i=2;i<argc;++i){
            std::string arg=argv[i];
            if(arg=="--intuitionistic"&&command=="check"){logic=lp::Logic::IntuitionisticHOL;policy.allow_classical=false;}
            else if(arg=="--no-classical"&&command=="replay")policy.allow_classical=false;
            else if(arg=="--allow-axiom"&&(command=="check"||command=="replay"||command=="tex")&&i+1<argc){lp::check_name(argv[++i]);policy.allowed_axioms.insert(argv[i]);}
            else if(arg=="--out"&&(command=="check"||command=="dependent"||command=="generate"||command=="tex"||command=="dtt-tex")&&i+1<argc)output=argv[++i];
            else if(arg=="--"){while(++i<argc)files.emplace_back(argv[i]);break;}
            else if(!arg.empty()&&arg[0]=='-')throw std::runtime_error("unknown or incomplete option "+arg);
            else files.push_back(arg);
        }
        if(command=="check"){
            if(files.empty())throw std::runtime_error("no source modules");
            henpeck::Workspace workspace{henpeck::Session(logic,policy,limits)};
            for(const auto& file:files){
                try{workspace.load(read_file(file,limits.bytes));}
                catch(const std::exception& e){throw std::runtime_error(file+":"+e.what());}
            }
            const auto& proofs=workspace.session().proofs();
            // The chosen output directory must be new. No ambiguous overwrite.
            // Prepare every artifact before creating output files.
            std::map<std::string,std::string> artifacts;
            for(const auto& item:proofs){
                const auto& proof=item.second;
                std::cout<<lp::status_name(proof.theorem.status())<<" "<<item.first<<": "<<lp::print(proof.theorem.judgment())<<"\n";
                if(!output.empty()){
                    artifacts.emplace(item.first+".fst",lp::serialize_theory(proof.theory,limits));
                    artifacts.emplace(item.first+".fsp",lp::serialize(proof.certificate,limits));
                }
            }
            if(!output.empty()){
                if(!fs::create_directory(output))throw std::runtime_error("output directory already exists");
                for(const auto& a:artifacts)write_file(output/a.first,a.second);
            }
            std::cout<<"checked "<<proofs.size()<<" theorem(s), "<<workspace.modules().size()<<" module(s)\n";
            return 0;
        }
        if(command=="replay"&&files.size()==2){
            auto theory=lp::deserialize_theory(read_file(files[0],limits.bytes),limits);
            auto checked=lp::check_serialized(theory,read_file(files[1],limits.bytes),policy,limits);
            std::cout<<lp::status_name(checked.diagnostic.status)<<": "<<checked.diagnostic.message<<"\n";
            return checked?0:1;
        }
        if(command=="generate"&&files.size()==1&&!output.empty()){
            auto module=henpeck::LanguageParser(read_file(files[0],limits.bytes),limits).parse();
            auto dsl=henpeck::plugins::DSLGen(module.language).generate(module.laws);
            auto cc=henpeck::plugins::CCLog(module.language).generate(module.laws);
            auto tex=henpeck::plugins::QuoinTeX(module.language.theory(),limits).generate(module.laws);
            if(!fs::create_directory(output))throw std::runtime_error("output directory already exists");
            for(const auto& group:std::vector<std::pair<std::string,const henpeck::plugins::Files*>>{{"DSLGen",&dsl},{"CCLog",&cc},{"QuoinTeX",&tex}}){
                fs::create_directory(output/group.first);
                for(const auto& file:*group.second)write_file(output/group.first/file.first,file.second);
            }
            std::cout<<"generated DSLGen, CCLog and QuoinTeX artifacts with "<<module.laws.size()<<" checked laws\n";
            return 0;
        }
        if(command=="eval"&&files.size()==2){
            auto module=henpeck::LanguageParser(read_file(files[0],limits.bytes),limits).parse();
            auto value=henpeck::plugins::DSLGen(module.language).evaluate(files[1]);
            std::cout<<lp::print(value.type)<<" "<<value.value.to_string()<<"\n";return 0;
        }
        if(command=="tex"&&files.size()>=2&&!output.empty()){
            auto theory=lp::deserialize_theory(read_file(files[0],limits.bytes),limits);
            std::vector<henpeck::plugins::Law> laws;
            for(std::size_t i=1;i<files.size();++i){
                auto cert=lp::deserialize(read_file(files[i],limits.bytes),limits);
                laws.push_back({fs::path(files[i]).stem().string(),cert.claim,std::move(cert)});
            }
            auto documents=henpeck::plugins::QuoinTeX(theory,limits).generate(laws,policy);
            if(!fs::create_directory(output))throw std::runtime_error("output directory already exists");
            for(const auto& file:documents)write_file(output/file.first,file.second);
            std::cout<<"rendered "<<laws.size()<<" checked proof(s) to TeX\n";return 0;
        }
        if(command=="dtt-tex"&&files.size()==1&&!output.empty()){
            auto bytes=read_file(files[0],limits.bytes);
            auto name=fs::path(files[0]).stem().string();
            henpeck::plugins::Files fileset;
            if(bytes.compare(0,5,"FHI1;")==0){
                auto checked=Henpeck::inductive::check_serialized(bytes,limits);
                if(!checked)throw lp::Error(checked.diagnostic.message);
                fileset=henpeck::plugins::constructive_document(name,*checked.checked,limits);
            }else{
                auto checked=lp::dtt::check_serialized(bytes,limits);
                if(!checked)throw lp::Error(checked.diagnostic.message);
                fileset=henpeck::plugins::constructive_document(name,*checked.checked,limits);
            }
            if(!fs::create_directory(output))throw std::runtime_error("output directory already exists");
            for(const auto& item:fileset)write_file(output/item.first,item.second);
            return 0;
        }
        if(command=="dependent"&&files.size()==1){
            auto module=henpeck::DependentParser(read_file(files[0],limits.bytes),limits).parse();
            if(!output.empty()&&!fs::create_directory(output))throw std::runtime_error("output directory already exists");
            for(const auto& item:module.artifacts){
                bool extended=item.second.compare(0,5,"FHI1;")==0;
                std::cout<<"CHECKED "<<item.first<<" ["<<(extended?"FHI1":"FSD1")<<"]\n";
                if(!output.empty())write_file(output/(item.first+(extended?".fhi":".fsd")),item.second);
            }
            return 0;
        }
        if((command=="dtt"||command=="witness")&&files.size()==1){
            auto bytes=read_file(files[0],limits.bytes);
            if(bytes.compare(0,5,"FHI1;")==0){
                auto checked=Henpeck::inductive::check_serialized(bytes,limits);
                if(!checked){std::cerr<<checked.diagnostic.message<<"\n";return 1;}
                if(command=="witness")std::cout<<Henpeck::extraction::natural_witness(*checked.checked,limits).value<<"\n";
                else std::cout<<"CHECKED FHI1 dependent proof\n";
            }else{
                auto checked=lp::dtt::check_serialized(bytes,limits);
                if(!checked){std::cerr<<checked.diagnostic.message<<"\n";return 1;}
                if(command=="witness")std::cout<<Henpeck::extraction::natural_witness(*checked.checked,limits).value<<"\n";
                else std::cout<<"CHECKED FSD1 dependent proof\n";
            }
            return 0;
        }
        help();return 2;
    }catch(const std::exception& e){std::cerr<<"henpeck: "<<e.what()<<"\n";return 1;}
}
