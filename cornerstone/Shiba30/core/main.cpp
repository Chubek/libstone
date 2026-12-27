#include <shiba30/frontend_manifest.hpp>
#include <shiba30/diagnostic_products.hpp>
#include <charconv>
#include <shiba30_diag.h>
#include <shiba30_features.h>
#include <shiba30_policy.h>
#include <shiba30_repair.h>
#include <shiba30_semantic.h>
#include <iostream>
#include <string>
#include <vector>

using namespace shiba30::frontend;
namespace {
int writer(void* stream,const void* bytes,std::size_t n) noexcept {
    try{auto& out=*static_cast<std::ostream*>(stream);out.write(static_cast<const char*>(bytes),static_cast<std::streamsize>(n));return out?1:0;}
    catch(...){return 0;}
}
const char* semantic_name(sh_semantic_state status) {
    switch(status) {
      case SH_SEMANTIC_CHECKED:return "checked";
      case SH_SEMANTIC_INVALID:return "invalid";
      case SH_SEMANTIC_INCOMPLETE:return "incomplete";
      case SH_SEMANTIC_STALE:return "stale";
      default:return "not-run";
    }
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
    std::string diagnostic_format="text";bool repairs=false;
    try {
        auto r=standard_registry();
        options opt;std::string selected,input,describe;
        bool list=false,end_options=false,report_status=false,require_checked=false,capabilities=false,trace_pipeline=false;
        std::optional<std::size_t> repair_index;std::vector<std::string> loaded;
        for(int i=1;i<argc;++i) {
            std::string arg=argv[i];
            auto next=[&](){if(++i>=argc)throw profile_error("missing argument for "+arg);return std::string(argv[i]);};
            if(end_options){if(!input.empty())throw profile_error("multiple input files");input=arg;}
            else if(arg=="--")end_options=true;
            else if(arg=="--help"||arg=="-h") {
                std::cout<<"shiba-front --profile NAME [--manifest FILE] [input|-]\n"
                    "  --list-profiles  --describe NAME  --manifest FILE (repeatable)\n"
                    "  --analyze | --syntax-only  --no-preprocess  --no-scripts\n"
                    "  --diagnostics text|json|lsp --repairs [--repair-index N]\n"
                    "  --semantic-status --require-checked\n"
                    "  --capabilities --restricted --relinquish-after STAGE --trace-pipeline\n"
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
            else if(arg=="--semantic-status")report_status=true;
            else if(arg=="--capabilities")capabilities=true;
            else if(arg=="--restricted")opt.policy=sh_restricted_policy();
            else if(arg=="--trace-pipeline")trace_pipeline=true;
            else if(arg=="--relinquish-after")opt.relinquish_after=next();
            else if(arg=="--require-checked"){opt.semantic=true;require_checked=true;}
            else if(arg=="--diagnostics"){diagnostic_format=next();if(diagnostic_format!="json"&&diagnostic_format!="text"&&diagnostic_format!="lsp")throw profile_error("unknown diagnostic format");}
            else if(arg=="--repairs")repairs=true;
            else if(arg=="--repair-index"){
                auto value=next();std::size_t index{};auto [end,ec]=std::from_chars(value.data(),value.data()+value.size(),index);
                if(ec!=std::errc{}||end!=value.data()+value.size())throw profile_error("invalid repair diagnostic index");
                repairs=true;repair_index=index;
            }
            else if(arg=="--no-preprocess")opt.no_preprocess=true;
            else if(arg=="--no-scripts")opt.no_scripts=true;
            else if(arg=="--no-system-includes")opt.no_system_includes=true;
            else if(arg=="-o"){opt.path=next();opt.sink=opt.path=="-"?"memory":"file";}
            else if(arg=="-"||!arg.starts_with('-')){if(!input.empty())throw profile_error("multiple input files");input=arg;}
            else throw profile_error("unknown option: "+arg);
        }
        if(capabilities) {
            std::cout<<"provider-abi "<<sh_provider_abi_version()<<'\n';
            for(const auto* capability:{"core","language.c23","script.lua","script.tcl","native.plugins","parser.external","parser.tria","ast.asdl"})
                std::cout<<capability<<": "<<(sh_has_capability(capability)?"yes":"no")<<'\n';
            return 0;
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
        if(selected.empty()) {
            if(!loaded.empty())selected=loaded.back();
            else if(sh_has_capability("language.c23"))selected="c23";
            else throw profile_error("select a profile; built-in C23 is unavailable");
        }
        if(input.empty())input="-";
        auto source=input=="-"?stdin_bytes():read_profile_file(input);
        if(require_checked && opt.sink!="memory")throw profile_error("--require-checked currently requires memory delivery; redirect stdout after checking exit status");
        if(require_checked && opt.semantic==false)throw profile_error("--require-checked conflicts with --syntax-only");
        if(trace_pipeline&&(diagnostic_format!="text"||repairs))throw profile_error("--trace-pipeline requires text diagnostic mode");
        if(opt.relinquish_after&&opt.sink!="memory")throw profile_error("--relinquish-after transfers the artifact to stdout; omit -o");
        auto result=r.compile(selected,source,input=="-"?"<stdin>":input,opt);
        if(!result.stdout_text().empty())std::cout<<result.stdout_text();
        // A structured mode is a single JSON document, never mixed with native
        // text diagnostics or a separate host error on the same stream.
        const bool structured=diagnostic_format!="text"||repairs;
        if(structured) {
            auto report=shiba30::products::capture(result,repairs,repair_index);
            if(require_checked && report.ok && report.semantics!=SH_SEMANTIC_CHECKED) {
                report.ok=false;
                report.error="complete semantic checking required; got "+std::string(semantic_name(report.semantics));
            }
            std::cerr<<(diagnostic_format=="lsp"?shiba30::products::render_lsp(report):shiba30::products::render_json(report))<<'\n';
        } else {
            if(sh_diag_count(result.native())) {
                for(std::size_t i=0;i<sh_diag_count(result.native());++i)
                    if(!sh_diag_render(result.native(),i,SH_DIAG_TEXT,writer,&std::cerr))throw profile_error("diagnostic render failed");
            }else if(!result.stderr_text().empty())std::cerr<<result.stderr_text();
            if(report_status)std::cerr<<"semantic-status: "<<semantic_name(result.semantic_status())<<'\n';
            if(trace_pipeline)for(const auto& record:result.pipeline_trace())
                std::cerr<<"stage "<<record.name<<" ("<<artifact_name(record.level)<<", "<<(record.builtin?"builtin":"custom")<<")\n";
            if(trace_pipeline&&result.relinquished())std::cerr<<"relinquished after "<<result.handoff_stage()<<'\n';
        }
        if(!result.ok()){if(!structured)std::cerr<<"shiba-front: "<<result.error()<<'\n';return 1;}
        if(require_checked && result.semantic_status()!=SH_SEMANTIC_CHECKED) {
            if(!structured)std::cerr<<"shiba-front: complete semantic checking required; got "<<semantic_name(result.semantic_status())<<'\n';
            return 1;
        }
        if(result.relinquished()) {
            if(!result.handoff_bytes_available()) {
                if(!structured)std::cerr<<"shiba-front: relinquished artifact is not available as a bounded byte snapshot\n";
                return 1;
            }
            auto bytes=result.handoff_bytes();
            std::cout.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
        } else if(opt.sink=="memory"){auto output=result.output();std::cout.write(output.data(),output.size());}
        return std::cout?0:1;
    } catch(const std::exception&e){
        if(diagnostic_format!="text"||repairs){
            shiba30::products::report report;report.error=e.what();
            std::cerr<<(diagnostic_format=="lsp"?shiba30::products::render_lsp(report):shiba30::products::render_json(report))<<'\n';
        }else std::cerr<<"shiba-front: "<<e.what()<<'\n';
        return 2;
    }
}
