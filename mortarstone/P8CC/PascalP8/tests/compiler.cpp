#include <pascalp8/compiler.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <set>
#include <source_location>
using namespace p8code;
static unsigned checks=0;
static void check(bool yes,std::string_view reason){++checks;if(!yes)throw Error(std::string(reason));}
template<class F> void reject(F f,std::source_location where=std::source_location::current()){
    ++checks;try{f();}catch(const Error&){return;}throw Error("expected rejection at line "+std::to_string(where.line()));
}
static std::string read(const std::filesystem::path& file){
    std::ifstream in(file);require(bool(in),"cannot open "+file.string());return {(std::istreambuf_iterator<char>(in)),{}};
}
static Execution run(const Module& m,const HostServices* host=nullptr){
    auto wire=encode(m);check(decode(wire)==m&&encode(decode(wire))==wire,"canonical binary");
    check(assemble(disassemble(m))==m,"assembly fidelity");
    return Interpreter(load_verified(wire),{},host).run();
}
static Word scalar_result(const Module& m,const HostServices* host=nullptr){
    auto r=run(m,host);check(r.results.size()==1&&scalar(m.types[r.results[0].type]),"expected scalar result");return r.results[0].bits;
}
struct Processes : ProcessProvider{
    unsigned starts=0,polls=0,closes=0;
    std::optional<Word> spawn(const CommandPlan& p) override{check(p.program=="/bin/echo"&&p.argv==std::vector<std::string>{"a ; $b"},"argv exact, not shell evaluation");++starts;return 101;}
    std::optional<std::int32_t> poll(Word h) override{check(h==101,"process identity");if(++polls==1)return {};return 42;}
    std::optional<Word> take_pipe(Word,Id) override{return {};}
    bool terminate(Word) override{return false;}
    void close_process(Word h)noexcept override{if(h==101)++closes;}
    void close_pipe(Word)noexcept override{}
};
struct Events : EventProvider{
    unsigned registrations=0,polls=0,releases=0;
    std::optional<Word> register_wait(Id kind,Word value) override{check(kind==0&&value==99,"event kind and registration");++registrations;return 303;}
    std::optional<Word> poll(Word h) override{check(h==303,"event identity");if(++polls==1)return {};return 9;}
    void deregister(Word h)noexcept override{if(h==303)++releases;}
};
int main(int argc,char** argv){
    try{
        require(argc==2,"examples directory required");
        std::filesystem::path dir=argv[1];
        {
            const auto result = pascalp8::translate("program p: integer; begin return 42 end.");
            check(result.module && load_verified(result.object) == *result.module, "Shiba30 object handoff");
            check(result.stages == std::vector<std::string>{
                "input", "prepare", "parse", "analyze", "wetstone-analysis", "transform", "emit-p8code"
            }, "Shiba30 stage order");
            const auto invalid = pascalp8::translate("program p: integer;\nbegin return true end.",
                                                    {.filename = "example.p8pas"});
            check(!invalid.module && invalid.object.empty() && !invalid.diagnostics.empty(),
                  "semantic failure must not emit an object");
            check(invalid.diagnostics.front().line == 2 &&
                  invalid.diagnostics.front().file == "example.p8pas", "semantic diagnostic location");
            auto divides_by_zero = [](const pascalp8::Report& report) {
                return report.code == "pascalp8.analysis.division-by-zero" &&
                       report.severity == pascalp8::Severity::warning;
            };
            const auto traps = pascalp8::translate("program p: integer;\nbegin return 84 div 0 end.");
            const auto warning = std::find_if(traps.diagnostics.begin(), traps.diagnostics.end(), divides_by_zero);
            check(traps.module && warning != traps.diagnostics.end() && warning->line == 2,
                  "Wetstone zero divisor is advisory and source-spanned");
            reject([&]{ Interpreter(*traps.module).run(); });
            const auto unreachable = pascalp8::translate(
                "program p: integer; begin if false then return 84 div 0 else return 42 end.");
            check(unreachable.module &&
                  std::none_of(unreachable.diagnostics.begin(), unreachable.diagnostics.end(), divides_by_zero),
                  "Wetstone does not warn about a divisor on an infeasible edge");
            const auto source = "program p: integer; begin return 42 end";
            check(!pascalp8::translate(source).module, "repair requires opt-in");
            const auto fixed = pascalp8::translate(source, {.repair = true});
            check(fixed.repaired_source && *fixed.repaired_source == std::string(source) + "." &&
                  fixed.module && scalar_result(*fixed.module) == 42 &&
                  !fixed.original_diagnostics.empty(), "repair must recompile to verified P8Code");
            const auto assertion = pascalp8::compile("program p: integer; begin assert(false); return 42 end.");
            bool assertion_trapped = false;
            try {
                Interpreter(assertion).run();
            } catch (const Error& error) {
                assertion_trapped = std::string_view(error.what()) == "explicit trap 4";
            }
            check(assertion_trapped, "a false assertion takes P8 trap 4");
        }
        {
            const pascalp8::CompileOptions options{.rewrite = true};
            const std::string source =
                "program p: boolean; begin return not (true or false xor true) = true end.";
            const auto plain = pascalp8::translate(source);
            const auto folded = pascalp8::translate(source, options);
            const auto stage = std::find(folded.stages.begin(), folded.stages.end(), "parse");
            check(stage != folded.stages.end() && std::next(stage) != folded.stages.end() &&
                  *std::next(stage) == "asdl-rewrite", "ASDL rewrites run after parsing");
            check(folded.module && folded.object.size() < plain.object.size() &&
                  scalar_result(*folded.module) == 1, "ASDL folds closed Boolean expressions left to right");

            const auto eager = pascalp8::translate(
                "program p: integer; global x: integer; "
                "function called(): boolean; begin x := 42; return true end; "
                "begin if false and called() then return 0 else return x end.", options);
            check(eager.module && scalar_result(*eager.module) == 42, "rewrites preserve eager calls");
            const auto invalid = pascalp8::translate(
                "program p: integer; begin if not true then return false else return 42 end.", options);
            check(!invalid.module, "rewrites cannot hide invalid branches");

            const auto repaired = pascalp8::translate(
                "program p: boolean; begin return false <> true end", {.repair = true, .rewrite = true});
            check(repaired.repaired_source && repaired.module &&
                  std::find(repaired.stages.begin(), repaired.stages.end(), "asdl-rewrite") != repaired.stages.end() &&
                  scalar_result(*repaired.module) == 1, "repair replays opted-in rewrites");
        }
        std::set<Opcode> reached;
        for(auto& path:std::filesystem::directory_iterator(dir)){
            if(path.path().extension()!=".p8pas"||path.path().stem()=="host")continue;
            try{
                auto m=pascalp8::compile(read(path.path()));auto r=run(m);
                check(r.results.size()==1&&r.results[0].bits==42,path.path().string());
                if(path.path().stem()=="select")check(r.virtual_time==5,"earliest timer selection");
                if(path.path().stem()=="cancel")check(r.virtual_time==0,"cancel before timer advance");
                for(auto& f:m.functions)for(auto& b:f.blocks)for(auto& i:b.code)reached.insert(i.op);
            }catch(const std::exception& e){throw Error(path.path().string()+": "+e.what());}
        }
        auto hostmod=pascalp8::compile(read(dir/"host.p8pas"));
        reject([&]{Interpreter(hostmod).run();});
        auto p=std::make_shared<Processes>();auto e=std::make_shared<Events>();HostServices h;
        h.native[0]=[](const auto& a){check(a.empty(),"native arity");return std::vector<Word>{0};};
        h.native[1]=[](const auto&){return std::vector<Word>{1};};
        h.processes[0]=p;h.events[1]=e;h.wait=[](){return true;};
        check(scalar_result(hostmod,&h)==42,"host result");
        check(p->starts==1&&p->polls==2&&p->closes==1,"process cleanup");
        check(e->registrations==1&&e->polls==2&&e->releases==1,"event cleanup");
        for(auto& f:hostmod.functions)for(auto& b:f.blocks)for(auto& i:b.code)reached.insert(i.op);
        auto expression=[](std::string s){return pascalp8::compile("program test: integer; begin return "+s+" end.");};
        std::mt19937 rng(0x50384343);
        for(unsigned i=0;i<512;++i){
            auto a=static_cast<int>(rng()%401)-200,b=static_cast<int>(rng()%401)-200,c=static_cast<int>(rng()%31)+1;
            auto src="("+std::to_string(a)+"+"+std::to_string(b)+")*"+std::to_string(c);
            auto m=expression(src);check(scalar_result(m)==(static_cast<Word>((a+b)*c)&0xffffffffu),"integer differential");
            auto loop="program loops: integer; var i,x: integer; begin x:=0; for i:=1 to "+std::to_string(c)+" do x:=x+i; return x end.";
            check(scalar_result(pascalp8::compile(loop))==static_cast<Word>(c*(c+1)/2),"loop differential");
        }
        check(scalar_result(pascalp8::compile("program p: u64; begin return u64(18446744073709551615) end."))==~Word{0},"full u64 literal");
        check(scalar_result(pascalp8::compile("program p: i64; begin return i64(-9223372036854775808) end."))==(Word{1}<<63),"full i64 literal");
        check(scalar_result(pascalp8::compile("program p: integer; begin wrapping return 2147483647+1 end."))==0x80000000u,"wrapping");
        check(scalar_result(pascalp8::compile("program p: integer; begin saturating return 2147483647+1 end."))==0x7fffffffu,"saturating");
        reject([&]{Interpreter(expression("2147483647+1")).run();});
        const std::string cleanup="program p: integer; global x: integer=40; procedure f() captures(d:integer); begin x:=x+d end; procedure run(); begin defer closure(f,2) end; begin run; return x end.";
        check(scalar_result(pascalp8::compile(cleanup))==42,"defer updates actual global after call");
        const std::string intrinsic="program p: integer; type SmallSet=set of byte; intrinsic has(s:SmallSet; n:byte):boolean='S.MEM'(SmallSet); var s:SmallSet; begin s:=set_add(set_empty(),byte(42)); if has(s,byte(42)) then return 42 else return 0 end.";
        check(scalar_result(pascalp8::compile(intrinsic))==42,"typed intrinsic");
        for(auto source:{
            "program p: integer; begin return true end.",
            "program p: integer; var i:integer; begin for i:=1 to 5 do i:=2; return 42 end.",
            "program p: integer; function f(x:integer):integer; forward; begin return 42 end.",
            "program p: integer; native function bad():own<integer>; begin return 42 end.",
            "program p: integer; var x:own<integer>; begin x:=box(42); return 42 end.",
            "program p: integer; var x:own<integer>; begin x:=box(42); drop move(x); return unbox(move(x)) end.",
            "program p: integer; var x:own<integer>; begin x:=box(42); x:=box(2); return unbox(move(x)) end.",
            "program p: integer; var x:integer; begin borrow_mut x := x+1; return x end.",
            "program p: integer; type S=sum A | B end; var x:S; begin x:=S.A(); case move(x) of A:return 42 end end.",
            "program p: integer; type R=recursive record x:R; end; begin return 42 end.",
            "program p: integer; function f():integer captures(x:integer); begin return x end; var c:closure of f; begin c:=stackclosure(f,42); return call(move(c)) end.",
            "async program p: integer; async function f():integer; begin return 42 end; var x:integer; begin borrow_mut x := await f(); return x end.",
            "program p: integer; begin return await timer(u64(1)) end.",
            "program p: integer; global x:atomic<integer> = 42; begin return atomic_load(x,3) end.",
            "program p: integer; intrinsic bad(x:integer):boolean='ORD'(boolean); begin return 42 end.",
            "program p: integer; intrinsic bad(x:integer):integer='UJP'(0); begin return 42 end.",
            "program p: integer; native function bad():own<integer>; begin return unbox(bad()) end.",
            "async program p: integer; type P=record t:tx<integer>; end; var s:session<P,0,0>; var r:session<P,0,1>; begin bind(s,r):=open_session<P>(); drop await session_receive(move(s)); return 42 end.",
            "program p: integer; begin return i32(2147483648) end.",
            "program p: integer; begin return u64(-1) end.",
            "program p: integer; begin return 42 end. garbage",
            "program p: integer; begin return 42 { unterminated",
            "program p: integer; begin return 42 end",
            "program p: integer; begin if true then return 42 end.",
            "program p: integer; type Pair=record x:integer; y:integer; end; var p:Pair; var x:integer; begin p:=Pair(1,2); unpack move(p) into (x,x); return x end."
        })reject([&]{pascalp8::compile(source);});
        // Mutate source bytes, checking accepted modules are verified and codecs round-trip.
        auto orig=read(dir/"arithmetic.p8pas");
        for(unsigned i=0;i<1500;++i){
            auto s=orig;s[rng()%s.size()]=static_cast<char>(rng()%128);
            try{auto m=pascalp8::compile(s);check(load_verified(encode(m))==m,"mutated source roundtrip");}
            catch(const Error&){++checks;}
        }
        reject([&]{pascalp8::compile("program p: integer; begin return "+std::string(200,'(')+"42"+std::string(200,')')+" end.");});
        std::cout<<"Pascal-P8 checks="<<checks<<"; distinct example opcodes="<<reached.size()<<'\n';
        return 0;
    }catch(const std::exception& e){std::cerr<<"test failed: "<<e.what()<<" after "<<checks<<" checks\n";return 1;}
}
