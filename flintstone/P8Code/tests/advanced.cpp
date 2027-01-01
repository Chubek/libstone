#include <p8code/p8code.hpp>
#include <fstream>
#include <iostream>
#include <filesystem>
#include <source_location>
using namespace p8code;
static unsigned checks=0;
static void check(bool b,const char* s){++checks;if(!b)throw Error(s);}
template<class F> void reject(F f,std::source_location site=std::source_location::current()){
    ++checks;try{f();}catch(const Error&){return;}throw Error("expected rejection at line "+std::to_string(site.line()));
}
static Module read(const std::filesystem::path& dir,const std::string& n){
    std::ifstream in(dir/(n+".p8a"));require(bool(in),"example missing: "+n);std::string s((std::istreambuf_iterator<char>(in)),{});return assemble(s);
}
static Execution tested(const Module& m,const HostServices* host=nullptr){
    auto wire=encode(m);check(decode(wire)==m&&encode(decode(wire))==wire&&assemble(disassemble(m))==m,"advanced roundtrip");
    auto r=Interpreter(load_verified(wire),{},host).run();check(r.results.size()==1&&r.results[0].bits==42,"advanced result");return r;
}
static void check_optimized(Module original) {
    // Force instruction positions to change even in examples without scalar expressions.
    for (auto& f:original.functions)
        for (auto& b:f.blocks) b.code.insert(b.code.begin(),{Opcode::NOP,{}});
    auto optimized=optimize(original);
    const auto actual=tested(optimized),expected=tested(original);
    check(actual.results[0].type==expected.results[0].type&&actual.virtual_time==expected.virtual_time&&
          actual.steps<expected.steps,"optimized execution preserves result and scheduler time");
    for (std::size_t fi=0;fi<original.functions.size();++fi)
        for (std::size_t bi=0;bi<original.functions[fi].blocks.size();++bi) {
            const auto& original_code=original.functions[fi].blocks[bi].code;
            auto& optimized_code=optimized.functions.at(fi).blocks.at(bi).code;
            check(optimized_code.back()==original_code.back(),"optimizer preserves terminator");
            optimized_code=original_code;
        }
    check(optimized==original,"optimizer preserves descriptors and block inputs");
}
struct Processes : ProcessProvider {
    unsigned starts=0,polls=0,pipes=0,terminates=0,closes=0,pipe_closes=0;
    std::optional<Word> spawn(const CommandPlan& p)override{check(p.program=="/bin/echo"&&p.argv==std::vector<std::string>{"a ; $b"},"exact argv and no shell");++starts;return 101;}
    std::optional<std::int32_t> poll(Word handle)override{check(handle==101,"process identity");++polls;if(polls==1)return {};return 42;}
    std::optional<Word> take_pipe(Word handle,Id stream)override{check(handle==101&&stream==1,"pipe authority");++pipes;return 202;}
    bool terminate(Word handle)override{check(handle==101,"terminate authority");++terminates;return true;}
    void close_process(Word handle)noexcept override{if(handle==101)++closes;}
    void close_pipe(Word handle)noexcept override{if(handle==202)++pipe_closes;}
};
struct Events : EventProvider {
    unsigned registered=0,polled=0,released=0;
    std::optional<Word> register_wait(Id kind,Word value)override{check(kind==3&&value==99,"event kind/registration");++registered;return 303;}
    std::optional<Word> poll(Word id)override{check(id==303,"event generation");++polled;if(polled==1)return {};return 9;}
    void deregister(Word id)noexcept override{if(id==303)++released;}
};
static void check_host_intrinsics() {
    using I = HostIntrinsic;
    const auto read_byte = assemble(R"(
.features 1025 0
.entry 0
.sig 0 1 5
.func 0 0 0
.block 0
    CAL.HOST 2
    RET
.end
)");
    const auto write_byte = assemble(R"(
.features 1025 0
.entry 0
.sig 0 1 0
.func 0 0 0
.block 0
    LDI 2 42
    CAL.HOST 3
    FJP 1 2
.block 0
    LDI 0 0
    RET
.block 0
    CAL.HOST 5
    RET
.end
)");
    HostServices host;
    host.native[2]=[](const auto&){return std::vector<Word>{42};};
    reject([&]{Interpreter(read_byte,{},&host).run();});
    host.intrinsics[I::stdin_read_byte]=[](Word){return Word{256};};
    reject([&]{Interpreter(read_byte,{},&host).run();});
    auto invalid=read_byte;
    invalid.functions[0].blocks[0].code[0].args[0]=7;
    reject([&]{verify(invalid);});
    invalid=read_byte;
    invalid.required=1;
    reject([&]{verify(invalid);});
    invalid=write_byte;
    invalid.functions[0].blocks[0].code[0].args[0]=i32;
    reject([&]{verify(invalid);});

    auto close_stream=[](std::FILE* file){std::fclose(file);};
    std::unique_ptr<std::FILE,decltype(close_stream)> stream(std::tmpfile(),close_stream);
    check(bool(stream),"host test stream");
    host.intrinsics[I::stdin_read_byte]=make_host_intrinsic(I::stdin_read_byte,stream.get());
    host.intrinsics[I::stdout_write_byte]=make_host_intrinsic(I::stdout_write_byte,stream.get());
    host.intrinsics[I::stdout_flush]=make_host_intrinsic(I::stdout_flush,stream.get());
    auto denied=write_byte;
    denied.functions[0].blocks[0].code[1].args[0]=static_cast<Id>(I::stderr_write_byte);
    reject([&]{Interpreter(denied,{},&host).run();});
    auto write=Interpreter(optimize(write_byte),{},&host).run();
    check(write.results[0].type==boolean&&write.results[0].bits==1,"host byte write and flush");
    std::rewind(stream.get());
    tested(optimize(read_byte),&host);
    auto eof=Interpreter(read_byte,{},&host).run();
    check(eof.results[0].type==i32&&eof.results[0].bits==host_read_eof,"host byte EOF");
}
int main(int argc,char** argv){
    try{
        require(argc==2,"examples path required");std::filesystem::path dir=argv[1];
        for(auto name:{"projected","projected-adt","atomic-cas","select-rendezvous","globals","cell","generator","exception","atomic","actor","mutex","managed","rendezvous","session","regex","witness","mobile","stack-closure","async","select","cancel","poll"}){
            try{check_optimized(read(dir,name));}catch(const std::exception& e){throw Error(std::string(name)+": "+e.what());}}
        auto select=read(dir,"select");check(tested(select).virtual_time==5,"earliest timer select");
        auto cancelled=read(dir,"cancel");check(tested(cancelled).virtual_time==0,"cancel before timer commit");
        auto pending=read(dir,"poll");check(tested(pending).virtual_time==100,"poll pending then await");
        pending.functions[0].blocks[0].code[0].args[1]=0;check(tested(pending).virtual_time==0,"poll ready");
        auto projected=read(dir,"projected");projected.functions[0].blocks[0].code[10].op=Opcode::P_REPL;reject([&]{verify(projected);});
        auto session=read(dir,"session");for(auto& i:session.functions[0].blocks[0].code)if(i.op==Opcode::SESSION_ADVANCE){i.args[0]=1;break;}reject([&]{verify(session);});
        auto atom=read(dir,"atomic");atom.required&=~Word{8192};reject([&]{verify(atom);});
        auto cell=read(dir,"cell");cell.signatures[0].results[0]=10;reject([&]{verify(cell);});
        auto badactor=read(dir,"actor");badactor.types[12].arg=999;reject([&]{verify(badactor);});
        auto hostmod=read(dir,"host");reject([&]{Interpreter(hostmod).run();});
        HostServices host;auto processes=std::make_shared<Processes>();auto events=std::make_shared<Events>();
        host.native[0]=[](const auto& args){check(args.empty(),"native arity");return std::vector<Word>{7};};
        host.native[1]=[](const auto&){return std::vector<Word>{8};};host.processes[7]=processes;host.events[8]=events;host.wait=[](){return true;};
        tested(optimize(hostmod),&host);
        check(processes->starts==1&&processes->polls==2&&processes->pipes==1&&processes->terminates==1&&processes->closes==1&&processes->pipe_closes==1,"process resource exact cleanup");
        check(events->registered==1&&events->polled==2&&events->released==1,"event registration exact cleanup");
        auto denied=host;denied.processes.clear();reject([&]{Interpreter(hostmod,{},&denied).run();});
        auto wrong=host;wrong.native[0]=[](const auto&){return std::vector<Word>{7,7};};reject([&]{Interpreter(hostmod,{},&wrong).run();});
        check_host_intrinsics();
        // Fuzz valid new metadata sections; accepted structurally valid objects
        // must be canonical, and untrusted descriptors must not crash the verifier.
        std::uint32_t rand=0x5ca1ab1e;
        for(auto name:{"host","cell","session","actor","globals","exception","generator"}){
            auto original=encode(read(dir,name));
            for(unsigned k=0;k<200;++k){auto bytes=original;rand=rand*1664525u+1013904223u;bytes[rand%bytes.size()]^=static_cast<std::uint8_t>(rand>>24);
                try{auto m=decode(bytes);check(encode(m)==bytes,"advanced canonical fuzz");try{verify(m);}catch(const Error&){}}
                catch(const Error&){++checks;}}
        }
        check(std::all_of(isa.begin(),isa.end(),[](auto i){return implemented(i.code);}),"all catalogue opcodes implemented");
        std::cout<<"advanced checks="<<checks<<"\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<"advanced failure: "<<e.what()<<" after "<<checks<<" checks\n";return 1;}
}
