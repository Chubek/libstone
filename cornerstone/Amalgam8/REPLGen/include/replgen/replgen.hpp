#pragma once
#include "terminal.hpp"
#include "native.hpp"
#include <fstream>
namespace replgen {
inline std::filesystem::path state_path(std::string_view name) {
    std::filesystem::path base;
    if(const char* x=std::getenv("XDG_STATE_HOME");x&&*x)base=x;
    else if(const char* h=std::getenv("HOME");h&&*h)base=std::filesystem::path(h)/".local/state";
    if(!base.is_absolute())return {};
    auto dir=base/"replgen"/std::string(name);
    // Last path component is created private; History independently validates it.
    std::filesystem::create_directories(dir.parent_path());
    if(::mkdir(dir.c_str(),0700)&&errno!=EEXIST)throw std::runtime_error("cannot create state directory");
    return dir/"suggest.zdb";
}
using Configure=std::function<void(Registry&)>;
inline int run(int argc,char** argv,Factory make,Settings settings={},std::string name="repl",Configure configure={}){
    bool plain=false,check=false,private_mode=false,explicit_db=false;
    std::optional<std::string> eval;
    std::filesystem::path db;
    std::vector<std::filesystem::path> plugins;
    struct Script { std::string engine,name;std::filesystem::path file; };
    std::vector<Script> scripts;
    for(int i=1;i<argc;++i){
        std::string_view arg=argv[i];
        if(arg=="--help"||arg=="-h"){std::cout<<name<<" [--plain] [--eval SOURCE|--check SOURCE] [--history-db PATH|--no-history] [--plugin FILE] [--directive ENGINE NAME FILE]\n";return 0;}
        if(arg=="--version"){std::cout<<name<<" (REPLGen SDK "<<sdk_version<<")\n";return 0;}
        if(arg=="--plain")plain=true;
        else if(arg=="--no-history")private_mode=true;
        else if(arg=="--directive"){if(i+3>=argc){std::cerr<<"expected engine, directive name and file\n";return 2;}scripts.push_back({argv[i+1],argv[i+2],argv[i+3]});i+=3;}
        else if(arg=="--plugin"){if(++i==argc){std::cerr<<"missing plugin path\n";return 2;}plugins.emplace_back(argv[i]);}
        else if(arg=="--eval"||arg=="--check"){
            if(eval||i+1==argc){std::cerr<<"expected one source argument\n";return 2;}check=arg=="--check";eval=argv[++i];
        }else if(arg=="--history-db"){if(++i==argc){std::cerr<<"missing database path\n";return 2;}db=argv[i];explicit_db=true;}
        else{std::cerr<<"unknown option "<<arg<<'\n';return 2;}
    }
    if(private_mode&&explicit_db){std::cerr<<"conflicting history options\n";return 2;}
    try{
        if(eval){
            if(!plugins.empty()||!scripts.empty())throw std::runtime_error("--eval/--check do not load directives");
            if(eval->size()>max_input)throw std::runtime_error("input size limit");
            auto lang=make();if(!lang)throw std::runtime_error("missing language");
            auto a=checked_analysis(*lang,*eval);
            if(a.state!=ParseState::complete){std::cerr<<a.diagnostic<<'\n';return 1;}
            if(check)return 0;
            std::atomic_bool cancelled{false};std::size_t remaining=max_output;
            auto r=lang->evaluate(*eval,{[&](std::string_view s){auto n=std::min(s.size(),remaining);std::cout.write(s.data(),static_cast<std::streamsize>(n));remaining-=n;},cancelled});
            (r.ok?std::cout:std::cerr)<<r.text<<'\n';return r.ok?0:1;
        }
        auto* term=std::getenv("TERM");
        plain=plain||!::isatty(STDIN_FILENO)||!::isatty(STDOUT_FILENO)||(term&&std::string_view(term)=="dumb");
        std::unique_ptr<Workspace> work;
        try{
            if(!private_mode&&!explicit_db&&!plain)db=state_path(name);
            work=std::make_unique<Workspace>(make,settings,db);
        }catch(const std::exception& e){
            if(explicit_db)throw;
            std::cerr<<"REPLGen: persistent history unavailable: "<<e.what()<<'\n';
            work=std::make_unique<Workspace>(make,settings);
        }
        if(private_mode){work->settings.history=false;work->settings.suggestions=false;}
        if(configure)configure(work->registry);
        for(auto& path:plugins)load_native(work->registry,path);
        for(auto& script:scripts){
            std::ifstream in(script.file,std::ios::binary);
            if(!in)throw std::runtime_error("cannot read directive file");
            std::string source(max_input+1,'\0');in.read(source.data(),static_cast<std::streamsize>(source.size()));
            source.resize(static_cast<std::size_t>(in.gcount()));
            if(source.size()>max_input||in.bad())throw std::runtime_error("directive file exceeds limit or read failed");
            work->registry.script(script.engine,std::move(script.name),std::move(source));
        }
        if(plain){
            auto& w=*work;
            for(std::string line;;){
                auto& s=w.current();
                if(::isatty(STDIN_FILENO))std::cout<<(s.editor.text.empty()?w.settings.prompt:w.settings.continuation)<<std::flush;
                if(!std::getline(std::cin,line)){
                    if(!s.editor.text.empty()){std::cerr<<"incomplete input at EOF\n";return 1;}
                    return 0;
                }
                if(line.size()>max_input||s.editor.text.size()+line.size()+1>max_input)throw std::runtime_error("input size limit");
                if(!s.editor.text.empty())s.editor.insert("\n");
                s.editor.insert(line);
                auto source=s.editor.text;
                if(source.starts_with(w.settings.directive_prefix)&&source.find('\n')==source.npos){
                    s.editor.clear();w.command(s,std::string_view(source).substr(w.settings.directive_prefix.size()));
                    if(w.quit)return 0;
                    auto& active=w.current();for(auto& x:active.log)std::cout<<x<<'\n';active.clear_log();continue;
                }
                auto a=w.analyze(s);
                if(a.state==ParseState::incomplete)continue;
                if(a.state==ParseState::invalid){std::cerr<<a.diagnostic<<'\n';s.editor.clear();if(!::isatty(STDIN_FILENO))return 1;continue;}
                std::size_t remaining=max_output;s.cancelled=false;
                auto result=s.language->evaluate(source,{[&](std::string_view out){auto n=std::min(remaining,out.size());std::cout.write(out.data(),static_cast<std::streamsize>(n));remaining-=n;},s.cancelled});
                if(!result.text.empty())(result.ok?std::cout:std::cerr)<<result.text<<'\n';
                s.editor.clear();
                if(!result.ok&&!::isatty(STDIN_FILENO))return 1;
            }
        }
        ttyutils::app::Options opts;opts.mouse=work->settings.mouse;opts.bracketed_paste=true;
        ttyutils::app::App app(opts);
        auto terminal=std::make_unique<Terminal>(*work,[&]{app.quit();});
        auto* view=terminal.get();app.set_root(std::move(terminal));
        auto timer=app.loop().every(std::chrono::milliseconds(30),[&]{view->update();});
        return app.run();
    }catch(const std::exception& e){std::cerr<<"REPLGen: "<<e.what()<<'\n';return 1;}
}
}
