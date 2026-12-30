#ifndef LAZULI_CLI_HPP
#define LAZULI_CLI_HPP
// Generated entry-point driver only; this POSIX-facing header is not needed
// by embedders of Lazuli's standalone runtime.
#include "lazuli.hpp"
#include "generated.hpp"
#include "native.hpp"
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <unistd.h>

namespace lazuli {
namespace cli_detail {
inline std::string read_input(std::istream& stream,std::size_t limit) {
    std::string text;
    std::array<char,4096> buf{};
    while(stream) {
        stream.read(buf.data(),static_cast<std::streamsize>(buf.size()));
        auto n=static_cast<std::size_t>(stream.gcount());
        if(n>limit-text.size())throw std::runtime_error("source byte limit exceeded");
        text.append(buf.data(),n);
    }
    if(stream.bad()||!stream.eof())throw std::runtime_error("cannot read source");
    return text;
}
inline std::string source_file(std::string_view name,std::size_t limit) {
    if(name=="-")return read_input(std::cin,limit);
    std::ifstream stream(std::string(name),std::ios::binary);
    if(!stream)throw std::runtime_error("cannot open source: "+std::string(name));
    return read_input(stream,limit);
}
inline std::string quote(std::string_view text) {
    constexpr char hex[]="0123456789abcdef";
    std::string out="\"";
    for(unsigned char c:text) {
        if(c=='"'||c=='\\'){out+='\\';out+=char(c);}
        else if(c<32||c>=127){out+="\\x";out+=hex[c>>4];out+=hex[c&15];}
        else out+=char(c);
    }
    return out+'"';
}
inline void ast(std::ostream& out,const Node& n,std::size_t depth=0) {
    if(depth>512)throw std::runtime_error("AST depth exceeds display limit");
    out<<std::string(depth*2,' ')<<kind_name(n.kind)<<" ["<<n.span.begin<<","<<n.span.end<<")";
    if(!n.text.empty())out<<' '<<quote(n.text);
    for(const auto& name:n.names)out<<" parameter="<<quote(name);
    out<<'\n';
    for(const auto& child:n.children)ast(out,child,depth+1);
}
inline bool repl_flag(std::string_view a) {
    return a=="--repl"||a=="--plain"||a=="--eval"||a=="--check"||a=="--history-db"||
           a=="--no-history"||a=="--plugin"||a=="--directive";
}
inline bool same_file(std::string_view left,std::string_view right) {
    if(left=="-"||right=="-")return false;
    std::error_code e;
    if(std::filesystem::equivalent(std::filesystem::path(left),std::filesystem::path(right),e)&&!e)
        return true;
    return std::filesystem::absolute(left).lexically_normal()==std::filesystem::absolute(right).lexically_normal();
}
inline void write_text(std::string_view path,std::string_view text) {
    if(path=="-"){std::cout<<text;if(!std::cout)throw std::runtime_error("cannot write IR to stdout");return;}
    std::ofstream out(std::string(path),std::ios::binary|std::ios::trunc);
    if(!out)throw std::runtime_error("cannot create output");
    out.write(text.data(),static_cast<std::streamsize>(text.size()));
    out.close();
    if(!out)throw std::runtime_error("cannot publish output");
}
inline constexpr std::string_view usage=
    "Usage: lazuli [options] [program.rb | -] [arguments...]\n"
    "  -e SOURCE             execute program (repeat to append source)\n"
    "  -c                    syntax/bytecode check, no execution\n"
    "  -r FEATURE            require a library before execution\n"
    "  -I DIRECTORY          add a Ruby feature load path\n"
    "  --ast                 display parsed AST, no execution\n"
    "  --directives          display source directives, no execution\n"
    "  --bytecode            display verified bytecode, no execution\n"
    "  --emit-mlvm FILE      lower checked numeric subset to MLVM IR\n"
    "  --native              compile and run admissible subset (MLVM build only)\n"
    "  --emit-native FILE    emit .o (ELF) or raw code (MLVM build only)\n"
    "  --allow-filesystem    opt into filesystem capability\n"
    "  --allow-clock         opt into wall-clock access\n"
    "  --allow-random        opt into host randomness\n"
    "  --allow-environment   opt into environment access\n"
    "  --repl [--plain]      interactive REPLGen shell\n"
    "  --features            list registered requireable library features\n"
    "  --version, -v         display version and compatibility target\n";
}
using ReplMain=int (*)(int,char**);
inline int cli_main(int argc,char** argv,ReplMain repl) {
    try {
        // REPLGen has its own validated flag parser and plugin/directive SDK.
        // An explicit REPL flag as first argument selects that parser.
        if(argc>1&&cli_detail::repl_flag(argv[1])) {
            if(std::string_view(argv[1])=="--repl") {
                std::vector<char*> args{argv[0]};
                for(int i=2;i<argc;++i)args.push_back(argv[i]);
                args.push_back(nullptr);
                return repl(static_cast<int>(args.size()-1),args.data());
            }
            return repl(argc,argv);
        }
        if(argc==1&&::isatty(STDIN_FILENO))return repl(argc,argv);
        enum class Mode {Vm,Check,Ast,Directives,Bytecode,IR,Native,Object};
        Mode mode=Mode::Vm;
        Options options;
        options.output=[](std::string_view text){std::cout.write(text.data(),static_cast<std::streamsize>(text.size()));};
        std::string expression,file,outpath;
        std::vector<std::string> required,args;
        bool have_expression=false,stop=false;
        auto set_mode=[&](Mode next){
            if(mode!=Mode::Vm)throw std::invalid_argument("conflicting execution modes");
            mode=next;
        };
        for(int i=1;i<argc;++i) {
            std::string_view arg=argv[i];
            auto next_arg=[&]()->std::string_view{
                if(++i>=argc)throw std::invalid_argument("missing argument to "+std::string(arg));
                return argv[i];
            };
            if(!stop&&arg=="--"){stop=true;continue;}
            if(!stop&&file.empty()&&arg!="-"&&arg.starts_with('-')) {
                if(arg=="--help"||arg=="-h"){std::cout<<cli_detail::usage;return 0;}
                if(arg=="--features"){for(auto& feature:make_registry().feature_names())std::cout<<feature<<'\n';return 0;}
                if(arg=="--version"||arg=="-v"){
                    std::cout<<"lazuli "<<generated::version<<" (Ruby "<<generated::ruby_target<<" compatibility target)\n";return 0;
                }
                if(arg=="-e") {
                    std::string src(next_arg());
                    if(src.size()>options.limits.max_source-expression.size()||
                        (have_expression&&src.size()==options.limits.max_source-expression.size()))
                        throw std::invalid_argument("source byte limit exceeded");
                    if(have_expression)expression+='\n';
                    expression+=src;have_expression=true;
                }else if(arg=="-r")required.emplace_back(next_arg());
                else if(arg=="-I")options.load_paths.emplace_back(next_arg());
                else if(arg=="-c")set_mode(Mode::Check);
                else if(arg=="--ast")set_mode(Mode::Ast);
                else if(arg=="--directives")set_mode(Mode::Directives);
                else if(arg=="--bytecode")set_mode(Mode::Bytecode);
                else if(arg=="--emit-mlvm"){set_mode(Mode::IR);outpath=next_arg();}
                else if(arg=="--native")set_mode(Mode::Native);
                else if(arg=="--emit-native"){set_mode(Mode::Object);outpath=next_arg();}
                else if(arg=="--allow-filesystem")options.capabilities.insert(Capability::Filesystem);
                else if(arg=="--allow-clock")options.capabilities.insert(Capability::Clock);
                else if(arg=="--allow-random")options.capabilities.insert(Capability::Random);
                else if(arg=="--allow-environment")options.capabilities.insert(Capability::Environment);
                else throw std::invalid_argument("unknown option: "+std::string(arg));
            } else if(!have_expression&&file.empty()) {file=std::string(arg);stop=true;}
            else {args.emplace_back(arg);stop=true;}
        }
        if((mode==Mode::IR||mode==Mode::Native||mode==Mode::Object)&&(!required.empty()||!args.empty()||!options.load_paths.empty()))
            throw std::invalid_argument("native numeric compilation does not accept external libraries, load paths or ARGV");
        if(!outpath.empty()&&!file.empty()&&cli_detail::same_file(file,outpath))
            throw std::invalid_argument("output would overwrite source file");
        std::string source=have_expression?std::move(expression):cli_detail::source_file(file.empty()?"-":file,options.limits.max_source);
        try {
            std::string_view source_name=have_expression?"-e":file.empty()?"-":std::string_view(file);
            std::vector<Directive> directives;
            auto program=parse(source,source_name,{},&directives);
            if(mode==Mode::Directives){
                for(const auto& directive:directives)
                    std::cout<<std::string_view(source).substr(directive.span.begin,directive.span.end-directive.span.begin)<<'\n';
                return 0;
            }
            if(mode==Mode::Ast){cli_detail::ast(std::cout,program);return 0;}
            if(mode==Mode::IR){cli_detail::write_text(outpath,native::emit_ir(program));return 0;}
            if(mode==Mode::Native||mode==Mode::Object) {
#if defined(LAZULI_WITH_MLVM)
                auto artifact=native::compile(program);
                if(mode==Mode::Object) {
                    if(std::filesystem::path(outpath).extension()==".o")native::write_object(artifact,outpath);
                    else native::write_binary(artifact,outpath);
                    return 0;
                }
                auto value=native::execute(artifact);
                if(artifact.result_kind==native::ValueKind::Boolean)std::cout<<(value?"true":"false")<<'\n';
                else if(artifact.result_kind==native::ValueKind::Nil)std::cout<<"nil\n";
                else std::cout<<value<<'\n';
                return 0;
#else
                throw std::runtime_error("native MLVM backend not built; use make native with explicit MLVM libraries");
#endif
            }
            auto bytecode=compile(program);
            verify(bytecode);
            if(mode==Mode::Check){std::cout<<"Syntax OK\n";return 0;}
            if(mode==Mode::Bytecode){std::cout<<disassemble(bytecode);return 0;}
            auto vm=make_interpreter(std::move(options));
            Value::Array argv_values;
            for(auto& arg:args)argv_values.push_back(Value::string(std::move(arg)));
            vm->set_constant("ARGV",Value::array(std::move(argv_values)));
            vm->set_global("$0",Value::string(have_expression?"-e":file.empty()?"-":file));
            for(const auto& feature:required)vm->require(feature);
            (void)vm->execute(bytecode,directives,source_name);
            return 0;
        }catch(const ParseError& e){
            std::size_t line=1,column=1;
            for(std::size_t p=0;p<std::min(source.size(),e.span.begin);++p)
                if(source[p]=='\n'){++line;column=1;}else ++column;
            std::cerr<<(file.empty()?"-e":file)<<':'<<line<<':'<<column<<": SyntaxError: "<<e.what()<<'\n';return 1;
        }catch(const BytecodeError& e){
            std::size_t line=1,column=1;
            for(std::size_t p=0;p<std::min(source.size(),e.span.begin);++p)
                if(source[p]=='\n'){++line;column=1;}else ++column;
            std::cerr<<(file.empty()?"-e":file)<<':'<<line<<':'<<column<<": CompileError: "<<e.what()<<'\n';return 1;
        }
    }catch(const Error& e){std::cerr<<e.ruby_class<<": "<<e.what()<<'\n';return 1;}
    catch(const std::invalid_argument& e){std::cerr<<"lazuli: "<<e.what()<<'\n'<<cli_detail::usage;return 2;}
    catch(const std::exception& e){std::cerr<<"lazuli: "<<e.what()<<'\n';return 1;}
}
}
#endif
