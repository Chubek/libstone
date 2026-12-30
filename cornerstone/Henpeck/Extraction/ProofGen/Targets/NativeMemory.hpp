#pragma once
#include "../Wire.hpp"
#include "MLVM.hpp"
#include <array>

namespace Henpeck::proofgen::native_memory {
namespace p=Firestone::proof;
// Ordered, straight-line effects over one caller-owned region of aligned
// uint64_t cells. The region may have any admitted length. Repeated accesses
// to the same offset alias exactly. This is intentionally a separate effect
// calculus: pure HPIR rewrites must not erase or duplicate these accesses.
enum class Op { Immediate, Move, Load, Store, Add, Sub, Mul, And, Or, Xor, Shl, Shr };
struct Instruction {
    Op op;
    unsigned dst=0,src=0;
    std::uint64_t immediate=0;
};
struct Program {std::size_t cells;std::vector<Instruction> instructions;unsigned result=0;};
struct Access {bool write;std::size_t cell;p::Term value;};
struct Model {std::vector<p::Term> cells;std::vector<Access> trace;p::Term result;};
struct Artifact {std::string code,evidence;};
inline constexpr std::string_view contract="System V AMD64: uint64_t entry(uint64_t *cells). Exclusive, valid, aligned, readable/writable region of the declared length, disjoint from code and return stack. Symbolically checked return word, final region and ordered word read/write trace. Volatile registers and flags unobserved; no MMIO, races, calls, arbitrary pointers or control flow.";
namespace detail {
inline constexpr std::array<unsigned,4> regs{{0,1,2,6}}; // rax, rcx, rdx, rsi
inline p::Term constant(std::uint64_t x){return p::Term::number(Integer(std::to_string(x)),word_target::x86::word());}
class State {
    Budget budget_;
    std::array<std::optional<p::Term>,4> r_{};
    std::vector<p::Term> mem_;
    std::vector<Access> trace_;
public:
    State(std::size_t cells,Limits l):budget_(l){
        bounded(cells>0&&cells<=l.nodes&&cells<=std::numeric_limits<std::int32_t>::max()/8u,"memory region size limit");
        for(std::size_t i=0;i<cells;++i){budget_.tick();mem_.push_back(p::Term::free("mem"+std::to_string(i),word_target::x86::word()));}
    }
    void tick(){budget_.tick();}
    const p::Term& reg(unsigned i)const{require(i<r_.size()&&r_[i].has_value(),"uninitialized or invalid memory register");return *r_[i];}
    void set(unsigned i,p::Term value){
        require(i<r_.size(),"invalid memory register");budget_.tick();budget_.depth(value.depth());
        bounded(value.key().size()<=budget_.limits().bytes,"symbolic memory term byte limit");r_[i]=std::move(value);
    }
    p::Term read(std::size_t cell){
        require(cell<mem_.size(),"memory read outside region");budget_.tick();
        bounded(trace_.size()<budget_.limits().nodes,"memory trace limit");
        auto value=mem_[cell];trace_.push_back({false,cell,value});return value;
    }
    void write(std::size_t cell,p::Term value){
        require(cell<mem_.size(),"memory write outside region");budget_.tick();
        bounded(trace_.size()<budget_.limits().nodes,"memory trace limit");
        mem_[cell]=value;trace_.push_back({true,cell,std::move(value)});
    }
    Model finish(unsigned result){auto value=reg(result);return {std::move(mem_),std::move(trace_),std::move(value)};}
};
inline p::Op binary(Op o){
    switch(o){case Op::Add:return p::Op::Add;case Op::Sub:return p::Op::Sub;case Op::Mul:return p::Op::Mul;
        case Op::And:return p::Op::BvAnd;case Op::Or:return p::Op::BvOr;case Op::Xor:return p::Op::BvXor;
        case Op::Shl:return p::Op::BvShl;case Op::Shr:return p::Op::BvLShr;default:throw Error("not a memory arithmetic instruction");}
}
inline Model source(const Program& program,Limits l){
    State state(program.cells,l);bounded(program.instructions.size()<=l.nodes,"memory instruction count limit");
    for(const auto& in:program.instructions){
        state.tick();require(in.dst<regs.size()&&in.src<regs.size(),"invalid memory register");
        switch(in.op){
        case Op::Immediate:require(in.src==0,"noncanonical immediate");state.set(in.dst,constant(in.immediate));break;
        case Op::Move:require(in.immediate==0,"noncanonical move");state.set(in.dst,state.reg(in.src));break;
        case Op::Load:require(in.src==0&&in.immediate<program.cells,"bad load offset");state.set(in.dst,state.read(static_cast<std::size_t>(in.immediate)));break;
        case Op::Store:require(in.dst==0&&in.immediate<program.cells,"bad store offset");state.write(static_cast<std::size_t>(in.immediate),state.reg(in.src));break;
        case Op::Shl:case Op::Shr:
            require(in.src==0&&in.immediate<64,"invalid literal memory shift");state.set(in.dst,p::binary(binary(in.op),state.reg(in.dst),constant(in.immediate)));break;
        default:require(in.immediate==0,"noncanonical arithmetic");state.set(in.dst,p::binary(binary(in.op),state.reg(in.dst),state.reg(in.src)));break;
        }
    }
    return state.finish(program.result);
}
inline void put(std::string& code,unsigned v,Limits l){bounded(code.size()<l.bytes,"native memory code byte limit");code.push_back(static_cast<char>(v));}
inline void little(std::string& code,std::uint64_t value,unsigned n,Limits l){for(unsigned i=0;i<n;++i){put(code,static_cast<unsigned>(value&255),l);value>>=8;}}
inline std::string machine(const Program& program,Limits l){
    (void)source(program,l);std::string out;
    auto byte=[&](unsigned x){put(out,x,l);};
    for(const auto& in:program.instructions){
        auto d=regs.at(in.dst),s=regs.at(in.src);byte(0x48);
        switch(in.op){
        case Op::Immediate:byte(0xb8+d);little(out,in.immediate,8,l);break;
        case Op::Move:byte(0x89);byte(0xc0|(s<<3)|d);break;
        case Op::Load:byte(0x8b);byte(0x87|(d<<3));little(out,in.immediate*8,4,l);break;
        case Op::Store:byte(0x89);byte(0x87|(s<<3));little(out,in.immediate*8,4,l);break;
        case Op::Mul:byte(0x0f);byte(0xaf);byte(0xc0|(d<<3)|s);break;
        case Op::Shl:case Op::Shr:byte(0xc1);byte((in.op==Op::Shl?0xe0:0xe8)|d);byte(static_cast<unsigned>(in.immediate));break;
        default:{unsigned opcode=0;switch(in.op){case Op::Add:opcode=0x01;break;case Op::Sub:opcode=0x29;break;
            case Op::And:opcode=0x21;break;case Op::Or:opcode=0x09;break;case Op::Xor:opcode=0x31;break;default:throw Error("native memory opcode");}
            byte(opcode);byte(0xc0|(s<<3)|d);break;}
        }
    }
    if(program.result!=0){byte(0x48);byte(0x89);byte(0xc0|(regs.at(program.result)<<3));}
    byte(0xc3);return out;
}
// Independent decoder. It has no access to the source instruction stream,
// register mapping decisions, or code generator. Unrecognized bytes and any
// address mode except [rdi + nonnegative aligned disp32] fail closed.
class Decoder {
    std::string_view code_;
    std::size_t at_=0;
    State state_;
    Budget budget_;
    unsigned byte(){budget_.tick();require(at_<code_.size(),"truncated native memory instruction");return static_cast<unsigned char>(code_[at_++]);}
    std::uint64_t little(unsigned n){std::uint64_t value=0;for(unsigned i=0;i<n;++i)value|=std::uint64_t(byte())<<(i*8);return value;}
    static unsigned reg(unsigned x){switch(x){case 0:return 0;case 1:return 1;case 2:return 2;case 6:return 3;default:throw Error("forbidden native memory register");}}
    std::size_t cell(){auto off=little(4);require(off<=std::numeric_limits<std::int32_t>::max()&&off%8==0,"invalid native memory displacement");return static_cast<std::size_t>(off/8);}
public:
    Decoder(std::string_view code,std::size_t cells,Limits l):code_(code),state_(cells,l),budget_(l){bounded(code.size()<=l.bytes,"native memory code byte limit");}
    Model run(){
        for(;;){
            state_.tick();auto prefix=byte();
            if(prefix==0xc3){require(at_==code_.size(),"trailing native memory code");return state_.finish(0);}
            require(prefix==0x48,"native memory instruction requires REX.W");auto op=byte();
            if(op>=0xb8&&op<=0xbf){auto d=reg(op-0xb8);state_.set(d,constant(little(8)));continue;}
            if(op==0x0f){require(byte()==0xaf,"unsupported native memory extended opcode");auto m=byte();require((m&0xc0)==0xc0,"IMUL must be register-only");auto d=reg((m>>3)&7),s=reg(m&7);state_.set(d,p::binary(p::Op::Mul,state_.reg(d),state_.reg(s)));continue;}
            auto m=byte();
            if(op==0xc1){auto ext=(m>>3)&7;require((m&0xc0)==0xc0&&(ext==4||ext==5),"unsupported native memory shift");auto d=reg(m&7),count=byte();require(count<64,"masked native shift not admitted");state_.set(d,p::binary(ext==4?p::Op::BvShl:p::Op::BvLShr,state_.reg(d),constant(count)));continue;}
            if((m&0xc0)!=0xc0){
                require((m&0xc7)==0x87&&(op==0x8b||op==0x89),"forbidden native memory addressing mode");
                auto r=reg((m>>3)&7);auto index=cell();
                if(op==0x8b)state_.set(r,state_.read(index));else state_.write(index,state_.reg(r));continue;
            }
            auto d=reg(m&7),s=reg((m>>3)&7);
            if(op==0x89){state_.set(d,state_.reg(s));continue;}
            p::Op arith;
            switch(op){case 0x01:arith=p::Op::Add;break;case 0x29:arith=p::Op::Sub;break;case 0x21:arith=p::Op::BvAnd;break;
                case 0x09:arith=p::Op::BvOr;break;case 0x31:arith=p::Op::BvXor;break;default:throw Error("unsupported native memory opcode");}
            state_.set(d,p::binary(arith,state_.reg(d),state_.reg(s)));
        }
    }
};
inline std::vector<std::pair<p::Term,p::Term>> obligations(const Model& src,const Model& native,Limits l){
    require(src.cells.size()==native.cells.size()&&src.trace.size()==native.trace.size(),"memory effect shape mismatch");
    bounded(src.cells.size()+src.trace.size()+1<=l.nodes,"memory proof count limit");
    std::vector<std::pair<p::Term,p::Term>> out{{src.result,native.result}};
    for(std::size_t i=0;i<src.cells.size();++i)out.emplace_back(src.cells[i],native.cells[i]);
    for(std::size_t i=0;i<src.trace.size();++i){auto& a=src.trace[i];auto& b=native.trace[i];
        require(a.cell==b.cell&&a.write==b.write,"memory trace order/address mismatch");out.emplace_back(a.value,b.value);}
    return out;
}
}
inline Model model(const Program& p,Limits l={}){return detail::source(p,l);}
inline Model decode_machine(std::string_view code,std::size_t cells,Limits l={}){return detail::Decoder(code,cells,l).run();}
inline std::string serialize(const Program& p,Limits l={}){
    (void)model(p,l);wire_detail::Writer w("HPMEM1;",l);w.count(p.cells);w.count(p.result);w.count(p.instructions.size());
    for(auto& i:p.instructions){w.count(static_cast<unsigned>(i.op));w.count(i.dst);w.count(i.src);w.field(std::to_string(i.immediate));}return w.take();
}
inline Program deserialize(std::string_view source,Limits l={}){
    wire_detail::Reader r(source,"HPMEM1;",l);Program p{r.count(l.nodes),{},static_cast<unsigned>(r.count(3))};auto n=r.count(l.nodes);
    for(std::size_t i=0;i<n;++i){r.node(0);Instruction x{static_cast<Op>(r.count(static_cast<unsigned>(Op::Shr))),static_cast<unsigned>(r.count(3)),static_cast<unsigned>(r.count(3)),0};
        auto value=r.field();auto num=literal(value,bv64_type(),l);for(unsigned j=0;j<64;++j)if(num.test_bit(j))x.immediate|=std::uint64_t(1)<<j;p.instructions.push_back(x);}
    r.end();require(serialize(p,l)==source,"noncanonical memory IR");return p;
}
inline Artifact emit(const Program& source,Limits l={}){
    auto code=detail::machine(source,l);auto pairs=detail::obligations(model(source,l),decode_machine(code,source.cells,l),l);
    wire_detail::Writer w("HPMN1;",l);w.field(serialize(source,l));w.field(code);w.count(pairs.size());
    auto per=l;per.steps/=pairs.size();p::Theory theory;
    for(const auto& [a,b]:pairs){auto cert=p::certificate(theory,{{p::Rule::Convert,{}, {a,b}}},0,{{},p::equal(a,b)},per);
        require(p::Kernel().check(theory,cert,{},per).diagnostic.status==p::Status::Checked,"native memory proof failed");w.field(p::serialize(cert,per));}
    return {std::move(code),w.take()};
}
inline bool replay(const Program& source,const Artifact& artifact,Limits l={}){
    try{
        auto pairs=detail::obligations(model(source,l),decode_machine(artifact.code,source.cells,l),l);
        wire_detail::Reader r(artifact.evidence,"HPMN1;",l);require(r.field()==serialize(source,l)&&r.field()==artifact.code,"native memory artifact is not pinned");
        require(r.count(l.nodes)==pairs.size(),"native memory proof count mismatch");auto per=l;per.steps/=pairs.size();p::Theory theory;
        for(const auto& [a,b]:pairs){auto bytes=r.field();auto cert=p::deserialize(bytes,per);
            require(cert.claim==p::Judgment{{},p::equal(a,b)}&&p::serialize(cert,per)==bytes,"native memory proof claim mismatch");
            require(p::Kernel().check(theory,cert,{},per).diagnostic.status==p::Status::Checked,"native memory proof rejected");}
        r.end();return true;
    }catch(const std::exception&){return false;}
}
}
