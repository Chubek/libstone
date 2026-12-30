#include <kerncc/kerncc.hpp>
#include <kerncc/catalog.hpp>
#include <iostream>
using namespace millstone::kerncc;
int main(int argc,char** argv) {
    try {
        if(argc==1||std::string_view(argv[1])=="--help") {
            std::cout<<"kerncc [--preset One-and-Done|Ever-Lasting] [-I DIR] [-D MACRO] [--export NAME]\n"
                 "       [--analysis|--no-analysis] [--system-includes] [--binary] [--filter-prefix FILE]\n"
                 "       [--catalog MILLSTONE] INPUT -o OUTPUT.krnir\n";
            return argc==1?2:0;
        }
        // Select the preset first, then apply custom overrides in argument order.
        Parameters p=Parameters::one_and_done();
        for(int i=1;i<argc;i++)if(std::string_view(argv[i])=="--preset") {
            if(++i==argc)throw Error("missing preset");
            std::string_view s=argv[i];
            if(s=="Ever-Lasting")p=Parameters::ever_lasting();
            else if(s=="One-and-Done")p=Parameters::one_and_done();
            else throw Error("unknown preset");
        }
        bool binary=false; std::string input,output,catalog;std::vector<Filter> filters;
        for(int i=1;i<argc;i++) {
            std::string s=argv[i]; auto arg=[&]{if(++i==argc)throw Error("missing argument to "+s);return std::string(argv[i]);};
            if(s=="--preset"){(void)arg();}
            else if(s=="-I")p.includes.push_back(arg());
            else if(s.starts_with("-I")&&s.size()>2)p.includes.push_back(s.substr(2));
            else if(s=="-D")p.defines.push_back(arg());
            else if(s.starts_with("-D")&&s.size()>2)p.defines.push_back(s.substr(2));
            else if(s=="--export")p.exports.push_back(arg());
            else if(s=="--analysis")p.collect_analysis=true;
            else if(s=="--no-analysis")p.collect_analysis=false;
            else if(s=="--system-includes")p.allow_system_includes=true;
            else if(s=="--binary")binary=true;
            else if(s=="--catalog")catalog=arg();
            else if(s=="--filter-prefix"){
                auto file=arg();auto prefix=read_file(file,p.limits.bytes);
                filters.push_back({"prefix:"+file,[prefix=std::move(prefix)](const Input& in){return prefix+"\n"+in.bytes;}});
            } else if(s=="-o")output=arg();
            else if(s.starts_with("-"))throw Error("unknown option: "+s);
            else {if(!input.empty())throw Error("multiple inputs");input=s;}
        }
        if(input.empty()||output.empty())throw Error("input and -o output required");
        Module m;
        if(!catalog.empty())m=Catalog::read(catalog).compile(input,p,filters);
        else {Compiler c(p);for(auto& f:filters)c.add_filter(f);m=c.compile_file(input);}
        auto bytes=binary?am8::kernir::encode_binary(m,p.limits):am8::kernir::encode(m,p.limits);
        write_file(output,bytes); return 0;
    } catch(const std::exception& e){std::cerr<<"kerncc: "<<e.what()<<"\n";return 1;}
}
