#include <p8code/p8code.hpp>
#include <fstream>
#include <iostream>
namespace {
p8code::Bytes read(const char* file) {
    std::ifstream in(file,std::ios::binary);
    p8code::require(bool(in),"cannot open input");
    p8code::Bytes b;char buf[4096];
    while(in.read(buf,sizeof buf)||in.gcount()) {
        auto n=static_cast<std::size_t>(in.gcount());
        p8code::require(n<=p8code::max_bytes-b.size(),"input size limit");
        b.insert(b.end(),buf,buf+n);
    }
    p8code::require(in.eof()&&!in.bad(),"input read error");return b;
}
p8code::Module load(const char* file) {
    auto b=read(file);
    if(b.size()>=4&&b[0]=='P'&&b[1]=='8'&&b[2]=='B'&&b[3]=='C')return p8code::decode(b);
    std::string text(b.begin(),b.end());return p8code::assemble(text);
}
void write(const char* file,const p8code::Bytes& data) {
    std::ofstream out(file,std::ios::binary);p8code::require(bool(out),"cannot open output");
    out.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
    out.close();p8code::require(bool(out),"output write error");
}
void print(const p8code::Module& m,const p8code::Value& v) {
    const auto& t=m.types[v.type];
    if(p8code::scalar(t)) {
        if(t.kind==p8code::Kind::sint)std::cout<<dynamo::sem::sext_i64(v.bits,t.arg);
        else if(t.kind==p8code::Kind::boolean)std::cout<<(v.bits?"true":"false");
        else std::cout<<v.bits;
    } else if(t.kind==p8code::Kind::set64)std::cout<<"set64("<<v.bits<<')';
    else {
        std::cout<<"type"<<v.type;if(v.variant!=p8code::none)std::cout<<':'<<v.variant;
        std::cout<<'(';bool first=true;
        for(const auto& x:v.fields){if(!first)std::cout<<',';first=false;print(m,x);}std::cout<<')';
    }
}
}
int main(int argc,char** argv) {
    using namespace p8code;
    try {
        const bool grant_intrinsics=argc>1&&std::string_view(argv[1])=="--host-intrinsics";
        const int command_index=grant_intrinsics?2:1;
        const int input_index=command_index+1;
        std::string cmd=argc>command_index?argv[command_index]:"help";
        require(!grant_intrinsics||cmd=="run","--host-intrinsics requires run");
        if(cmd=="--help"||cmd=="help") {
            std::cout<<"p8code catalogue | dynamo-model | assemble INPUT OUTPUT | disassemble INPUT | verify INPUT | [--host-intrinsics] run INPUT [bit-patterns...] | optimize INPUT OUTPUT | normalize INPUT FUNCTION\n";return 0;
        }
        if(cmd=="catalogue"&&argc==2) {
            for(const auto& x:isa)std::cout<<static_cast<unsigned>(x.code)<<' '<<x.name<<' '<<(implemented(x.code)?"executable":"declared")<<' '<<x.stack_in<<" -> "<<x.stack_out<<'\n';
            return 0;
        }
        if(cmd=="dynamo-model"&&argc==2){std::cout<<dynamo_model().to_json()<<'\n';return 0;}
        require(argc>input_index,"input required");
        auto m=load(argv[input_index]);
        if(cmd=="disassemble"&&argc==3){std::cout<<disassemble(m);return 0;}
        if(cmd=="optimize"&&argc==4){write(argv[3],compile_object(optimize(std::move(m))));return 0;}
        if(cmd=="assemble"&&argc==4){write(argv[3],compile_object(m));return 0;}
        verify(m);
        if(cmd=="verify"&&argc==3){std::cout<<"verified\n";return 0;}
        if(cmd=="normalize"&&argc==4){auto n=parse_word(argv[3]);require(n<none,"function ID overflow");
            std::cout<<normalize_pure(m,static_cast<Id>(n)).to_json()<<'\n';return 0;}
        if(cmd=="run"){
            std::vector<Word> args;for(int i=input_index+1;i<argc;++i)args.push_back(parse_word(argv[i]));
            auto host=grant_intrinsics?standard_host_services():HostServices{};
            auto result=Interpreter(m,{},grant_intrinsics?&host:nullptr).run(args);
            for(const auto& v:result.results){print(m,v);std::cout<<'\n';}
            return 0;
        }
        throw Error("unknown command or incorrect argument count");
    }catch(const std::exception& e){std::cerr<<"p8code: "<<e.what()<<'\n';return 1;}
}
