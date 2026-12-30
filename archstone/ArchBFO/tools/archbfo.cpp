#include <archbfo/archbfo.hpp>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#ifndef ARCHBFO_FORMAT_DIR
#define ARCHBFO_FORMAT_DIR "formats"
#endif
using namespace archbfo;
namespace {
void usage(){
    std::cerr<<"archbfo [--catalog DIR] formats\n"
             <<"archbfo compile DESCRIPTOR [-o FILE] [--native]\n"
             <<"archbfo [--catalog DIR] inspect|sections|symbols|relocations|verify INPUT [--format NAME]\n"
             <<"archbfo [--catalog DIR] extract INPUT SECTION -o FILE [--format NAME]\n"
             <<"archbfo [--catalog DIR] convert INPUT --format TARGET [-o FILE] [--source NAME]\n"
             <<"archbfo [--catalog DIR] build FORMAT RECIPE [-o FILE] [--param NAME=NUMBER] [--blob NAME=FILE]\n";
}
void show(const Entity& e){
    std::cout << e.table << '[' << e.row << ']';
    for(auto& [key,v]:e.strings){std::cout << ' ' << key << '=';
        // Never allow control bytes in a binary name to escape to the terminal.
        for(unsigned char c:v){if(c>=33&&c<=126&&c!='\\')std::cout<<char(c);else std::cout<<"\\x"<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(c)<<std::dec;}
    }
    for(auto& [key,v]:e.integers)std::cout<<' '<<key<<"=0x"<<std::hex<<v<<std::dec;
    std::cout<<'\n';
}
std::pair<std::string,std::string> assignment(std::string s){
    auto i=s.find('=');require(i!=std::string::npos&&i>0&&i+1<s.size(),"expected NAME=VALUE");return {s.substr(0,i),s.substr(i+1)};
}
}
int main(int argc,char** argv){
    try{
        std::string catalog=std::getenv("ARCHBFO_FORMAT_PATH")?std::getenv("ARCHBFO_FORMAT_PATH"):ARCHBFO_FORMAT_DIR;
        std::string output,format,source;bool native=false;
        std::vector<std::string> positional;std::map<std::string,U,std::less<>> params;std::map<std::string,Bytes,std::less<>> blobs;
        for(int i=1;i<argc;++i){
            std::string arg=argv[i];auto value=[&]{require(i+1<argc,"missing option value");return std::string(argv[++i]);};
            if(arg=="--catalog")catalog=value();
            else if(arg=="-o"||arg=="--output")output=value();
            else if(arg=="--format")format=value();
            else if(arg=="--source")source=value();
            else if(arg=="--native")native=true;
            else if(arg=="--param"){auto [k,v]=assignment(value());require(params.emplace(k,number(v)).second,"duplicate parameter");}
            else if(arg=="--blob"){auto [k,v]=assignment(value());require(blobs.emplace(k,load_file(v)).second,"duplicate blob");}
            else if(arg=="--help"||arg=="-h"){usage();return 0;}
            else{require(!arg.starts_with("-"),"unknown option");positional.push_back(std::move(arg));}
        }
        require(!positional.empty(),"missing command");auto cmd=positional[0];
        if(cmd=="compile"){
            require(positional.size()==2,"compile requires descriptor");
            Descriptor d;
            if(std::filesystem::path(positional[1]).extension()==".bfoir")d=load_descriptor(positional[1]);
            else {
                auto source_text=as_text(load_file(positional[1],Limits{}.descriptor));
                d=derive(source_text,[&](auto name){return *load_catalog(catalog).get(name);});
            }
            if(output.empty()){auto p=std::filesystem::path(positional[1]);p.replace_extension(native?".hpp":".bfoir");output=p.string();}
            require(std::filesystem::path(output)!=std::filesystem::path(positional[1]),"refusing to overwrite descriptor");
            if(native){auto s=generate_header(d);save_file(output,View(reinterpret_cast<const uint8_t*>(s.data()),s.size()));}
            else save_file(output,encode_bfoir(d));
            return 0;
        }
        auto registry=load_catalog(catalog);
        if(cmd=="formats"){require(positional.size()==1,"unexpected format arguments");for(auto& n:registry.formats())std::cout<<n<<'\n';return 0;}
        if(cmd=="build"){
            require(positional.size()==3&&!output.empty(),"build requires FORMAT RECIPE and output");
            auto obj=build(registry.get(positional[1]),positional[2],blobs,std::move(params));save_file(output,*obj.native);return 0;
        }
        require(positional.size()==(cmd=="extract"?3u:2u),"invalid input arguments");
        auto obj=registry.open(load_file(positional[1]),cmd=="convert"?source:format);
        if(cmd=="inspect"){
            std::cout<<obj.format->name<<' '<<obj.format->bits<<"-bit "<<(obj.format->endian==Endian::little?"little":"big")<<" endian\n";
            for(auto& [k,v]:obj.metadata)std::cout<<k<<"=0x"<<std::hex<<v<<std::dec<<'\n';
            for(auto& e:obj.entities)show(e);
        }else if(cmd=="verify")std::cout<<obj.format->name<<": structurally valid\n";
        else if(cmd=="sections"||cmd=="symbols"||cmd=="relocations"){
            Role r=cmd=="sections"?Role::section:cmd=="symbols"?Role::symbol:Role::relocation;for(auto* e:obj.select(r))show(*e);
        }else if(cmd=="extract"){require(!output.empty(),"output required");save_file(output,obj.contents(obj.section(positional[2])));}
        else if(cmd=="convert"){require(!output.empty()&&!format.empty(),"target format and output required");save_file(output,convert(obj,*registry.get(format)));}
        else throw Error("unknown command");
        return 0;
    }catch(const std::exception& e){std::cerr<<"archbfo: "<<e.what()<<'\n';return 1;}
}
