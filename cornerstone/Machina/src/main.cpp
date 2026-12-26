#include <machina/machina.hpp>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <string>
using namespace machina;
namespace {
#ifndef MACHINA_VERSION
#define MACHINA_VERSION "development"
#endif
constexpr auto version="Machina " MACHINA_VERSION;
void usage(std::ostream& stream){
    stream<<version<<"\n"
      "  machina check PROJECT\n"
      "  machina derive PROJECT\n"
      "  machina ast PROJECT SOURCE\n"
      "  machina build PROJECT SOURCE -o BYTECODE\n"
      "  machina assemble PROJECT ASM -o BYTECODE\n"
      "  machina disasm PROJECT SOURCE [--bytecode]\n"
      "  machina verify PROJECT SOURCE [--bytecode]\n"
      "  machina export PROJECT SOURCE -o MODULE.cpp [--bytecode]\n"
      "  machina run PROJECT SOURCE [--tier ref|baseline|opt|adaptive] [--fuel N] [--bytecode] [--trace]\n"
      "  machina differential PROJECT SOURCE [--fuel N] [--bytecode]\n"
      "  machina profile PROJECT SOURCE [--fuel N] [--bytecode]\n";
}
}
int main(int argc,char** argv){
    try{
        if(argc==2&&std::string(argv[1])=="--help"){usage(std::cout);return 0;}
        if(argc==2&&std::string(argv[1])=="--version"){std::cout<<version<<"\n";return 0;}
        if(argc<3){usage(std::cerr);return 2;}
        const std::string cmd=argv[1];
        const bool project_only=cmd=="check"||cmd=="derive";
        const bool writes_file=cmd=="build"||cmd=="assemble"||cmd=="export";
        const bool takes_fuel=cmd=="run"||cmd=="differential"||cmd=="profile";
        const bool takes_bytecode=takes_fuel||cmd=="disasm"||cmd=="verify"||cmd=="export";
        if(!project_only&&!writes_file&&!takes_bytecode&&cmd!="ast")
            throw Diagnostic("unknown command "+cmd);
        if(project_only&&argc!=3)throw Diagnostic(cmd+" takes only a project");
        if(!project_only&&argc<4)throw Diagnostic("missing input file");

        std::string out,tier="adaptive";
        std::optional<Word> budget;
        bool bc=false,trace=false;
        for(int i=4;i<argc;++i){
            const std::string option=argv[i];
            if(option=="--bytecode"&&takes_bytecode)bc=true;
            else if(option=="--trace"&&cmd=="run")trace=true;
            else if(option=="-o"&&writes_file){
                if(++i==argc)throw Diagnostic("missing value for "+option);
                out=argv[i];
            }else if(option=="--tier"&&cmd=="run"){
                if(++i==argc)throw Diagnostic("missing value for "+option);
                tier=argv[i];
                if(tier!="ref"&&tier!="baseline"&&tier!="opt"&&tier!="adaptive")
                    throw Diagnostic("unknown tier "+tier);
            }else if(option=="--fuel"&&takes_fuel){
                if(++i==argc)throw Diagnostic("missing value for "+option);
                budget=number(argv[i]);
            }else throw Diagnostic("unknown option "+option+" for "+cmd);
        }
        if(writes_file&&out.empty())throw Diagnostic("missing -o");
        if(trace&&tier!="ref")throw Diagnostic("--trace requires --tier ref");

        auto project=Project::load(argv[2]);
        const auto& m=project.machine;
        if(cmd=="check"){std::cout<<"checked "<<m.name<<": "<<m.instructions.size()<<" instructions, "<<project.grammar.rules().size()<<" rules\n";return 0;}
        if(cmd=="derive"){
            std::cout<<"machine "<<m.name<<" fingerprint "<<m.fingerprint()<<"\n";
            for(std::size_t n=0;n<m.instructions.size();++n){
                auto& ins=m.instructions[n];std::cout<<n<<" "<<ins.name<<"(";
                for(std::size_t i=0;i<ins.operands.size();++i){
                    auto& x=ins.operands[i];if(i)std::cout<<",";
                    std::cout<<x.name<<":"<<(x.kind==OperandKind::Target?"target":x.kind==OperandKind::Slot?"slot":"i64");
                }
                std::cout<<") stack "<<ins.take<<" -> "<<ins.give<<" peak+"<<ins.peak;
                if(ins.falls)std::cout<<" next";
                if(ins.halts)std::cout<<" halt";
                if(ins.traps)std::cout<<" trap";
                for(auto i:ins.targets)std::cout<<" jump("<<ins.operands[i].name<<")";
                std::cout<<"\n";
            }return 0;
        }
        const std::string src=argv[3];
        const Word fuel=budget.value_or(m.fuel);
        if(cmd=="ast"){print_ast(project.grammar.parse_source(read_file(src)),std::cout);return 0;}
        auto p=cmd=="assemble"?assemble(m,read_file(src)):bc?load_bytecode(m,src):project.compile(read_file(src));
        if(cmd=="build"||cmd=="assemble"){save_bytecode(m,p,out);return 0;}
        if(cmd=="export"){
            const auto code=Jit::generate(m,p);
            std::ofstream file(out);
            if(!file)throw Diagnostic("cannot open "+out);
            file<<code;
            file.close();
            if(!file)throw Diagnostic("write failed: "+out);
            return 0;
        }
        if(cmd=="disasm"){std::cout<<disassemble(m,p);return 0;}
        if(cmd=="verify"){auto v=verify(m,p);std::cout<<"verified: "<<v.reachable<<"/"<<p.code.size()<<" instructions reachable, max stack "<<v.max_stack<<"\n";return 0;}
        Runtime r(m);
        if(cmd=="differential"){
            Runtime a(m),b(m);interpret(m,p,r,fuel);
            JitOptions opts=project.policy.native;opts.optimize=false;Jit j(m,p,opts);j.run(a,fuel);opts.optimize=true;Jit k(m,p,opts);k.run(b,fuel);
            if(!r.equivalent(a)||!r.equivalent(b))throw Diagnostic("tier mismatch:\nreference "+r.describe()+"\nbaseline "+a.describe()+"\noptimized "+b.describe());
            std::cout<<"tiers agree: "<<r.describe()<<"\n";return 0;
        }
        if(cmd=="profile"){
            std::map<std::string,Word> counts, pairs;std::string previous;
            interpret(m,p,r,fuel,[&](const State&,const Op& op){
                auto name=m.instructions[op.code].name;++counts[name];
                if(!previous.empty())++pairs[previous+" -> "+name];
                previous=name;
            });
            for(auto& [n,c]:counts)std::cout<<n<<" "<<c<<"\n";
            std::cout<<"instruction pairs:\n";for(auto& [n,c]:pairs)std::cout<<n<<" "<<c<<"\n";
        }else{
            if(tier=="ref")interpret(m,p,r,fuel,trace?Observer([&](const State& s,const Op& op){std::cerr<<"pc="<<s.pc<<" sp="<<s.sp<<" "<<m.instructions[op.code].name<<"\n";}):Observer{});
            else if(tier=="adaptive"){auto stats=adaptive(m,p,r,fuel,project.policy);std::cerr<<"tier steps: ref="<<stats.interpreted_steps<<" baseline="<<stats.baseline_steps<<" opt="<<stats.optimized_steps<<"\n";}
            else if(!fuel)interpret(m,p,r,fuel);
            else {auto o=project.policy.native;o.optimize=tier=="opt";Jit j(m,p,o);j.run(r,fuel);}
        }
        std::cout<<r.describe()<<"\n";return r.state().status==Status::Halted?0:r.state().status==Status::Yielded?3:1;
    }catch(const std::exception& e){std::cerr<<"machina: "<<e.what()<<"\n";return 2;}
}
