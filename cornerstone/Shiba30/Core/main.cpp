#include <shiba30/frontend_manifest.hpp>
#include <shiba30_diag.h>
#include <iostream>
#include <string>
#include <vector>

using namespace shiba30::frontend;
namespace {
int writer(void* stream,const void* bytes,std::size_t n) noexcept {
    try{auto& out=*static_cast<std::ostream*>(stream);out.write(static_cast<const char*>(bytes),static_cast<std::streamsize>(n));return out?1:0;}
    catch(...){return 0;}
}
std::string stdin_bytes() {
    std::string s;char b[65536];
    while(std::cin.read(b,sizeof b)||std::cin.gcount()) {
        auto n=static_cast<std::size_t>(std::cin.gcount());
        if(n>(64u<<20)-s.size())throw profile_error("input exceeds 64 MiB");
        s.append(b,n);
    }
    if(std::cin.bad())throw profile_error("stdin read failed");
    return s;
}
}
int main(int argc,char**argv){
    try {
        auto r=standard_registry();
        options opt;std::string selected,input,describe;
        bool list=false,end_options=false;std::vector<std::string> loaded;
        for(int i=1;i<argc;++i) {
            std::string arg=argv[i];
            auto next=[&](){if(++i>=argc)throw profile_error("missing argument for "+arg);return std::string(argv[i]);};
            if(end_options){if(!input.empty())throw profile_error("multiple input files");input=arg;}
            else if(arg=="--")end_options=true;
            else if(arg=="--help"||arg=="-h") {
                std::cout<<"shiba-front --profile NAME [--manifest FILE] [input|-]\n"
                    "  --list-profiles  --describe NAME  --manifest FILE (repeatable)\n"
                    "  --analyze | --syntax-only  --no-preprocess  --no-scripts\n"
                    "  --target ast|cst|source|graph|linear|xml|lua|tcl|xtas\n"
                    "  --format json|sexpr|bson|yaml|raw  -o FILE\n"
                    "  --  end options (for input filenames beginning with -)\n";
                return 0;
            }else if(arg=="--manifest")loaded.push_back(load_manifest(r,next()));
            else if(arg=="--profile")selected=next();
            else if(arg=="--list-profiles")list=true;
            else if(arg=="--describe")describe=next();
            else if(arg=="--target")opt.target=next();
            else if(arg=="--format")opt.format=next();
            else if(arg=="--analyze")opt.semantic=true;
            else if(arg=="--syntax-only")opt.semantic=false;
            else if(arg=="--no-preprocess")opt.no_preprocess=true;
            else if(arg=="--no-scripts")opt.no_scripts=true;
            else if(arg=="--no-system-includes")opt.no_system_includes=true;
            else if(arg=="-o"){opt.path=next();opt.sink=opt.path=="-"?"memory":"file";}
            else if(arg=="-"||!arg.starts_with('-')){if(!input.empty())throw profile_error("multiple input files");input=arg;}
            else throw profile_error("unknown option: "+arg);
        }
        if(list){for(auto& n:r.profile_names())std::cout<<n<<(r.resolve(n).abstract?" (abstract)":"")<<'\n';return 0;}
        if(!describe.empty()){
            auto p=r.resolve(describe);std::cout<<"profile "<<p.name<<"\nlineage:";
            for(auto&n:p.lineage)std::cout<<' '<<n;
            std::cout<<"\npreprocessing: "<<(p.preprocess==preprocessing::c23?"c23":p.preprocess==preprocessing::none?"none":"custom")<<'\n';
            for(auto&[role,service]:p.services)std::cout<<role_name(role)<<": "<<service<<'\n';
            std::cout<<"extensions:";for(auto&n:p.extensions)std::cout<<' '<<n;
            std::cout<<"\ninstallation order:";for(auto&s:p.installation_order)std::cout<<' '<<s->name;std::cout<<'\n';
            return 0;
        }
        if(selected.empty())selected=loaded.empty()?"c23":loaded.back();
        if(input.empty())input="-";
        auto source=input=="-"?stdin_bytes():read_profile_file(input);
        auto result=r.compile(selected,source,input=="-"?"<stdin>":input,opt);
        if(!result.stdout_text().empty())std::cout<<result.stdout_text();
        // Native warning streams often contain a textual copy. Render the
        // structured catalog exactly once whenever records are available.
        if(sh_diag_count(result.native())) {
            for(std::size_t i=0;i<sh_diag_count(result.native());++i)
                if(!sh_diag_render(result.native(),i,SH_DIAG_TEXT,writer,&std::cerr))throw profile_error("diagnostic render failed");
        }else if(!result.stderr_text().empty())std::cerr<<result.stderr_text();
        if(!result.ok()){std::cerr<<"shiba-front: "<<result.error()<<'\n';return 1;}
        if(opt.sink=="memory"){auto output=result.output();std::cout.write(output.data(),output.size());}
        return std::cout?0:1;
    } catch(const std::exception&e){std::cerr<<"shiba-front: "<<e.what()<<'\n';return 2;}
}
