#include <machina/machina.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
using namespace machina;
static unsigned count=0;
static void check(bool result,const std::string& msg){
    ++count;if(!result)throw std::runtime_error("test failed: "+msg);
}
template<class F> void rejects(F&& f,const std::string& s){
    bool failed=false;try{f();}catch(const Diagnostic&){failed=true;}check(failed,s);
}
struct TemporaryDirectory {
    std::filesystem::path path;
    TemporaryDirectory(){
        auto name=(std::filesystem::temp_directory_path()/"machina-test-XXXXXX").string();
        if(!mkdtemp(name.data()))throw std::runtime_error("cannot create test directory");
        path=std::move(name);
    }
    ~TemporaryDirectory(){
        std::error_code error;
        std::filesystem::remove_all(path,error);
    }
};
static void differential(const Machine& m,const Program& p,Word fuel,Status status,Word result=0,Error err=Error::None){
    Runtime a(m),b(m),c(m);interpret(m,p,a,fuel);
    JitOptions o;o.optimize=false;Jit j(m,p,o);j.run(b,fuel);
    o.optimize=true;Jit k(m,p,o);k.run(c,fuel);
    check(a.equivalent(b),"baseline differential: "+a.describe()+" vs "+b.describe());
    check(a.equivalent(c),"optimized differential: "+a.describe()+" vs "+c.describe());
    check(a.state().status==status,"expected status");
    if(status==Status::Halted)check(a.state().result==result,"expected result");
    if(status==Status::Trapped)check(a.state().error==err,"expected trap");
}
int main(){
    try{
        auto calc=Project::load("examples/calc/project.mvm");
        auto loop=Project::load("examples/while/project.mvm");
        auto p=calc.compile("2+3*4-(8/2)+-1");
        differential(calc.machine,p,100,Status::Halted,9);
        const auto wildcard=Grammar::parse("start = . INT EOF;");
        const auto wildcard_lowering=Lowering::parse("lower start { emit PUSH(value(0)); emit HALT(); }");
        wildcard_lowering.validate(calc.machine,wildcard);
        const auto parsed=wildcard.parse_source("\"tag\" 42");
        check(parsed.rule=="start"&&parsed.children.size()==1&&parsed.children[0].rule=="INT",
              "wildcard consumes a lexer token without producing an AST child");
        differential(calc.machine,wildcard_lowering.compile(calc.machine,parsed),10,Status::Halted,42);
        rejects([&]{wildcard.parse_source("");},"wildcard cannot consume EOF");
        const auto period=Grammar::parse("Start = \".\" EOF;");
        check(period.parse_source(".").rule=="Start","quoted period remains a literal");
        rejects([&]{period.parse_source("anything");},"literal period does not match arbitrary tokens");
        rejects([]{Grammar{}.parse_source("");},"uninitialized grammar raises a diagnostic");
        std::string trailing_error;
        try{Grammar::parse("A = INT*;").parse_source("1 x");}
        catch(const Diagnostic& error){trailing_error=error.what();}
        check(trailing_error.find("byte 2")!=std::string::npos&&trailing_error.find("EOF")!=std::string::npos,
              "trailing-input diagnostic includes EOF at the farthest failure");
        differential(calc.machine,calc.compile("3/0"),100,Status::Trapped,0,Error::DivideByZero);
        differential(calc.machine,calc.compile("2+3"),0,Status::Yielded);
        differential(calc.machine,calc.compile("0x8000000000000000 / -1"),100,Status::Halted,Word{1}<<63);
        differential(calc.machine,calc.compile("0xffffffffffffffff + 1"),100,Status::Halted,0);
        auto lp=loop.compile(read_file("examples/while/demo.while"));
        differential(loop.machine,lp,100000,Status::Halted,5050);
        differential(loop.machine,loop.compile("let i=0; while i==0 do end return i;"),100,Status::Yielded);
        differential(loop.machine,loop.compile("return read(5000);"),100,Status::Trapped,0,Error::Bounds);
        differential(loop.machine,loop.compile("let x=2; if x==3 then let x=9; else let x=8; end return x;"),100,Status::Halted,8);
        Runtime a(loop.machine),b(loop.machine);
        interpret(loop.machine,lp,a,100000);
        auto stats=adaptive(loop.machine,lp,b,100000,loop.policy);check(a.equivalent(b),"adaptive OSR");
        check(stats.interpreted_steps==10&&stats.baseline_steps==20&&stats.optimized_steps==1289,"tier step counts");
        Runtime chunked(loop.machine);Jit j(loop.machine,lp);for(unsigned n=0;n<2000&&chunked.state().status!=Status::Halted;n++)j.run(chunked,1);
        check(a.equivalent(chunked),"native resume after each instruction");
        Runtime switched(loop.machine);interpret(loop.machine,lp,switched,4);j.run(switched,5);interpret(loop.machine,lp,switched,10);j.run(switched,100000);
        check(a.equivalent(switched),"cross-tier resume");
        auto vr=verify(loop.machine,lp);check(vr.max_stack==2&&vr.reachable==lp.code.size(),"verification metadata");

        auto extra=Machine::parse(R"(
            machine Extra {
              stack=12; slots=3; memory=2;
              instruction P(n:i64) stack 0 -> 1 {push(n);next;}
              instruction ORDER() stack 2 -> 1 {push(pop()-pop()); next;}
              instruction EARLY(x:target) stack 1 -> 0 {
                if(pop()==0){jump(x);}
                next;
              }
               instruction CHECK() stack 1 -> 0 {require(pop());next;}
               instruction BITS() stack 2 -> 1 {let b=pop();let a=pop();push((a >> b) ^ (a << b));next;}
               instruction WRITE_THEN_READ() stack 1 -> 0 {
                 write(0,pop()); store(0,steps()); write(1,read(2)); next;
               }
               instruction END() stack 1 -> 0 {halt(pop());}
              instruction FAIL() stack 0 -> 0 {trap;}
            }
        )");
        differential(extra,assemble(extra,"P 2\nP 9\nORDER\nEND\n"),10,Status::Halted,7);
        differential(extra,assemble(extra,"P 0\nEARLY done\nP 8\nEND\ndone: P 5\nEND\n"),10,Status::Halted,5);
        differential(extra,assemble(extra,"P 1\nEARLY done\nP 8\nEND\ndone: P 5\nEND\n"),10,Status::Halted,8);
        differential(extra,assemble(extra,"P 0\nCHECK\nFAIL\n"),10,Status::Trapped,0,Error::Requirement);
        differential(extra,assemble(extra,"FAIL\n"),10,Status::Trapped,0,Error::ExplicitTrap);
        differential(extra,assemble(extra,"P 0xffffffffffffffff\nP 1\nBITS\nEND\n"),10,Status::Halted,1);
        const auto effect_program=assemble(extra,"P 9\nWRITE_THEN_READ\nP 7\nEND\n");
        JitOptions baseline_options;
        baseline_options.optimize=false;
        Jit effect_baseline(extra,effect_program,baseline_options), effect_optimized(extra,effect_program);
        Runtime effect_reference(extra), effect_a(extra), effect_b(extra);
        for(Word budget : {0, 1, 1, 3}){
            interpret(extra,effect_program,effect_reference,budget);
            effect_baseline.run(effect_a,budget);
            effect_optimized.run(effect_b,budget);
            check(effect_reference.equivalent(effect_a)&&effect_reference.equivalent(effect_b),
                  "tiers agree at every yield and trap");
        }
        const auto& trapped=effect_reference.state();
        check(trapped.status==Status::Trapped&&trapped.error==Error::Bounds,"fault during argument evaluation");
        check(trapped.pc==1&&trapped.steps==2&&trapped.sp==0,"trap preserves instruction PC, step count and prior pop");
        check(trapped.memory[0]==9&&trapped.memory[1]==0&&trapped.slots[0]==2,
              "earlier effects survive a trap; later writes do not occur");
        // Generated random straight-line calculator program, one native module, many arithmetic cases.
        std::mt19937_64 rng(2026);Program random;
        auto emit=[&](const std::string& n,std::vector<Word> args={}){random.code.push_back({static_cast<std::uint32_t>(calc.machine.opcode(n)),std::move(args)});};
        Word expected=rng();emit("PUSH",{expected});
        for(unsigned i=0;i<100;++i){Word n=rng();emit("PUSH",{n});switch(i%3){case 0:emit("ADD");expected+=n;break;case 1:emit("SUB");expected-=n;break;case 2:emit("MUL");expected*=n;break;}}
        emit("HALT");differential(calc.machine,random,1000,Status::Halted,expected);
        // Negative grammar/semantic/bytecode tests.
        rejects([]{Grammar::parse("A = A \"x\" | \"y\";");},"left recursion");
        rejects([]{Grammar::parse("A = (EOF)*;");},"nullable repetition");
        rejects([]{Grammar::parse("A = B;");},"undefined production");
        rejects([&]{calc.compile("1+++2");},"source syntax error");
        rejects([&]{calc.compile("999999999999999999999999");},"literal overflow");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {pop(); next;}}");},"unknown statement");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {let a=pop();next;}}");},"static transition underflow");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {push(1);next;}}");},"effect mismatch");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {jump(0);}}");},"dynamic jump rejected");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {let a=1;}}");},"missing terminator");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {if(1){push(1);}next;}}");},"inconsistent branch effect");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {let a=bogus();next;}}");},"unknown effect primitive");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {let a=b;next;}}");},"undefined local");
        rejects([]{Machine::parse("machine M {instruction X(true:i64) stack 0 -> 0 {halt(true);}}");},
                "reserved boolean operand name");
        rejects([]{Machine::parse("machine M {instruction X() stack 0 -> 0 {let false=1;halt(false);}}");},
                "reserved boolean local name");
        rejects([&]{assemble(calc.machine,"ADD\nHALT\n");},"bytecode underflow");
        rejects([&]{assemble(calc.machine,"PUSH 1\n");},"fall-off");
        rejects([&]{assemble(loop.machine,"JMP 99\n");},"invalid target");
        rejects([&]{assemble(loop.machine,"LOAD 999\nHALT\n");},"invalid slot");
        rejects([&]{assemble(loop.machine,"LOAD missing\nHALT\n");},"undeclared assembly slot");
        rejects([&]{assemble(loop.machine,".slot same\n.slot \"same\"\nPUSH 0\nHALT\n");},"duplicate quoted slot");
        rejects([&]{assemble(loop.machine,"LOAD -18446744073709551615\nHALT\n");},"negative slot cannot wrap");
        rejects([&]{assemble(loop.machine,"PUSH 1\nJZ end\nPUSH 2\nend: PUSH 3\nHALT\n");},"join disagreement");
        rejects([&]{verify(calc.machine,Program{{Op{999,{}}},{}});},"invalid opcode");
        rejects([&]{verify(calc.machine,Program{{Op{0,{}}},{}});},"invalid arity");
        // Transient peak should be validated as well as overall stack effect.
        auto peak=Machine::parse("machine P {stack=1;instruction ADD() stack 0 -> 0 {push(1);push(2);let a=pop();let b=pop();next;}instruction END() stack 0 -> 0 {halt(0);}}");
        rejects([&]{assemble(peak,"ADD\nEND\n");},"transient stack overflow");
        // Text/binary round trip and rejection of corrupt or incompatible images.
        TemporaryDirectory scratch;
        const auto retry_program=calc.compile("1");
        Policy retry_policy;
        retry_policy.baseline_after=1;
        retry_policy.native.compiler=(scratch.path/"missing-cxx").string();
        for(bool previously_yielded : {false,true}){
            Runtime retry(calc.machine);
            if(previously_yielded)interpret(calc.machine,retry_program,retry,1);
            rejects([&]{adaptive(calc.machine,retry_program,retry,2,retry_policy);},"failed adaptive compiler launch");
            const auto& state=retry.state();
            check(state.status==Status::Yielded&&state.error==Error::None&&state.pc==1&&state.steps==1,
                  "compiler failure preserves the latest yield boundary");
            interpret(calc.machine,retry_program,retry,1);
            check(state.status==Status::Halted&&state.result==1,"reference execution can resume after compiler failure");
        }
        auto t=scratch.path/"roundtrip.mbc";
        const auto named=assemble(loop.machine,
            "PUSH 42\nSTORE \"counter value\"\nLOAD \"counter value\"\nHALT\n.slot \"counter value\"\n");
        const auto named_text=assemble(loop.machine,disassemble(loop.machine,named));
        check(named_text.slots==std::vector<std::string>{"counter value"},"quoted slot name survives assembly");
        save_bytecode(loop.machine,named_text,t);
        const auto named_binary=load_bytecode(loop.machine,t);
        check(disassemble(loop.machine,named_binary)==disassemble(loop.machine,named),"named slot binary roundtrip");
        differential(loop.machine,named_binary,10,Status::Halted,42);
        auto oversized=named;
        oversized.slots[0]=std::string(4097,'x');
        rejects([&]{save_bytecode(loop.machine,oversized,t);},"writer rejects a slot name the loader cannot read");
        check(load_bytecode(loop.machine,t).slots==named.slots,"rejected write preserves previous bytecode");
        save_bytecode(loop.machine,lp,t);auto reloaded=load_bytecode(loop.machine,t);
        check(disassemble(loop.machine,reloaded)==disassemble(loop.machine,lp),"bytecode roundtrip");
        auto text=assemble(loop.machine,disassemble(loop.machine,lp));check(disassemble(loop.machine,text)==disassemble(loop.machine,lp),"assembly roundtrip");
        rejects([&]{load_bytecode(calc.machine,t);},"fingerprint mismatch");
        {std::ofstream f(t,std::ios::app);f.put('x');}rejects([&]{load_bytecode(loop.machine,t);},"trailing bytecode");
        {std::ofstream f(t,std::ios::trunc);f<<"MACHBC01";}rejects([&]{load_bytecode(loop.machine,t);},"truncated bytecode");
        std::cout<<"PASS "<<count<<" assertions\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
