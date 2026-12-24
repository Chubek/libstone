#include "sequentir/ir.hpp"
#include "sequentir/embed.h"
#include <fstream>
#include <iostream>
#include <sstream>
namespace {
std::string read(const std::string& path){std::ifstream file;std::istream* in=&std::cin;if(path!="-"){file.open(path,std::ios::binary);if(!file)throw sequentir::Error("cannot open "+path);in=&file;}std::ostringstream out;char buf[4096];std::size_t bytes=0;while(in->read(buf,sizeof(buf))||in->gcount()){auto count=static_cast<std::size_t>(in->gcount());bytes+=count;if(bytes>8*1024*1024)throw sequentir::Error("input too large");if(std::string(buf,count).find('\0')!=std::string::npos)throw sequentir::Error("input contains NUL byte");out.write(buf,count);}if(in->bad())throw sequentir::Error("input read failed");return out.str();}
std::string field(const char* value){std::string s(value);if(s.empty()||s.find_first_of(" \t\r\n\v\f")!=std::string::npos)throw sequentir::Error("invalid command argument");return s;}
void finish(){std::cout<<'\n';std::cout.flush();if(!std::cout)throw sequentir::Error("output write failed");}
void check_output(){std::cout.flush();if(!std::cout)throw sequentir::Error("output write failed");}
int sink(void* u,const char* s,size_t n){auto& out=*static_cast<std::ostream*>(u);out.write(s,n);return !out;}
void help(){std::cout<<"SequentIR 1 | typed cuts, linear resources, continuations\n\n"
    <<"Usage: seqir COMMAND [OPTIONS]\n\n"
    <<"  verify FILE                 Type and resource checks\n"
    <<"  format FILE                 Canonical versioned IR\n"
    <<"  analyze FILE                JSON program facts\n"
    <<"  optimize FILE               Constant and cut simplification\n"
    <<"  schedule TARGET FILE        Schedule and local slot allocation\n"
    <<"  compile TARGET FILE         Emit ANSI C89 or Python 3\n"
    <<"  run FILE FUNCTION [ARGS]    Reference evaluator\n"
    <<"  library NAME [FILE]         Invoke a native library (stdin by default)\n"
    <<"  libraries                   List native library exports\n"
    <<"  targets                     List built-in targets\n\n"
    <<"Targets: c, python. Use - for stdin. Diagnostics go to stderr.\n";}
}
int main(int argc,char** argv){
    try{
        std::unique_ptr<seq_context,decltype(&seq_destroy)> c(seq_create(),seq_destroy);if(!c)throw sequentir::Error("context allocation failed");
        seq_set_sink(c.get(),sink,&std::cerr);
        if(argc==1||(argc==2&&(std::string(argv[1])=="--help"||std::string(argv[1])=="help"))){help();check_output();return 0;}
        std::string cmd=argv[1],op,input;
        if(cmd=="--version"&&argc==2){std::cout<<"SequentIR 1\n";check_output();return 0;}
        if(cmd=="targets"&&argc==2){std::cout<<"c\tANSI C89\npython\tPython 3\n";check_output();return 0;}
        if(cmd=="libraries"&&argc==2)op="libraries";
        else if((cmd=="verify"||cmd=="format"||cmd=="analyze"||cmd=="optimize")&&argc==3){op=cmd=="format"?"serialize":cmd=="optimize"?"rewrite":cmd;input=read(argv[2]);}
        else if((cmd=="compile"||cmd=="schedule")&&argc==4){op=cmd;input=field(argv[2])+"\n"+read(argv[3]);}
        else if(cmd=="run"&&argc>=4){op="run";input=field(argv[3]);for(int i=4;i<argc;++i)input+=" "+field(argv[i]);input+="\n"+read(argv[2]);}
        else if(cmd=="library"&&(argc==3||argc==4)){if(seq_invoke(c.get(),argv[2],read(argc==4?argv[3]:"-").c_str(),sink,&std::cout))throw sequentir::Error(seq_error(c.get()));finish();return 0;}
        else throw sequentir::Error("invalid command or arguments; see seqir --help");
        if(seq_core(c.get(),op.c_str(),input.c_str(),sink,&std::cout))throw sequentir::Error(seq_error(c.get()));
        finish();return 0;
    }catch(const std::exception& e){std::cerr<<"seqir: error: "<<e.what()<<'\n';return 1;}
}
