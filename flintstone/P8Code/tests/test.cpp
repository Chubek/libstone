#include <p8code/p8code.hpp>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <random>
#include <set>
#include <source_location>
using namespace p8code;
static unsigned checks=0;
static void check(bool result,const char* what) {++checks;if(!result)throw std::runtime_error(what);}
template<class F> void reject(F f,std::source_location site=std::source_location::current()) {++checks;try{f();}catch(const Error&){return;}throw std::runtime_error("expected rejection at line "+std::to_string(site.line()));}
static Module parsed(std::string_view text){auto m=assemble(text);verify(m);return m;}
static Module wrapped(std::string_view body,std::string_view extra=".features 1 0\n.sig 0 1 5\n.func 0 0 0\n.block 0\n"){
    return assemble(std::string(extra)+std::string(body)+"\n.end\n");
}
static Word scalar_run(const Module& m,Limits l={}) {
    auto x=Interpreter(m,l).run();check(x.results.size()==1,"one result");return x.results[0].bits;
}
static std::string trap(const Module& m) {
    try { Interpreter(m).run(); }
    catch (const Error& e) { return e.what(); }
    return {};
}
static void test_optimizer() {
    using O=Opcode;
    const auto arithmetic=wrapped("LDI 5 40\nNOP\nLDI 5 2\nADD 5 0\nLDI 5 7\nDROP 5\nLDI 0 1\nPOP\nRET");
    const auto folded=optimize(arithmetic);
    check(folded.functions[0].blocks[0].code==std::vector<Instruction>{{O::LDI,{i32,42}},{O::RET,{}}},
          "fold checked constants and remove dead scalar literals");
    check(scalar_run(arithmetic)==scalar_run(folded)&&optimize(folded)==folded,"optimizer result and idempotence");
    check(load_verified(encode(folded))==folded,"optimized binary roundtrip");
    reject([]{optimize(wrapped("NOP\nPOP\nRET"));});

    struct FoldCase { Id result; const char* text; Word bits; };
    for (const FoldCase& c : std::initializer_list<FoldCase>{
         {i8,"LDI 1 127\nLDI 1 1\nADD 1 1",128},
         {i8,"LDI 1 127\nLDI 1 1\nADD 1 2",127},
         {i8,"LDI 1 -128\nNEG 1 2",127},
         {u8,"LDI 2 0\nBNOT 2",255},
         {i64,"LDI 1 -1\nCONV 1 7 0",~Word{0}},
         {u8,"LDI 1 -1\nCONV 1 2 2",0},
         {boolean,"LDI 1 -1\nLDI 1 1\nCMP 1 2",1},
         {boolean,"LDI 0 1\nLDI 0 0\nCMP 0 1",1},
         {i8,"LDI 1 -128\nLDI 6 256\nSHR 1 1",255},
         {i8,"LDI 1 -128\nLDI 6 256\nSHL 1",0},
         {i8,"LDI 1 -100\nLDI 1 7\nDIV 1 0",242},
         {i8,"LDI 1 -100\nLDI 1 7\nREM 1",254}}) {
        const auto m=wrapped(std::string(c.text)+"\nRET",
                             ".sig 0 1 "+std::to_string(c.result)+"\n.func 0 0 0\n.block 0\n");
        const auto opt=optimize(m);
        check(opt.functions[0].blocks[0].code.size()==2,"numeric result folded to one literal");
        check(scalar_run(m)==c.bits&&scalar_run(opt)==c.bits,"typed numeric fold differential");
    }

    for (auto body : {"LDI 1 127\nLDI 1 1\nADD 1 0", "LDI 1 -128\nNEG 1 0",
                      "LDI 1 4\nLDI 1 0\nDIV 1 1", "LDI 1 -128\nLDI 1 -1\nDIV 1 2",
                      "LDI 1 -128\nLDI 1 -1\nREM 1", "LDI 5 128\nCONV 5 1 0",
                      "LDI 1 42\nCHK 1 0 1"}) {
        const auto m=wrapped(std::string(body)+"\nPOP\nLDI 5 42\nRET",
                             ".const 1 0\n.const 1 1\n.sig 0 1 5\n.func 0 0 0\n.block 0\n");
        const auto opt=optimize(m);
        const auto before=trap(m);
        check(!before.empty()&&trap(opt)==before&&opt==m,"discarded trapping result still traps");
    }
    const auto large=wrapped("LDC 8 0\nLDI 8 2\nADD 8 0\nRET",
                             ".const 8 9223372036854775808\n.sig 0 1 8\n.func 0 0 0\n.block 0\n");
    check(optimize(large)==large,"leave a wide unsigned result with no existing pool entry");
    auto pooled=large;
    pooled.constants.push_back({u64,(Word{1}<<63)+2});
    const auto pooled_opt=optimize(pooled);
    check(pooled_opt.constants==pooled.constants&&
          pooled_opt.functions[0].blocks[0].code.front()==Instruction{O::LDC,{u64,1}},
          "reuse a wide unsigned constant without changing pool IDs");
    check(scalar_run(pooled)==scalar_run(pooled_opt),"unsigned constant-pool differential");
    const auto wider_code=wrapped("LDI 8 1\nLDI 6 62\nSHL 8\nRET",
                                  ".sig 0 1 8\n.func 0 0 0\n.block 0\n");
    check(optimize(wider_code)==wider_code,"fold may not grow the encoded code");
    const auto safepoint=wrapped("LDI 5 40\nSAFEPOINT\nLDI 5 2\nADD 5 0\nRET");
    check(optimize(safepoint)==safepoint,"preserve the live stack at a safepoint");

    const auto identity=wrapped("LOD 0 0\nLDI 1 0\nADD 1 0\nLDI 1 1\nDIV 1 2\nRET",
                                ".sig 1 1 1 1\n.func 0 0 0\n.block 0\n");
    const auto identity_opt=optimize(identity);
    check(identity_opt.functions[0].blocks[0].code==std::vector<Instruction>{{O::LOD,{0,0}},{O::RET,{}}},
          "eliminate right identities with an unknown left operand");
    for (Word bits=0;bits<256;++bits)
        check(Interpreter(identity).run({bits}).results[0].bits==
              Interpreter(identity_opt).run({bits}).results[0].bits,"identity differential");
    const auto poisoned=wrapped("LDI 5 1\nLDI 5 0\nDIV 5 0\nLDI 5 0\nMUL 5 1\nRET");
    check(optimize(poisoned)==poisoned,"multiplication by zero cannot erase a trapping producer");
    const auto global=wrapped("GLOD 0\nLDI 5 0\nADD 5 0\nRET",
                              ".global 5 -\n.sig 0 1 5\n.func 0 0 0\n.block 0\n");
    check(optimize(global).functions[0].blocks[0].code.size()==2&&
          trap(optimize(global))=="load of uninitialized global","keep a possibly trapping load");

    const auto branch=parsed(R"(.sig 0 1 5
.func 0 0 0
.block 0
 LDI 5 1
 LDI 5 1
 CMP 5 0
 FJP 1 2
.block 0
 LDI 5 9
 RET
.block 0
 LDI 5 42
 RET
.end
)");
    const auto branch_opt=optimize(branch);
    check(branch_opt.functions[0].blocks.size()==3&&
          branch_opt.functions[0].blocks[0].code==std::vector<Instruction>{{O::LDI,{boolean,1}},{O::FJP,{1,2}}},
          "fold branch condition while retaining verifier-visible edges");
    check(scalar_run(branch)==scalar_run(branch_opt),"branch differential");
}
int main() {
    try {
        test_optimizer();
        std::set<unsigned> ids;std::set<std::string_view> names;
        for(auto i:isa){check(ids.insert(static_cast<unsigned>(i.code)).second,"unique opcode");check(names.insert(i.name).second,"unique name");
            Instruction sample{i.code,{}};auto kinds=i.operands;
            while(!kinds.empty()) {
                auto p=kinds.find(',');sample.args.push_back(kinds.substr(0,p)=="integer_immediate"?-5:123);
                if(p==std::string_view::npos)break;
                kinds.remove_prefix(p+1);
            }
            Bytes b;encode_instruction(b,sample);Reader r(b);
            check(decode_instruction(r)==sample&&r.remaining()==0,"all opcode codecs");
        }
        check(ids.size()==183&&profiles.size()==16,"draft counts");
        for(unsigned n=0;n<256;++n)if(!ids.count(n)){Bytes b{static_cast<std::uint8_t>(n)};reject([&]{Reader r(b);decode_instruction(r);});}
        for(auto n:{std::int64_t{-65},std::int64_t{-64},std::int64_t{63},std::int64_t{64},
                    std::numeric_limits<std::int64_t>::min(),std::numeric_limits<std::int64_t>::max()}) {
            Bytes b;put_s(b,n);Reader r(b);check(r.s()==n&&!r.remaining(),"SLEB extrema");
        }
        for(auto n:{Word{0},Word{127},Word{128},~Word{0}}){Bytes b;put_u(b,n);Reader r(b);check(r.u()==n&&!r.remaining(),"ULEB extrema");}
        reject([]{Bytes b{128,0};Reader r(b);r.u();});
        reject([]{Bytes b{255,127};Reader r(b);r.s();});
        const auto mod=dynamo_model();check(mod.validate().ok()&&ds::SemanticModel::from_json(mod.to_json()).canonical_hash()==mod.canonical_hash(),"real Dynamo model");
        const auto s8=builtin_types()[i8], u=builtin_types()[u8];
        for(int x=-128;x<=127;++x)for(int y=-128;y<=127;++y) {
            for(auto op:{Opcode::ADD,Opcode::SUB,Opcode::MUL}) {
                int n=op==Opcode::ADD?x+y:op==Opcode::SUB?x-y:x*y;
                auto xb=static_cast<Word>(x)&255,yb=static_cast<Word>(y)&255;
                check(evaluate(op,s8,xb,yb,1)==(static_cast<Word>(n)&255),"signed wrap differential");
                check(evaluate(op,s8,xb,yb,2)==(static_cast<Word>(std::clamp(n,-128,127))&255),"signed saturation differential");
                if(n>=-128&&n<=127)check(evaluate(op,s8,xb,yb,0)==(static_cast<Word>(n)&255),"checked differential");
                else reject([&]{evaluate(op,s8,xb,yb,0);});
            }
            check(evaluate(Opcode::CMP,s8,static_cast<Word>(x),static_cast<Word>(y),2)==(x<y),"signed compare");
        }
        for(unsigned x=0;x<256;++x)for(unsigned y=0;y<256;++y)
            check(evaluate(Opcode::MUL,u,x,y,2)==std::min(x*y,255u),"unsigned saturation");
        check(evaluate(Opcode::SHL,s8,2,256)==0,"shift amount must not narrow");
        check(evaluate(Opcode::SHR,s8,128,256,1)==255,"arithmetic large shift");
        reject([&]{evaluate(Opcode::DIV,builtin_types()[i64],Word{1}<<63,~Word{0});});
        reject([&]{evaluate(Opcode::ADD,builtin_types()[u64],~Word{0},1);});
        check(convert(builtin_types()[i8],builtin_types()[i64],255,0)==~Word{0},"sign extending conversion");
        reject([&]{convert(builtin_types()[i8],builtin_types()[u64],255,0);});
        const auto arithmetic=wrapped("LDI 5 40\nLDI 5 2\nADD 5 0\nRET");
        check(scalar_run(arithmetic)==42,"arithmetic");
        const auto wire=encode(arithmetic);
        check(decode(wire)==arithmetic&&assemble(disassemble(arithmetic))==arithmetic&&encode(decode(wire))==wire,"roundtrip text and binary");
        for(std::size_t n=0;n<wire.size();++n)reject([&]{decode(std::span(wire).first(n));});
        auto mutate=wire;mutate[36+32]=1;reject([&]{decode(mutate);});
        mutate=wire;mutate[36+8]=0;reject([&]{decode(mutate);});
        mutate=wire;mutate.push_back(0);reject([&]{decode(mutate);});
        for(auto str:{"POP\nRET","LDI 5 2\nRET\nNOP","LDI 2 -1\nRET","LDI 5 1\nUJP 7"})reject([&]{verify(wrapped(str));});
        reject([&]{verify(wrapped("LDI 5 1\nLDI 5 0\nDIV 5 9\nRET"));});
        reject([&]{Interpreter(arithmetic,Limits{2}).run();});
        const auto loop=parsed(R"(.sig 0 1 5
.func 0 0 1 5
.block 0
 LDI 5 0
 STR 0 0
 UJP 1
.block 0
 LOD 0 0
 LDI 5 42
 CMP 5 2
 FJP 3 2
.block 0
 LOD 0 0
 INC 5 0
 REPL 0 0
 POP
 UJP 1
.block 0
 LOD 0 0
 RET
.end
)");
        check(scalar_run(loop)==42,"verified loop");
        auto invalid=loop;invalid.functions[0].blocks[2].code[2]={Opcode::POP,{}};reject([&]{verify(invalid);});
        const auto borrow=parsed(R"(.features 3 0
.sig 0 1 5
.func 0 0 1 5
.block 0
 LDA 0 0
 BINIT 0
 LDI 5 40
 RINIT 5
 BREB 1 0
 LDI 5 42
 RREPL 5
 POP
 BJOIN
 BEND
 LOD 0 0
 RET
.end
)");
        check(scalar_run(borrow)==42,"builder and reborrow");
        auto conflict=wrapped("LDI 5 1\nSTR 0 0\nLDA 0 0\nBRM 0\nLOD 0 0\nRET",
            ".features 3 0\n.sig 0 1 5\n.func 0 0 1 5\n.block 0\n");
        reject([&]{verify(conflict);});
        auto owned=parsed(R"(.features 3 0
.type own 5
.sig 0 1 5
.func 0 0 1 9
.block 0
 LDI 5 42
 BOX 5
 STR 0 0
 TAK 0 0
 UNBOX 5
 RET
.end
)");
        check(scalar_run(owned)==42,"heap unique box");
        auto duplicate=owned;duplicate.functions[0].blocks[0].code[3]={Opcode::LOD,{0,0}};reject([&]{verify(duplicate);});
        auto leak=owned;leak.functions[0].blocks[0].code={{Opcode::LDI,{5,42}},{Opcode::BOX,{5}},{Opcode::STR,{0,0}},{Opcode::LDI,{5,1}},{Opcode::RET,{}}};reject([&]{verify(leak);});
        const auto reg=parsed(R"(.features 3 0
.sig 0 1 5
.func 0 0 0
.block 0
 REG.ENTER 1
 ALLOCA 5 1
 LDI 5 42
 P.STR 5
 REG.LEAVE 1
 LDI 5 42
 RET
.end
)");
        check(scalar_run(reg)==42,"region stack allocation");
        auto reg_with_nop=reg;
        auto& reg_code=reg_with_nop.functions[0].blocks[0].code;
        reg_code.insert(reg_code.begin(),{Opcode::NOP,{}});
        check(optimize(reg_with_nop)==reg,"optimizer preserves region allocation after shifting its instruction");
        auto stale=reg;stale.functions[0].blocks[0].code.erase(stale.functions[0].blocks[0].code.begin()+2,stale.functions[0].blocks[0].code.begin()+4);reject([&]{verify(stale);});
        const auto regown=parsed(R"(.features 3 0
.type own 5
.sig 0 1 5
.func 0 0 0
.block 0
 REG.ENTER 1
 ALLOCA 9 1
 BINIT 1
 LDI 5 7
 BOX 5
 RINIT 9
 BEND
 REG.LEAVE 1
 LDI 5 42
 RET
.end
)");
        check(scalar_run(regown)==42,"scoped owned drop");
        const auto slice=parsed(R"(.features 3 0
.type builder 5
.type buffer 5
.sig 0 1 5
.func 0 0 2 10 5
.block 0
 LDI 8 2
 BUF.NEW 5
 LDI 5 11
 BUF.PUT 5
 LDI 5 42
 BUF.PUT 5
 BUF.SEAL 5
 STR 0 0
 LDA 0 0
 BUF.BORROW 1 0
 LDI 8 1
 SLICE.SPLITMUT 5
 LDI 8 0
 SLICE.GET 5
 STR 0 1
 SLICE.JOIN 5
 SLICE.END
 TAK 0 0
 DROP 10
 LOD 0 1
 RET
.end
)");
        check(scalar_run(slice)==42,"bounded fat slice split/join");
        const auto recursive=parsed(R"(.features 3 0
.type sum 2 0 2 5 10
.type own 9
.sig 0 1 5
.func 0 0 0
.case 2 1 2
.block 0
 LDI 5 42
 ADT.NEW 9 0
 BOX 9
 ADT.NEW 9 1
 ADT.SWITCH 9 0
.block 1 9:0
 ADT.UNPACK 9 0
 LDI 5 0
 RET
.block 1 9:1
 ADT.UNPACK 9 1
 DROP 10
 RET
.end
)");
        check(scalar_run(recursive)==42&&decode(encode(recursive))==recursive,"recursive ADT");
        auto badtype=recursive;badtype.types[9].variants[1][1]=9;reject([&]{verify(badtype);});
        auto wrongtag=recursive;wrongtag.functions[0].blocks[2].code[0].args[1]=0;reject([&]{verify(wrongtag);});
        const auto closure=parsed(R"(.features 7 0
.type fnmut 1
.sig 0 1 5
.sig 0 1 5
.func 0 0 1 9
.block 0
 LDI 5 40
 CLNEW.HEAP 1 1 1
 STR 0 0
 LDA 0 0
 BRM 0
 CALC.M 1
 POP
 CALC.M 1
 SWAP
 BEND
 TAK 0 0
 DROP 9
 RET
.end
.func 1 1 5 0
.block 0
 UPLOD 0
 INC 5 0
 DUP
 UPREPL 0
 POP
 RET
.end
)");
        check(scalar_run(closure)==42&&assemble(disassemble(closure))==closure,"mutable captured environment");
        auto wrongclosure=closure;wrongclosure.functions[0].blocks[0].code[4].op=Opcode::BRS;reject([&]{verify(wrongclosure);});
        const auto async=parsed(R"(.features 15 0
.type future 5
.sig 0 1 5
.async 0 0 2 9 5
.resume 0 1
.block 0
 LDI 5 40
 FRAME.STR 1
 A.NEW 1
 AWAIT 0 1 0
.block 1 5
 FRAME.LOD 1
 ADD 5 0
 A.RET
.end
.async 0 0 0
.resume - 1
.block 0
 TASK.YIELD 0
.block 0
 LDI 5 2
 A.RET
.end
)");
        check(scalar_run(async)==42&&decode(encode(async))==async&&assemble(disassemble(async))==async,"stackless await/yield");
        reject([&]{Interpreter(async,Limits{3}).run();});
        auto badresume=async;badresume.functions[0].resumes[0].pending=1;reject([&]{verify(badresume);});
        auto badstack=async;badstack.functions[0].blocks[0].code.insert(badstack.functions[0].blocks[0].code.end()-1,{Opcode::LDI,{5,1}});reject([&]{verify(badstack);});
        const auto timer=parsed(R"(.features 15 0
.type record 0
.type future 9
.sig 0 1 5
.async 0 0 1 10
.resume 0 1
.block 0
 LDI 8 100
 TIMER.NEW 0
 AWAIT 0 1 0
.block 1 9
 DROP 9
 LDI 5 42
 A.RET
.end
)");
        auto timed=Interpreter(timer).run();check(timed.virtual_time==100&&timed.results[0].bits==42,"virtual monotonic timer");
        const auto channel=parsed(R"(.features 31 0
.type tx 5
.type rx 5
.type sum 3 0 1 5 1 5
.type sum 3 1 5 0 0
.sig 0 1 5
.func 0 0 1 10
.case 3 1 2 3
.block 0
 LDI 6 1
 CHAN.NEW 5
 STR 0 0
 LDI 5 42
 CHAN.TRY_SEND
 DROP 11
 CHAN.CLOSE_TX
 TAK 0 0
 CHAN.TRY_RECV
 ADT.SWITCH 12 0
.block 2 10 12:0
 ADT.UNPACK 12 0
 SWAP
 CHAN.CLOSE_RX
 RET
.block 2 10 12:1
 ADT.UNPACK 12 1
 CHAN.CLOSE_RX
 LDI 5 -1
 RET
.block 2 10 12:2
 ADT.UNPACK 12 2
 CHAN.CLOSE_RX
 LDI 5 -2
 RET
.end
)");
        check(scalar_run(channel)==42&&decode(encode(channel))==channel,"FIFO drains after last sender closes");
        auto zero=channel;zero.functions[0].blocks[0].code[0].args[1]=0;
        check(scalar_run(zero)==(Word{0xfffffffe}),"zero capacity without offers does not commit");
        const auto set=parsed(R"(.type set64
.sig 0 1 0
.func 0 0 0
.block 0
 LDI 2 2
 LDI 2 5
 S.RANGE 9
 LDI 2 63
 S.ADD 9
 LDI 2 63
 S.MEM 9
 RET
.end
)");
        check(scalar_run(set)==1&&decode(encode(set))==set,"Pascal fixed ordinal set");
        auto badset=set;badset.functions[0].blocks[0].code[3].args[1]=64;reject([&]{Interpreter(badset).run();});
        auto rx=ByteRegex::compile("^[a-z_][a-z0-9_]*$");
        check(rx.find("hello_8")==ByteRegex::Match{0,7}&&!rx.find("9hello"),"bounded regular-language match");
        check(ByteRegex::compile("a(b|c)+").find("xxabcbzzz")==ByteRegex::Match{2,6},"Thompson leftmost-longest search");
        check(ByteRegex::compile("a*").find("bbb")==ByteRegex::Match{0,0},"empty regex match");
        reject([]{ByteRegex::compile("(a)\\1");});
        reject([]{ByteRegex::compile("a**");});
        reject([]{ByteRegex::compile("[z-a]");});
        reject([]{ByteRegex::compile("(a|aa)*b").find(std::string(200,'a'),100);});
        CommandTemplate cmd{"wc",{std::string("-l"),ArgumentSlot{0}},1};
        auto plan=cmd.bind({"a; $(echo bad) *"});
        check(plan.argv.size()==2&&plan.argv[1]=="a; $(echo bad) *","shell interpolation remains literal argv");
        reject([&]{cmd.bind({std::string("a\0b",3)});});
        const auto tailcall=parsed(R"(.sig 1 5 1 5
.sig 0 1 5
.func 1 0 0
.block 0
 LDI 5 1000
 CAL 1 0
 RET
.end
.func 0 0 0
.block 0
 LOD 0 0
 LDI 5 0
 CMP 5 0
 FJP 1 2
.block 0
 LOD 0 0
 DEC 5 0
 TAL 1 0
.block 0
 LDI 5 42
 RET
.end
)");
        check(scalar_run(tailcall,Limits{20000,1000,2,64})==42,"bounded stack tail call");
        const auto once=parsed(R"(.features 7 0
.type own 5
.type closure 1
.sig 0 1 5
.func 0 0 0
.block 0
 LDI 5 42
 BOX 5
 CLNEW.HEAP 1 1 2
 CALC.O 0
 RET
.end
.func 0 1 9 0
.block 0
 UPTAK 0
 UNBOX 5
 RET
.end
)");
        check(scalar_run(once)==42,"FnOnce moves owned capture");
        auto doublecall=once;doublecall.functions[0].blocks[0].code.insert(doublecall.functions[0].blocks[0].code.begin()+3,{Opcode::DUP,{}});
        reject([&]{verify(doublecall);});
        auto fn=parsed(R"(.sig 1 5 1 5
.func 0 0 0
.block 0
 LOD 0 0
 LDI 5 0
 ADD 5 1
 RET
.end
)");
        auto c=normalize_pure(fn,0);check(ds::normalize::replay(c)&&!c.steps.empty(),"replayed Dynamo proof");
        c.output="(Const 32 7)";check(!ds::normalize::replay(c),"tampered certificate");
        reject([&]{lift_pure(arithmetic,0);});
        // Fuzz a valid framing and malformed files; acceptance must round-trip canonically.
        std::mt19937 gen(0x5038);
        for(unsigned j=0;j<3000;++j) {
            auto b=wire;b[gen()%b.size()]^=static_cast<std::uint8_t>(gen());
            try{auto x=decode(b);check(encode(x)==b,"canonical decoder accepted noncanonical bytes");}
            catch(const Error&){++checks;}
        }
        // Unimplemented opcodes are round-trippable structurally, never executable.
        auto unknown=wrapped("LDI 5 42\nRET");unknown.required=33793;
        check(decode(encode(unknown))==unknown,"structural advanced profile roundtrip");reject([&]{verify(unknown);});
        std::cout<<"checks="<<checks<<" supported_opcodes="<<std::count_if(isa.begin(),isa.end(),[](auto i){return implemented(i.code);})<<'\n';
        return 0;
    } catch(const std::exception& e){std::cerr<<"test failed: "<<e.what()<<" after "<<checks<<" checks\n";return 1;}
}
