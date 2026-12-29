#pragma once
#include "GeneralWire.hpp"
#include <array>
namespace henpeck::algorithms::synthesis::general::x86 {
// Verified profile: SysV x86-64 word functions, up to six 64-bit arguments.
// All instructions are register-only, and the final instruction is RET.
// The decoder is a separate symbolic interpreter of the accepted byte
// encodings; it never trusts emitter metadata or executes unverified bytes.
using Bytes=std::vector<std::uint8_t>;
inline constexpr std::array<unsigned,6> argument_registers{{7,6,2,1,8,9}};
inline constexpr std::array<unsigned,9> volatile_registers{{0,10,11,7,6,2,1,8,9}};
inline p::Type word(){return p::Type::bits(64);}
inline void validate_formals(const std::vector<p::Term>& formals){
    p::require(formals.size()<=argument_registers.size(),"x86 argument count limit");
    std::set<std::string> names;
    for(const auto& f:formals)p::require(f.type()==word()&&f.op()==p::Op::Free&&!f.contains_local()&&names.insert(f.symbol()).second,
                                         "x86 formals must be distinct BV64 variables");
}
inline bool writable(unsigned reg,std::size_t arity){
    return std::find(volatile_registers.begin(),volatile_registers.end(),reg)!=volatile_registers.end()&&
           std::find(argument_registers.begin(),argument_registers.begin()+static_cast<std::ptrdiff_t>(arity),reg)==
               argument_registers.begin()+static_cast<std::ptrdiff_t>(arity);
}
class Encoder {
    const std::vector<p::Term>& formals_;
    p::Budget& b_;
    Bytes bytes_;
    std::array<bool,16> used_{};
    void byte(unsigned v){
        b_.tick();p::bounded(bytes_.size()<b_.limits().bytes,"x86 byte limit");
        p::require(v<=255,"invalid encoder byte");bytes_.push_back(static_cast<std::uint8_t>(v));
    }
    void rex(unsigned r,unsigned rm){byte(0x48|((r>>3)<<2)|(rm>>3));}
    void modrm(unsigned r,unsigned rm){byte(0xc0|((r&7)<<3)|(rm&7));}
    void mov(unsigned dst,unsigned src){rex(src,dst);byte(0x89);modrm(src,dst);}
    unsigned allocate(){
        for(auto r:volatile_registers)if(writable(r,formals_.size())&&!used_[r]){used_[r]=true;return r;}
        throw p::Error("x86 scratch register pressure",p::Status::Unknown);
    }
    void immediate(unsigned dst,p::Integer x){
        rex(0,dst);byte(0xb8|(dst&7));
        for(std::size_t j=0;j<8;++j){byte(static_cast<unsigned>((x%p::Integer(256)).to_int64()));x=x/p::Integer(256);}
    }
    std::size_t pressure(const p::Term& x){
        b_.tick();
        if(x.args().empty())return 1;
        if(x.args().size()==1)return pressure(x.args()[0]);
        if(x.op()==p::Op::BvShl||x.op()==p::Op::BvLShr)return pressure(x.args()[0]);
        p::require(x.args().size()==2,"unsupported x86 arity");
        auto a=pressure(x.args()[0]),c=pressure(x.args()[1]);return a==c?a+1:std::max(a,c);
    }
    unsigned emit(const p::Term& x){
        b_.tick();b_.depth(x.depth());p::require(x.type()==word(),"x86 requires BV64 expression");
        if(x.op()==p::Op::Number){auto dst=allocate();immediate(dst,p::Integer(x.symbol()));return dst;}
        if(x.op()==p::Op::Free){
            auto it=std::find(formals_.begin(),formals_.end(),x);p::require(it!=formals_.end(),"undeclared x86 input");
            auto dst=allocate();mov(dst,argument_registers[static_cast<std::size_t>(it-formals_.begin())]);return dst;
        }
        if(x.op()==p::Op::Neg||x.op()==p::Op::BvNot){
            auto dst=emit(x.args()[0]);rex(0,dst);byte(0xf7);modrm(x.op()==p::Op::Neg?3:2,dst);return dst;
        }
        if(x.op()==p::Op::BvShl||x.op()==p::Op::BvLShr){
            const auto& count=x.args()[1];
            p::require(count.op()==p::Op::Number,"x86 shift requires literal count");
            auto n=p::Integer(count.symbol());p::require(n<p::Integer(64),"x86 shift count exceeds unmasked semantic range");
            auto dst=emit(x.args()[0]);rex(0,dst);byte(0xc1);modrm(x.op()==p::Op::BvShl?4:5,dst);
            byte(static_cast<unsigned>(n.to_int64()));return dst;
        }
        unsigned opcode=0;
        switch(x.op()){
        case p::Op::Add:opcode=0x01;break;
        case p::Op::Sub:opcode=0x29;break;
        case p::Op::BvAnd:opcode=0x21;break;
        case p::Op::BvOr:opcode=0x09;break;
        case p::Op::BvXor:opcode=0x31;break;
        case p::Op::Mul:opcode=0x0f;break;
        default:throw p::Error("unsupported x86 expression operator");
        }
        unsigned a=0,c=0;
        // Sethi-Ullman allocation, preserving operand order in the emitted operation.
        if(pressure(x.args()[0])>=pressure(x.args()[1])){a=emit(x.args()[0]);c=emit(x.args()[1]);}
        else {c=emit(x.args()[1]);a=emit(x.args()[0]);}
        if(opcode==0x0f){rex(a,c);byte(0x0f);byte(0xaf);modrm(a,c);}
        else {rex(c,a);byte(opcode);modrm(c,a);}
        used_[c]=false;return a;
    }
public:
    Encoder(const std::vector<p::Term>& formals,p::Budget& b):formals_(formals),b_(b){validate_formals(formals);}
    Bytes encode(const p::Term& body){
        auto result=emit(body);if(result!=0)mov(0,result);byte(0xc3);return std::move(bytes_);
    }
};
inline p::Term decode(const Bytes& bytes,const std::vector<p::Term>& formals,p::Budget& b){
    validate_formals(formals);p::bounded(bytes.size()<=b.limits().bytes,"machine byte limit");
    std::array<std::optional<p::Term>,16> regs;
    for(std::size_t j=0;j<formals.size();++j)regs[argument_registers[j]]=formals[j];
    std::size_t at=0;
    auto read=[&](){b.tick();p::require(at<bytes.size(),"truncated x86 instruction");return static_cast<unsigned>(bytes[at++]);};
    auto get=[&](unsigned reg)->p::Term{p::require(reg<regs.size()&&regs[reg].has_value(),"read of uninitialized or forbidden register");return *regs[reg];};
    auto set=[&](unsigned reg,p::Term value){
        p::require(writable(reg,formals.size()),"write to non-scratch register");
        b.depth(value.depth());regs[reg]=std::move(value);
    };
    while(at<bytes.size()){
        auto prefix=read();
        if(prefix==0xc3){p::require(at==bytes.size(),"trailing bytes after return");return get(0);}
        // Exact REX.W, optional R/B extension, no X or extra prefixes.
        p::require(prefix==0x48||prefix==0x49||prefix==0x4c||prefix==0x4d,"unsupported x86 prefix");
        const auto r_ext=(prefix&4)?8u:0u,b_ext=(prefix&1)?8u:0u;
        auto op=read();
        if(op>=0xb8&&op<=0xbf){
            p::require(r_ext==0,"noncanonical immediate prefix");
            p::Integer value(0);for(std::size_t j=0;j<8;++j)value+=p::Integer(static_cast<std::int64_t>(read()))<<(8*j);
            set((op&7)+b_ext,p::Term::number(value,word()));continue;
        }
        if(op==0x0f){p::require(read()==0xaf,"unsupported x86 extended opcode");op=0xaf;}
        else p::require(op==0x89||op==0x01||op==0x29||op==0x21||op==0x09||op==0x31||op==0xf7||op==0xc1,"unsupported x86 opcode");
        auto mod=read();p::require((mod&0xc0)==0xc0,"x86 memory operands forbidden");
        const auto r=((mod>>3)&7)+r_ext,rm=(mod&7)+b_ext;
        switch(op){
        case 0x89:set(rm,get(r));break;
        case 0x01:set(rm,p::binary(p::Op::Add,get(rm),get(r)));break;
        case 0x29:set(rm,p::binary(p::Op::Sub,get(rm),get(r)));break;
        case 0x21:set(rm,p::binary(p::Op::BvAnd,get(rm),get(r)));break;
        case 0x09:set(rm,p::binary(p::Op::BvOr,get(rm),get(r)));break;
        case 0x31:set(rm,p::binary(p::Op::BvXor,get(rm),get(r)));break;
        case 0xaf:set(r,p::binary(p::Op::Mul,get(r),get(rm)));break;
        case 0xf7:
            p::require(r_ext==0&&(r==2||r==3),"unsupported x86 unary opcode");
            set(rm,p::unary(r==2?p::Op::BvNot:p::Op::Neg,get(rm)));break;
        case 0xc1:{
            p::require(r_ext==0&&(r==4||r==5),"unsupported x86 shift mode");
            auto n=read();p::require(n<64,"masked shift count outside checked semantics");
            set(rm,p::binary(r==4?p::Op::BvShl:p::Op::BvLShr,get(rm),p::Term::number(p::Integer(n),word())));
            break;
        }
        default:throw p::Error("unsupported x86 opcode");
        }
    }
    throw p::Error("missing machine return");
}
inline bool encodable(const p::Theory& theory,const p::Term& body,const std::vector<p::Term>& formals,p::Budget& b){
    try{
        theory.validate(body,b);validate_formals(formals);free_in(body,std::set<p::Term>(formals.begin(),formals.end()),b);
        auto normal=p::normalize(theory,body,b);
        auto bytes=Encoder(formals,b).encode(normal);
        return decode(bytes,formals,b)==normal;
    }catch(const p::Error& e){
        if(e.status()==p::Status::Error||e.status()==p::Status::Unknown)return false;
        throw;
    }
}
struct Artifact {Bytes code;p::Certificate equality;};
inline Artifact compile(const p::Theory& theory,const p::Term& body,const std::vector<p::Term>& formals,
                        const p::Policy& policy={},p::Limits limits={}){
    p::Budget b(limits);theory.validate(body,b);validate_formals(formals);
    free_in(body,std::set<p::Term>(formals.begin(),formals.end()),b);
    auto normal=p::normalize(theory,body,b);
    auto bytes=Encoder(formals,b).encode(normal);
    auto decoded=decode(bytes,formals,b);
    p::Judgment goal{{},p::equal(body,decoded)};
    auto local=limits;local.steps-=b.used();
    auto proof=p::certificate(theory,{{p::Rule::Convert,{}, {body,decoded}}},0,goal,local);
    auto result=p::Kernel().check(theory,proof,policy,local);
    if(!result)throw p::Error(result.diagnostic.message,result.diagnostic.status);
    return {std::move(bytes),std::move(proof)};
}
inline p::Diagnostic verify_bytes(const p::Theory& theory,const p::Term& body,const std::vector<p::Term>& formals,
                                  const Artifact& artifact,const p::Policy& policy={},p::Limits limits={}){
    try{
        p::Budget b(limits);theory.validate(body,b);validate_formals(formals);
        free_in(body,std::set<p::Term>(formals.begin(),formals.end()),b);
        auto model=decode(artifact.code,formals,b);
        p::Judgment goal{{},p::equal(body,model)};
        p::require(artifact.equality.claim==goal,"machine equality claim mismatch");
        limits.steps-=b.used();return p::Kernel().check(theory,artifact.equality,policy,limits).diagnostic;
    }catch(const p::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {p::Status::ResourceLimit,"allocation failure",{}};}
}
inline bool verify_synthesized(const Plan& plan,const Problem& problem,const Candidate& candidate,
                               const p::Certificate& proof,const std::vector<Artifact>& artifacts,
                               const p::Policy& policy={},p::Limits limits={}){
    if(artifacts.size()!=candidate.size()||!general::verify(plan,problem,candidate,proof,policy,limits))return false;
    for(std::size_t j=0;j<candidate.size();++j){
        auto verdict=verify_bytes(plan.theory(),candidate[j],plan.domain().targets[j].formals,artifacts[j],policy,limits);
        if(verdict.status!=p::Status::Checked&&verdict.status!=p::Status::AxiomDependent)return false;
    }
    return true;
}
inline std::string serialize(const Artifact& artifact,p::Limits limits={}){
    std::string out="HXM1;";
    p::bounded(artifact.code.size()<=limits.bytes,"machine byte limit");
    std::string bytes(artifact.code.begin(),artifact.code.end());p::field(out,bytes);
    p::field(out,p::serialize(artifact.equality,limits));p::wire::check_size(out,limits);return out;
}
inline Artifact deserialize(std::string_view input,p::Limits limits={}){
    p::bounded(input.size()<=limits.bytes,"machine artifact limit");
    p::require(input.substr(0,5)=="HXM1;","invalid machine artifact magic");
    p::Budget b(limits);p::wire::Reader r(input.substr(5),b);auto bytes=r.take();
    Bytes code(bytes.begin(),bytes.end());auto proof=p::deserialize(r.take(),limits);r.end();
    return {std::move(code),std::move(proof)};
}
}
