#include "sequentir/ir.hpp"
#include "sequentir/analysis.hpp"
#include "sequentir/embed.h"
#include "sequentir/serialization.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
enum class Format { text, json, binary };

void binary_stream(std::FILE* stream) {
#ifdef _WIN32
    if (_setmode(_fileno(stream), _O_BINARY) == -1)
        throw sequentir::Error("cannot set binary stream mode");
#else
    (void)stream;
#endif
}

std::string read(const std::string& path, Format format = Format::text) {
    std::ifstream file;
    std::istream* in = &std::cin;
    if (path != "-") {
        file.open(path, std::ios::binary);
        if (!file) throw sequentir::Error("cannot open " + path);
        in = &file;
    } else if (format == Format::binary) {
        binary_stream(stdin);
    }

    const auto limit = format == Format::binary ? sequentir::binary_default_limit
        : format == Format::json ? sequentir::json_document_limit
                                 : sequentir::binary_payload_limit;
    std::string data;
    char buffer[4096];
    while (in->read(buffer, sizeof(buffer)) || in->gcount()) {
        auto count = static_cast<std::size_t>(in->gcount());
        if (count > limit - data.size()) throw sequentir::Error("input too large");
        if (format != Format::binary && std::memchr(buffer, '\0', count))
            throw sequentir::Error("input contains NUL byte");
        data.append(buffer, count);
    }
    if (in->bad() || !in->eof()) throw sequentir::Error("input read failed");
    return data;
}

std::string field(const char* value){std::string s(value);if(s.empty()||s.find_first_of(" \t\r\n\v\f")!=std::string::npos)throw sequentir::Error("invalid command argument");return s;}
void finish(){std::cout<<'\n';std::cout.flush();if(!std::cout)throw sequentir::Error("output write failed");}
void check_output(){std::cout.flush();if(!std::cout)throw sequentir::Error("output write failed");}
int sink(void* u,const char* s,size_t n){auto& out=*static_cast<std::ostream*>(u);out.write(s,n);return !out;}

Format format_arg(std::string_view value) {
    if (value == "text") return Format::text;
    if (value == "json") return Format::json;
    if (value == "binary") return Format::binary;
    throw sequentir::Error("unknown format " + std::string(value));
}

void convert(int argc, char** argv) {
    if (argc != 5 && argc != 7)
        throw sequentir::Error("expected format [--from FORMAT] [--to FORMAT] FILE");
    Format from = Format::text;
    Format to = Format::text;
    bool have_from = false;
    bool have_to = false;
    for (int i = 2; i < argc - 1; i += 2) {
        std::string_view option = argv[i];
        if (option == "--from" && !have_from) {
            from = format_arg(argv[i + 1]);
            have_from = true;
        } else if (option == "--to" && !have_to) {
            to = format_arg(argv[i + 1]);
            have_to = true;
        } else throw sequentir::Error("invalid or duplicate format option " + std::string(option));
    }
    const auto data = read(argv[argc - 1], from);
    const auto program = from == Format::json ? sequentir::deserialize_json(data)
        : from == Format::binary ? sequentir::deserialize_binary(data)
                                 : sequentir::parse(data);

    switch (to) {
    case Format::text: std::cout << sequentir::serialize(program); break;
    case Format::json: std::cout << sequentir::serialize_json(program); break;
    case Format::binary:
        binary_stream(stdout);
        std::cout << sequentir::serialize_binary(program);
        break;
    }
    check_output();
}

void help(){std::cout<<"SequentIR 1 | typed cuts, linear resources, continuations\n\n"
    <<"Usage: seqir COMMAND [OPTIONS]\n\n"
    <<"  verify FILE                 Type and resource checks\n"
    <<"  format FILE                 Canonical versioned IR\n"
    <<"  format [--from FORMAT] [--to FORMAT] FILE\n"
    <<"                              Convert between text (default), json, and binary\n"
    <<"  analyze FILE                JSON program facts\n"
    <<"  analyze --cfg FILE          JSON control flow and immediate dominators\n"
    <<"  optimize FILE               Constant and cut simplification\n"
    <<"  schedule TARGET FILE        Schedule and local slot allocation\n"
    <<"  compile TARGET FILE         Emit ANSI C89 or Python 3\n"
    <<"  run FILE FUNCTION [ARGS]    Reference evaluator\n"
    <<"  library NAME [FILE]         Invoke a native library (stdin by default)\n"
    <<"  libraries                   List native library exports\n"
    <<"  targets                     List built-in targets\n\n"
    <<"Targets: c, python"
#ifdef SEQUENTIR_HAS_MLVM
    <<", mlvm"
#endif
    <<". Use - for stdin. Diagnostics go to stderr.\n";}
}
int main(int argc,char** argv){
    try{
        std::unique_ptr<seq_context,decltype(&seq_destroy)> c(seq_create(),seq_destroy);if(!c)throw sequentir::Error("context allocation failed");
        seq_set_sink(c.get(),sink,&std::cerr);
        if(argc==1||(argc==2&&(std::string(argv[1])=="--help"||std::string(argv[1])=="help"))){help();check_output();return 0;}
        std::string cmd=argv[1],op,input;
        if(cmd=="--version"&&argc==2){std::cout<<"SequentIR 1\n";check_output();return 0;}
        if(cmd=="targets"&&argc==2){
            std::cout<<"c\tANSI C89\npython\tPython 3\n";
#ifdef SEQUENTIR_HAS_MLVM
            std::cout<<"mlvm\tMLVM CCIR\n";
#endif
            check_output();return 0;
        }
        if(cmd=="format"&&argc>3){convert(argc,argv);return 0;}
        if(cmd=="analyze"&&argc==4&&std::string_view(argv[2])=="--cfg"){
            std::cout<<sequentir::control_flow_json(sequentir::parse(read(argv[3])));finish();return 0;
        }
        if(cmd=="libraries"&&argc==2)op="libraries";
        else if((cmd=="verify"||cmd=="format"||cmd=="analyze"||cmd=="optimize")&&argc==3){op=cmd=="format"?"serialize":cmd=="optimize"?"rewrite":cmd;input=read(argv[2]);}
        else if((cmd=="compile"||cmd=="schedule")&&argc==4){op=cmd;input=field(argv[2])+"\n"+read(argv[3]);}
        else if(cmd=="run"&&argc>=4){op="run";input=field(argv[3]);for(int i=4;i<argc;++i)input+=" "+field(argv[i]);input+="\n"+read(argv[2]);}
        else if(cmd=="library"&&(argc==3||argc==4)){if(seq_invoke(c.get(),argv[2],read(argc==4?argv[3]:"-").c_str(),sink,&std::cout))throw sequentir::Error(seq_error(c.get()));finish();return 0;}
        else throw sequentir::Error("invalid command or arguments; see seqir --help");
#ifdef SEQUENTIR_HAS_MLVM
        if(op=="compile"&&std::string_view(argv[2])=="mlvm"){
            binary_stream(stdout);
            if(seq_core(c.get(),op.c_str(),input.c_str(),sink,&std::cout))throw sequentir::Error(seq_error(c.get()));
            check_output();return 0;
        }
#endif
        if(seq_core(c.get(),op.c_str(),input.c_str(),sink,&std::cout))throw sequentir::Error(seq_error(c.get()));
        finish();return 0;
    }catch(const std::exception& e){std::cerr<<"seqir: error: "<<e.what()<<'\n';return 1;}
}
