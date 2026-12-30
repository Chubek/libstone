#include "Frontend/Frontend.hpp"
#include "Synthesis.hpp"
#include "Normalize.hpp"
#include "ProofGen.hpp"
#include "Algorithms/Tactics.hpp"
#include "Frontend/Dependent.hpp"
#include "Frontend/Language.hpp"
#include "Plugins/QuoinTeX/Constructive.hpp"
#include "Extraction/Extract.hpp"
#include "SDK/Embedding.hpp"
#include "SDK/NativeLoader.hpp"
#include "ChickenML/Extension.hpp"
#ifdef HENPECK_WITH_CCAMR
#include "Extensions/CCAMR/LHenpeck.hpp"
#endif
#ifdef HENPECK_WITH_XTL
#include "Extensions/Xtl/LHenpeck.hpp"
#endif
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
    if(!in.eof()||in.bad())throw std::runtime_error("read failed");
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
                 "  check extensions: --native-plugin NAME SO | --ccamr NAME LUA | --xtl NAME XTL\n"
                 "                    --chicken NAME RUNTIME PARSER SOURCE | --chicken-plan NAME FILE\n"
                 "henpeck algorithms\n"
                 "henpeck proofgen --help\n"
                 "henpeck synth [--height N] [--out NEW-DIRECTORY] FILE.sl\n"
                 "henpeck synth-joint [--height N] [--out NEW-DIRECTORY] FILE.sl\n"
                 "henpeck synth-replay FILE.sl EXHAUSTION.hse\n"
                 "henpeck synth-joint-replay --height N FILE.sl EVIDENCE.hge\n"
                 "henpeck synth-native [--height N] [--out NEW-DIRECTORY] FILE.sl [COST.hcp]\n"
                 "henpeck synth-native-replay --height N FILE.sl COST.hcp EVIDENCE.hge\n"
                 "henpeck synth-x86 [--height N] [--out NEW-DIRECTORY] FILE.sl\n"
                 "henpeck synth-x86-replay FILE.sl CANDIDATE.fsp MACHINE.hxm MACHINE.bin\n"
                 "henpeck replay [--details] [--no-classical] [--allow-axiom NAME] THEORY.fst PROOF.fsp\n"
                 "henpeck dependent [--out NEW-DIRECTORY] FILE.hdt\n"
                 "henpeck dtt PROOF.fsd|PROOF.fhi\n"
                 "henpeck witness PROOF.fsd|PROOF.fhi\n"
                 "henpeck normalize --out NEW-DIRECTORY SOURCE [ARGUMENT-ARTIFACT | --fst | --snd]...\n"
                 "henpeck generate --out NEW-DIRECTORY FILE.hlang\n"
                 "henpeck eval FILE.hlang EXPRESSION\n"
                 "henpeck canonicalize FILE.hlang EXPRESSION\n"
                 "henpeck tex [--no-classical] [--allow-axiom NAME] --out NEW-DIRECTORY THEORY.fst PROOF.fsp...\n"
                 "henpeck dtt-tex --out NEW-DIRECTORY PROOF.fsd|PROOF.fhi\n";
}
int main(int argc,char** argv){
    if(argc==1||std::string(argv[1])=="--help"){help();return argc==1?2:0;}
    try{
        std::string command=argv[1];
        if(command=="proofgen")return henpeck::cli::proofgen(argc-1,argv+1);
        lp::Limits limits;
        lp::Policy policy;
        lp::Logic logic=lp::Logic::ClassicalHOL;
        bool replay_details=false;std::size_t synthesis_height=5;
        std::vector<std::string> files;fs::path output;
        std::vector<henpeck::cli::NormalizeStep> normalize_steps;
        const auto positional=[&](std::string value){
            if(command=="normalize"&&!files.empty())normalize_steps.emplace_back(fs::path(std::move(value)));
            else files.push_back(std::move(value));
        };
        struct ExtensionSpec { std::string kind,name,path,parser,source; };
        std::vector<ExtensionSpec> extensions;
        for(int i=2;i<argc;++i){
            std::string arg=argv[i];
            if(arg=="--intuitionistic"&&command=="check"){logic=lp::Logic::IntuitionisticHOL;policy.allow_classical=false;}
            else if(arg=="--details"&&command=="replay")replay_details=true;
            else if(arg=="--no-classical"&&(command=="replay"||command=="tex"))policy.allow_classical=false;
            else if(arg=="--allow-axiom"&&(command=="check"||command=="replay"||command=="tex")&&i+1<argc){lp::check_name(argv[++i]);policy.allowed_axioms.insert(argv[i]);}
            else if(arg=="--height"&&(command=="synth"||command=="synth-joint"||command=="synth-joint-replay"||command=="synth-native"||command=="synth-native-replay"||command=="synth-x86")&&i+1<argc){
                std::string n=argv[++i];lp::require(!n.empty()&&n.size()<=2&&n.find_first_not_of("0123456789")==std::string::npos,"invalid synthesis height");
                synthesis_height=std::stoul(n);lp::require(synthesis_height>0&&synthesis_height<=32,"invalid synthesis height");
            }
            else if(arg=="--out"&&(command=="check"||command=="dependent"||command=="generate"||command=="tex"||command=="dtt-tex"||command=="synth"||command=="synth-joint"||command=="synth-native"||command=="synth-x86"||command=="normalize")&&i+1<argc)output=argv[++i];
            else if(command=="normalize"&&(arg=="--fst"||arg=="--snd")){
                lp::require(!files.empty(),"normalization projection must follow the source artifact");
                using Projection=henpeck::cli::NormalizeProjection;
                normalize_steps.emplace_back(arg=="--fst"?Projection::First:Projection::Second);
            }
            else if(command=="check"&&(arg=="--native-plugin"||arg=="--ccamr"||arg=="--xtl"||arg=="--chicken-plan")&&i+2<argc){
                std::string n=argv[++i],path=argv[++i];extensions.push_back({arg,std::move(n),std::move(path),{}, {}});
            }
            else if(command=="check"&&arg=="--chicken"&&i+4<argc){
                std::string n=argv[++i],runtime=argv[++i],parser=argv[++i],source=argv[++i];
                extensions.push_back({arg,std::move(n),std::move(runtime),std::move(parser),std::move(source)});
            }
            else if(arg=="--"){while(++i<argc)positional(argv[i]);break;}
            else if(!arg.empty()&&arg[0]=='-')throw std::runtime_error("unknown or incomplete option "+arg);
            else positional(std::move(arg));
        }
        if(command=="algorithms"&&files.empty()){
            for(const auto& family:henpeck::algorithms::families()){
                std::cout<<family.name<<"\n"
                         <<"  SDK: <Algorithms/"<<family.header<<">\n"
                         <<"  Evidence: "<<family.evidence<<"\n";
                if(*family.tactics)std::cout<<"  Tactics: "<<family.tactics<<"\n";
            }
            std::cout<<"Portfolio tactic: algorithm_solve\n";
            return 0;
        }
        if(command=="normalize"&&!files.empty()&&!output.empty())return henpeck::cli::normalize(files.front(),normalize_steps,output);
        if((command=="synth-replay"||command=="synth-joint-replay")&&files.size()==2)
            return henpeck::cli::synth_replay(files[0],files[1],command=="synth-joint-replay",synthesis_height);
        if(command=="synth-native"&&(files.size()==1||files.size()==2))
            return henpeck::cli::synth_native(files[0],files.size()==2?fs::path(files[1]):fs::path{},output,synthesis_height);
        if(command=="synth-native-replay"&&files.size()==3)
            return henpeck::cli::synth_native_replay(files[0],files[1],files[2],synthesis_height);
        if(command=="synth-x86"&&files.size()==1)
            return henpeck::cli::synth_x86(files[0],output,synthesis_height);
        if(command=="synth-x86-replay"&&files.size()==4)
            return henpeck::cli::synth_x86_replay(files[0],files[1],files[2],files[3]);
        if(command=="synth-joint"&&files.size()==1)return henpeck::cli::synth_joint(files[0],output,synthesis_height);
        if(command=="synth"&&files.size()==1)return henpeck::cli::synth(files[0],output,synthesis_height);
        if(command=="check"){
            if(files.empty())throw std::runtime_error("no source modules");
            henpeck::Session session(logic,policy,limits);
            henpeck::algorithms::register_tactics(session);
            for(const auto& ext:extensions){
                auto registry=std::make_shared<Henpeck::sdk::Registry>();
                std::string provider=ext.name;
                if(ext.kind=="--native-plugin"){
#if defined(__unix__) || defined(__APPLE__)
                    Henpeck::sdk::load_native(*registry,ext.path);
                    auto names=registry->names(Henpeck::sdk::Role::Prover);
                    lp::require(names.size()==1,"selected native plugin must provide one prover");
                    provider=names.front();
#else
                    throw lp::Error("native plugin loading unavailable on this host");
#endif
                }else if(ext.kind=="--ccamr"){
#ifdef HENPECK_WITH_CCAMR
                    Henpeck::sdk::ccamr_adapter::add_script(*registry,provider,HENPECK_PLUGIN_PROVER,read_file(ext.path,limits.bytes));
#else
                    throw lp::Error("CCAMR support not built");
#endif
                }else if(ext.kind=="--chicken-plan"){
                    auto plan=read_file(ext.path,Henpeck::ChickenML::plan_bytes);
                    (void)Henpeck::ChickenML::decode_plan(plan);
                    Henpeck::ChickenML::register_plan_producer(*registry,provider,[plan=std::move(plan)](const auto&){return std::optional<std::string>(plan);});
                }else if(ext.kind=="--chicken"){
#if defined(__unix__) || defined(__APPLE__)
                    Henpeck::ChickenML::Module module;
                    module.runtime=ext.path;module.parser=ext.parser;module.source=ext.source;
                    Henpeck::ChickenML::register_script(*registry,provider,std::move(module));
#else
                    throw lp::Error("ChickenML process host unavailable on this platform");
#endif
                }else{
#ifdef HENPECK_WITH_XTL
                    Henpeck::sdk::xtl_adapter::add_trusted_script(*registry,provider,HENPECK_PLUGIN_PROVER,read_file(ext.path,limits.bytes));
#else
                    throw lp::Error("Xtl support not built");
#endif
                }
                henpeck::bind_extension(session,registry,provider,ext.name);
            }
            henpeck::Workspace workspace{std::move(session)};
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
            if(replay_details&&checked){
                std::cout<<"Judgment: "<<lp::print(checked.theorem->judgment())<<"\n";
                std::cout<<"Declared axioms used:";
                const auto& dependencies=checked.theorem->dependencies();
                if(dependencies.empty())std::cout<<" none";
                for(const auto& name:dependencies)std::cout<<" "<<name;
                std::cout<<"\n";
            }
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
        if((command=="eval"||command=="canonicalize")&&files.size()==2){
            auto module=henpeck::LanguageParser(read_file(files[0],limits.bytes),limits).parse();
            henpeck::plugins::DSLGen dsl(module.language);
            if(command=="canonicalize"){
                std::cout<<dsl.canonicalize(files[1])<<"\n";
                return 0;
            }
            auto value=dsl.evaluate(files[1]);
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
