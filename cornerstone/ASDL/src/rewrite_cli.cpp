#include <asdl/typed_ast.hpp>
#include <fstream>
#include <iostream>
#include <array>
#include <stdexcept>
static std::string read(const char* path){
    std::ifstream in(path,std::ios::binary);
    if(!in)throw std::runtime_error(std::string("cannot read ")+path);
    std::string s;std::array<char,4096> buf{};
    while(in.read(buf.data(),buf.size())||in.gcount()){
        s.append(buf.data(),static_cast<std::size_t>(in.gcount()));
        if(s.size()>8*1024*1024)throw std::runtime_error("input byte limit exceeded");
    }
    if(!in.eof())throw std::runtime_error("input read failed");
    return s;
}
int main(int argc,char** argv)try{
    if(argc==3&&std::string_view(argv[1])=="--available")return asdl::rewrite::script_available(argv[2])?0:77;
    if(argc==2&&std::string_view(argv[1])=="--help"){
        std::cout<<"asdl-rewrite SCHEMA MODEL AST [pattern|egraph|datalog RULES | script LANGUAGE SCRIPT]\n";return 0;
    }
    if(argc!=4&&argc!=6&&argc!=7)throw std::invalid_argument("usage: asdl-rewrite SCHEMA MODEL AST [PROVIDER SOURCE | script LANGUAGE SOURCE]");
    auto schema=asdl::parse_file(argv[1]);asdl::resolve_options(schema);
    asdl::TypedModel model(std::move(schema),read(argv[2]));
    auto input=asdl::rewrite::parse(read(argv[3]));
    asdl::TypedAST checked;
    if(argc==4)checked=model.check(input);
    else if(argc==7&&std::string_view(argv[4])=="script")checked=model.apply(input,"script",read(argv[6]),argv[5]);
    else if(argc==6&&std::string_view(argv[4])!="script")checked=model.apply(input,argv[4],read(argv[5]));
    else throw std::invalid_argument("invalid provider arguments");
    std::cout<<asdl::rewrite::print(checked.tree)<<'\n';return 0;
}catch(const std::exception& e){std::cerr<<"asdl-rewrite: "<<e.what()<<'\n';return 1;}
