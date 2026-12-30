#include <kerncc/kerncc.hpp>
#include <kernir/backend.hpp>
#include <dynidl/krnidl.hpp>
#include <iostream>
using namespace am8::kernir;
using millstone::kerncc::read_file;
using millstone::kerncc::write_file;
int main(int argc,char** argv) {
    try {
        if(argc<2||std::string_view(argv[1])=="--help"){
            std::cout<<"kernir targets | verify INPUT | inspect LIBRARY\n"
                       "kernir emit INPUT --target amir|c11|wasm32|analysis|krnidl-input|markdown|obligations -o OUTPUT\n"
                       "kernir emit INPUT --target object|archive|shared --trusted-native [--cc CC] [--neotmg FILE] [-O0..3] [-l LIB] -o OUTPUT\n";
            return argc<2?2:0;
        }
        std::string command=argv[1];
        if(command=="targets") {
            for(auto& t:default_registry().names())std::cout<<t<<"\n";
            std::cout<<"object\narchive\nshared\n";return 0;
        }
        if(argc<3)throw Error("missing input");
        if(command=="inspect") {if(argc!=3)throw Error("inspect needs exactly one input");
            std::cout<<tourchstone::dynidl::inspect(argv[2]).data().dump(2)<<"\n";return 0;}
        auto raw=read_file(argv[2],Limits{}.bytes+80);
        auto m=raw.starts_with("KRNIR\x01\r\n")?decode_binary(raw):decode(raw);
        if(command=="verify"){if(argc!=3)throw Error("verify needs exactly one input");std::cout<<"KernIR verified (structural)\n";return 0;}
        if(command!="emit")throw Error("unknown command");
        BackendRequest req;req.optimization=m.options.value("native_optimization",0u);
        std::string target,output;
        for(int i=3;i<argc;i++){
            std::string s=argv[i];auto arg=[&]{if(++i==argc)throw Error("missing argument to "+s);return std::string(argv[i]);};
            if(s=="--target")target=arg();
            else if(s=="-o")output=arg();
            else if(s=="--opaque")req.allow_opaque=true;
            else if(s=="--trusted-native")req.trusted_native=true;
            else if(s=="--cc")req.compiler=arg();
            else if(s=="--neotmg")req.neotmg=arg();
            else if(s=="-l")req.link_arguments.push_back("-l"+arg());
            else if(s.starts_with("-l")&&s.size()>2)req.link_arguments.push_back(s);
            else if(s.size()==3&&s.starts_with("-O")&&s[2]>='0'&&s[2]<='3')req.optimization=unsigned(s[2]-'0');
            else throw Error("unknown option: "+s);
        }
        if(target.empty()||output.empty())throw Error("--target and -o required");
        if(target=="object"||target=="archive"||target=="shared")native_build(m,output,target,req);
        else write_file(output,default_registry().emit(target,m,req).bytes);
        return 0;
    }catch(const std::exception& e){std::cerr<<"kernir: "<<e.what()<<"\n";return 1;}
}
