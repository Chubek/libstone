#include "../QuoinTeX/Extension.hpp"
#include <fstream>
#include <iostream>
static std::string read(const char* path){std::ifstream f(path);if(!f)throw std::runtime_error(path);return {std::istreambuf_iterator<char>(f),{}};}
int main(int argc,char** argv){
    try{
        if(argc!=3)throw std::runtime_error("usage: quointex_test CHECKED.tex AXIOM.tex");
        quoinstone::tex::Options o;o.format=quoinstone::tex::Format::html;
        const auto result=henpeck::plugins::quointex::compile(read(argv[1]),o);
        if(!result)throw std::runtime_error(result.error);
        if(result.bytes.find("literal_exact")==std::string::npos||result.bytes.find("Convert")==std::string::npos||result.bytes.find("blockquote")==std::string::npos)
            throw std::runtime_error("proof nodes lost in actual QuoinTeX output");
        const auto ax=henpeck::plugins::quointex::compile(read(argv[2]),o);
        if(!ax)throw std::runtime_error(ax.error);
        if(ax.bytes.find("AXIOM_DEPENDENT")==std::string::npos||ax.bytes.find("A.x_$")==std::string::npos)
            throw std::runtime_error("axiom provenance/escapes lost in QuoinTeX output");
        std::cout<<"QuoinTeX SDK proof extension passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
