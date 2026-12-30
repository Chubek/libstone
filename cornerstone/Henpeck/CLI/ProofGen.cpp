#include "ProofGen.hpp"
#include "../Extraction/ProofGen/Pipeline.hpp"
#include "../Extraction/ProofGen/Arguments.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>

namespace henpeck::cli {
namespace {
namespace pg=Henpeck::proofgen;
namespace fs=std::filesystem;
std::string read(const fs::path& path,pg::Limits l={}){
    std::ifstream in(path,std::ios::binary);if(!in)throw pg::Error("cannot open "+path.string());
    std::string out;char buf[8192];
    while(in){in.read(buf,sizeof buf);auto n=static_cast<std::size_t>(in.gcount());
        pg::bounded(n<=l.bytes-out.size(),"input byte limit");out.append(buf,n);}
    pg::require(in.eof()&&!in.bad(),"file read failed");return out;
}
void write(const fs::path& path,std::string_view data){
    std::ofstream out(path,std::ios::binary|std::ios::trunc);if(!out)throw pg::Error("cannot create "+path.string());
    out.write(data.data(),static_cast<std::streamsize>(data.size()));out.close();pg::require(bool(out),"file write failed");
}
std::string type_text(const pg::Type& t){
    std::string out=pg::type_name(t.kind);
    if(!t.name.empty())out+=" "+t.name;
    if(!t.args.empty()){out+="(";for(std::size_t i=0;i<t.args.size();++i){if(i)out+=", ";out+=type_text(t.args[i]);}out+=")";}
    return out;
}
void report(const pg::PipelineArtifact& a){
    auto& e=pg::entry(a.compilation.verified.output);
    std::cout<<"CHECKED "<<pg::origin_name(a.origin)<<" + IR transformations; target "
             <<a.compilation.target.target<<" assurance "<<pg::assurance_name(a.compilation.target.assurance)<<"\n";
    std::cout<<"entry "<<e.name<<" (";
    for(std::size_t i=0;i<e.params.size();++i){if(i)std::cout<<", ";std::cout<<e.params[i].name<<": "<<type_text(e.params[i].type);}
    std::cout<<") -> "<<type_text(e.result)<<"\n"
             <<"passes "<<a.compilation.verified.passes.size()<<", rewrites "<<a.compilation.verified.steps.size()<<"\n"
             <<a.compilation.target.contract<<"\n";
}
void publish(const pg::PipelineArtifact& a,const fs::path& out){
    pg::require(pg::replay_pipeline(a),"pipeline replay disagrees before publication");
    pg::require(fs::create_directory(out),"output directory already exists");
    try{
        fs::permissions(out,fs::perms::owner_all,fs::perm_options::replace);
        write(out/"proofgen.hppg",pg::serialize_pipeline(a));
        write(out/"source.hpir",pg::serialize(a.compilation.verified.input));
        write(out/"optimized.hpir",pg::serialize(a.compilation.verified.output));
        write(out/"passes.hpv",pg::serialize_verified(a.compilation.verified));
        write(out/"target.hpgt",pg::serialize_target(a.compilation.target));
        write(out/"source.original",a.source);
        if(!a.source_evidence.empty())write(out/"source.evidence",a.source_evidence);
        if(!a.profile.empty())write(out/"profile.txt",a.profile);
        std::string names;for(auto& f:a.compilation.verified.output.functions){names+=f.name+" (";for(std::size_t i=0;i<f.params.size();++i){if(i)names+=", ";names+=type_text(f.params[i].type);}names+=") -> "+type_text(f.result)+"\n";}
        write(out/"interface.txt",names);
        write(out/"assurance.txt",std::string(pg::origin_name(a.origin))+"\n"+pg::assurance_name(a.compilation.target.assurance)+"\n"+a.compilation.target.contract+"\n");
        fs::create_directory(out/"target");
        for(auto& [name,bytes]:a.compilation.target.files){pg::require(pg::safe_artifact_name(name),"unsafe file");auto file=out/"target"/fs::path(name);fs::create_directories(file.parent_path());write(file,bytes);}
    }catch(...){std::error_code ec;fs::remove_all(out,ec);throw;}
}
void external(const pg::PipelineArtifact& a,const fs::path& dir,pg::Limits l={}){
    pg::require(fs::is_directory(fs::symlink_status(dir)),"artifact directory missing or symlinked");
    std::set<std::string> seen;
    std::size_t visited=0;
    for(auto it=fs::recursive_directory_iterator(dir);it!=fs::recursive_directory_iterator();++it){
        pg::bounded(++visited<=l.nodes&&static_cast<std::size_t>(it.depth())<=l.depth,"external artifact directory limit");
        auto& item=*it;
        pg::require(!item.is_symlink(),"symlink in external artifacts");
        if(item.is_directory())continue;
        pg::require(item.is_regular_file(),"nonregular external artifact");
        auto name=item.path().lexically_relative(dir).generic_string();
        auto f=a.compilation.target.files.find(name);
        pg::require(f!=a.compilation.target.files.end()&&read(item.path(),l)==f->second,"external artifact bytes mismatch");
        seen.insert(name);
    }
    pg::require(seen.size()==a.compilation.target.files.size(),"missing external artifacts");
}
void usage(){
    std::cout<<"henpeck proofgen targets\n"
        "henpeck proofgen extract PROOF.fsd|PROOF.fhi --target NAME --out NEW-DIR [--profile FILE]\n"
        "henpeck proofgen synth QUERY.sl --height N --target NAME --out NEW-DIR [--profile FILE]\n"
        "henpeck proofgen hol THEORY.fst PROOF.fsp SYMBOL --target NAME --out NEW-DIR\n"
        "  generation commands accept --dag FILE (pass-name parent-ordinal per line)\n"
        "henpeck proofgen compile PROGRAM.hpir --target NAME --out NEW-DIR [--profile FILE]\n"
        "henpeck proofgen compiler-demo --target NAME --out NEW-DIR [--profile FILE]\n"
        "henpeck proofgen replay BUNDLE.hppg [--source FILE] [--target NAME] [--artifacts DIR]\n"
        "henpeck proofgen run BUNDLE.hppg [--entry FUNCTION] [ARG ...]\n"
        "henpeck proofgen profile-default\n"
        "henpeck proofgen parse-target PROFILE SOURCE --out NEW-FILE\n";
}
}
int proofgen(int argc,char** argv){
    try{
        if(argc<2||std::string_view(argv[1])=="--help"){usage();return argc<2?2:0;}
        std::string command=argv[1],target,profile,source,artifact_dir,selected_entry;fs::path output;
        std::vector<std::string> positional;std::size_t height=3;std::optional<std::vector<pg::PassPlan>> dag;
        for(int i=2;i<argc;++i){
            std::string arg=argv[i];
            auto next=[&](){if(++i>=argc)throw pg::Error("missing argument for "+arg);return std::string(argv[i]);};
            if(arg=="--target")target=next();
            else if(arg=="--profile")profile=pg::describe_profile(pg::parse_profile(read(next())));
            else if(arg=="--out")output=next();
            else if(arg=="--source")source=next();
            else if(arg=="--artifacts")artifact_dir=next();
            else if(arg=="--entry")selected_entry=next();
            else if(arg=="--dag")dag=pg::parse_pass_plan(read(next()));
            else if(arg=="--height"){
                auto value=next();auto r=std::from_chars(value.data(),value.data()+value.size(),height);
                pg::require(r.ec==std::errc{}&&r.ptr==value.data()+value.size()&&height>0&&height<=64,"invalid synthesis height");
            }else if(arg=="--"){for(++i;i<argc;++i)positional.emplace_back(argv[i]);break;}
            else if(arg.rfind("--",0)==0)throw pg::Error("unknown option "+arg);
            else positional.push_back(std::move(arg));
        }
        if(command=="targets"&&positional.empty()){
            auto registry=pg::pipeline_targets(profile);for(auto& n:registry.names()){
                auto& t=registry.find(n);std::cout<<n<<"\t"<<pg::assurance_name(t.assurance)<<"\t"<<t.contract<<"\n";}
            return 0;
        }
        if(command=="profile-default"&&positional.empty()){std::cout<<pg::describe_profile(pg::Profile{});return 0;}
        if(command=="parse-target"&&positional.size()==2&&!output.empty()){
            pg::require(!fs::exists(output),"output file exists");
            auto p=pg::parse_profile_program(read(positional[1]),pg::parse_profile(read(positional[0])));
            write(output,pg::serialize(p));return 0;
        }
        if((command=="replay"||command=="run")&&!positional.empty()){
            auto bundle=fs::path(positional[0]);auto a=pg::deserialize_pipeline(read(bundle));
            if(!source.empty())pg::require(read(source)==a.source,"expected original source mismatch");
            if(!target.empty())pg::require(target==a.compilation.target.target,"expected target mismatch");
            if(!profile.empty())pg::require(profile==a.profile,"expected target profile mismatch");
            if(command=="replay"){
                pg::require(positional.size()==1,"unexpected replay argument");
                if(!artifact_dir.empty())external(a,artifact_dir);
                else {auto sibling=bundle.parent_path()/"target";if(fs::exists(sibling))external(a,sibling);}
                report(a);return 0;
            }
            std::vector<std::string> args(positional.begin()+1,positional.end());
            auto p=a.compilation.verified.output;
            if(!selected_entry.empty()){(void)pg::function(p,selected_entry);p.entry=selected_entry;}
            std::cout<<pg::show(pg::evaluate(p,pg::parse_arguments(p,args)))<<"\n";return 0;
        }
        if(!target.empty()&&!output.empty()){
            std::optional<pg::PipelineArtifact> a;
            if(command=="extract"&&positional.size()==1)a=pg::extract_pipeline(read(positional[0]),target,profile,{},dag?&*dag:nullptr);
            else if(command=="synth"&&positional.size()==1)a=pg::synthesize_pipeline(read(positional[0]),height,target,profile,{},dag?&*dag:nullptr);
            else if(command=="compile"&&positional.size()==1)a=pg::compile_ir_pipeline(pg::deserialize(read(positional[0])),target,profile,{},dag?&*dag:nullptr);
            else if(command=="compiler-demo"&&positional.empty())a=pg::verified_compiler_pipeline(target,profile,{},dag?&*dag:nullptr);
            else if(command=="hol"&&positional.size()==3)a=pg::hol_pipeline(read(positional[0]),read(positional[1]),positional[2],target,profile,{},dag?&*dag:nullptr);
            if(a){publish(*a,output);report(*a);return 0;}
        }
        usage();return 2;
    }catch(const pg::Error& e){
        std::cerr<<"ProofGen: "<<e.what()<<"\n";return e.status()==pg::Status::Unknown||e.status()==pg::Status::ResourceLimit?3:1;
    }catch(const std::exception& e){std::cerr<<"ProofGen: "<<e.what()<<"\n";return 1;}
}
}
