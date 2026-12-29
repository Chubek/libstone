#include <quoinstone/document.hpp>
#ifdef QUOINSTONE_ENABLE_CCAMR
#include <quoinstone/trusted_scripts.hpp>
#include "../integrations/ccamr_document.hpp"
#endif
#ifdef QUOINSTONE_ENABLE_XTL
#include "../integrations/xtl_document.hpp"
#endif
#ifdef QUOINSTONE_ENABLE_QMR
#include "../integrations/qmr_document.hpp"
#endif
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

using namespace quoinstone::document;
namespace fs=std::filesystem;
int run_cli(int argc,char** argv,Compiler compiler){
    try{
        Options opts;std::string output;std::vector<std::string> files;bool trusted=false, trusted_txl=false, trusted_qmr=false, verbose=false, positional=false;
        std::vector<std::string> qmr_vars;
        for(int i=1;i<argc;++i){
            std::string a=argv[i];auto value=[&]{if(++i>=argc)throw std::invalid_argument("missing value for "+a);return std::string(argv[i]);};
            if(positional||a=="-"){files.push_back(a);continue;}
            if(a=="--"){positional=true;continue;}
            if(a=="--help"||a=="-h"){std::cout<<"Quoinstone 0.3 — programmable document compiler\nUsage: quointex|quoinlatex [options] INPUT...\n"
              "  -o, --outfile PATH       destination (or - for stdout)\n"
              "  -f, --output-format FMT  pdf, ps, dvi, fmt, html, xhtml, epub, md, text, docir, mathml\n"
               "  --texlib DIR            search this directory for TeX inputs\n"
               "  --tex-format NAME       load a Quoinstone .fmt from TEXFORMATS\n"
              "  --format-script PATH    load a .qlua or .qtxl format initializer\n"
               "  --semantic              compatibility option (semantic renderer is the default)\n"
              "  --font PATH             regular TrueType font\n"
              "  --math-font PATH        OpenType MATH TrueType font\n"
              "  --bold-font PATH        bold TrueType font\n"
              "  --italic-font PATH      italic TrueType font\n"
              "  --bold-italic-font PATH bold italic TrueType font\n"
              "  --mono-font PATH        monospace TrueType font\n"
              "  --language LANGUAGE     default language (e.g. fa)\n"
              "  --page-width PT --page-height PT --margin PT --font-size PT\n"
              "  --ragged                disable interword justification\n"
              "  --verify-smt            use bounded SMT line feasibility checking\n"
               "  --trusted-ccamr         enable CCAMR document scripts\n"
               "  --trusted-txl           enable Txl document scripts\n"
               "  --trusted-scripts       enable both document script languages\n"
              "  --trusted-qmr           execute input as a trusted Lua-backed QMR template\n"
              "  --qmr-var NAME=VALUE    set a string template value (requires --trusted-qmr)\n"
              "  --verbose               print output statistics\n";return 0;}
            if(a=="--version"){std::cout<<"Quoinstone 0.3.0\n";return 0;}
            if(a=="-o"||a=="--outfile"||a=="--output")output=value();
            else if(a=="-f"||a=="--output-format")opts.format=parse_format(value());
            else if(a=="--texlib")opts.texlib=value();
            else if(a=="--tex-format")opts.tex_format=value();
            else if(a=="--format-script")opts.format_script=value();
            else if(a=="--semantic")opts.semantic=true;
            else if(a=="--font")opts.font=value();
            else if(a=="--math-font")opts.math_font=value();
            else if(a=="--bold-font")opts.bold_font=value();
            else if(a=="--italic-font")opts.italic_font=value();
            else if(a=="--bold-italic-font")opts.bold_italic_font=value();
            else if(a=="--mono-font")opts.mono_font=value();
            else if(a=="--language")opts.language=value();
            else if(a=="--page-width"){opts.page_width=std::stod(value());opts.use_document_geometry=false;}
            else if(a=="--page-height"){opts.page_height=std::stod(value());opts.use_document_geometry=false;}
            else if(a=="--margin")opts.margin=std::stod(value());
            else if(a=="--font-size"){opts.font_size=std::stod(value());opts.use_document_font_size=false;}
            else if(a=="--max-pages")opts.max_pages=std::stoul(value());
            else if(a=="--ragged")opts.justify=false;
            else if(a=="--verify-smt")opts.verify_smt=true;
            else if(a=="--trusted-ccamr")trusted=true;
            else if(a=="--trusted-txl")trusted_txl=true;
            else if(a=="--trusted-scripts"){trusted=true;trusted_txl=true;}
            else if(a=="--trusted-qmr")trusted_qmr=true;
            else if(a=="--qmr-var")qmr_vars.push_back(value());
            else if(a=="--verbose"||a=="-v")verbose=true;
            else if(!a.empty()&&a[0]=='-')throw std::invalid_argument("unknown option "+a);
            else files.push_back(a);
        }
        if(files.empty())throw std::invalid_argument("no input; use - for stdin");
        if(files.size()>1&&!output.empty())throw std::invalid_argument("one output path cannot be used with multiple inputs");
        if(!qmr_vars.empty()&&!trusted_qmr)throw std::invalid_argument("--qmr-var requires --trusted-qmr");
        if(trusted_qmr){
#ifdef QUOINSTONE_ENABLE_QMR
            moonstone::qmr::Context context;
            for(const auto& item:qmr_vars){
                auto pos=item.find('=');
                if(pos==std::string::npos||pos==0)throw std::invalid_argument("--qmr-var requires NAME=VALUE");
                if(!context.emplace(item.substr(0,pos),item.substr(pos+1)).second)
                    throw std::invalid_argument("duplicate --qmr-var name");
            }
            quoinstone::integrations::enable_qmr_document(compiler,std::move(context),{},"<command-line-template>");
#else
            throw std::runtime_error("this build has no QMR adapter");
#endif
        }
        if(trusted){
#ifdef QUOINSTONE_ENABLE_CCAMR
            enable_ccamr(compiler);
            compiler.register_document_script("lua",quoinstone::integrations::evaluate_ccamr_document);
#else
            throw std::runtime_error("this build has no CCAMR adapter");
#endif
        }
        if (trusted_txl) {
#ifdef QUOINSTONE_ENABLE_XTL
            compiler.register_document_script("txl",quoinstone::integrations::evaluate_xtl_document);
#else
            throw std::runtime_error("this build has no Txl adapter");
#endif
        }
        for(auto& file:files){
            std::string text;
            auto job_options=opts;
            const auto extension=fs::path(file).extension();
            if(opts.format==Format::tex_format&&opts.format_script.empty()&&(extension==".qlua"||extension==".qtxl")){
                job_options.format_script=file;
            } else if(file=="-"){char buf[8192];while(std::cin.read(buf,sizeof buf)||std::cin.gcount()){text.append(buf,size_t(std::cin.gcount()));if(text.size()>8*1024*1024)throw std::runtime_error("input size exceeds limit");}if(!std::cin.eof())throw std::runtime_error("stdin read failed");}
            else{std::ifstream in(file,std::ios::binary|std::ios::ate);if(!in)throw std::runtime_error("cannot read "+file);auto n=in.tellg();if(n<0||n>8*1024*1024)throw std::runtime_error("input size exceeds limit");text.resize(size_t(n));in.seekg(0);if(!in.read(text.data(),n))throw std::runtime_error("cannot read "+file);}
            auto result=compiler.compile(text,job_options,file);if(!result)throw std::runtime_error(result.error);
            if(result.bytes.empty()&&(opts.format==Format::pdf||opts.format==Format::postscript||opts.format==Format::dvi)){
                if(verbose)std::cerr<<file<<": no pages of output\n";
                continue;
            }
            auto destination=output;if(destination.empty()){if(file=="-")destination="-";else {fs::path p(file);p.replace_extension(format_name(opts.format));destination=p.string();}}
            if(file!="-"&&destination!="-"&&fs::exists(destination)&&fs::equivalent(file,destination))throw std::runtime_error("refusing to overwrite source");
            if(destination=="-"){std::cout.write(result.bytes.data(),result.bytes.size());if(!std::cout)throw std::runtime_error("stdout write failed");}
            else write_atomic(destination,result.bytes);
            if(verbose)std::cerr<<file<<": "<<result.bytes.size()<<" bytes, "<<result.pages<<" paged-output pages\n";
        }return 0;
    }catch(const std::exception& e){std::cerr<<"quoinstone: "<<e.what()<<'\n';return 1;}
}
