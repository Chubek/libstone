#pragma once
#include "verify.hpp"
#include <array>
#include <span>

namespace p8code {
using Bytes=std::vector<std::uint8_t>;
inline void put_fixed(Bytes& out,Word n,unsigned width) {
    for(unsigned i=0;i<width;++i)out.push_back(static_cast<std::uint8_t>(n>>(i*8)));
}
inline void put_u(Bytes& out,Word n) {
    do {auto b=static_cast<std::uint8_t>(n&127);n>>=7;out.push_back(b|(n?128:0));} while(n);
}
inline void put_s(Bytes& out,std::int64_t n) {
    for(;;) {
        auto b=static_cast<std::uint8_t>(n&127);n>>=7;
        bool more=!((n==0&&!(b&64))||(n==-1&&(b&64)));
        out.push_back(b|(more?128:0));if(!more)return;
    }
}
class Reader {
    std::span<const std::uint8_t> bytes_;
    std::size_t pos_=0;
public:
    explicit Reader(std::span<const std::uint8_t> b):bytes_(b){}
    std::size_t remaining()const{return bytes_.size()-pos_;}
    std::uint8_t byte(){require(remaining()!=0,"truncated object");return bytes_[pos_++];}
    Word fixed(unsigned n){Word r=0;for(unsigned i=0;i<n;++i)r|=Word{byte()}<<(i*8);return r;}
    std::span<const std::uint8_t> take(std::size_t n) {
        require(n<=remaining(),"truncated section");auto r=bytes_.subspan(pos_,n);pos_+=n;return r;
    }
    void end()const{require(remaining()==0,"trailing section bytes");}
    Word u() {
        Word r=0;auto begin=pos_;
        for(unsigned i=0;i<10;++i) {
            auto b=byte();require(i!=9 || b<=1,"ULEB overflow");
            r|=Word{b&127u}<<(i*7);
            if(!(b&128)) {
                Bytes canon;put_u(canon,r);
                auto wire=bytes_.subspan(begin,pos_-begin);
                require(std::equal(canon.begin(),canon.end(),wire.begin(),wire.end()),"noncanonical ULEB");
                return r;
            }
        }
        throw Error("unterminated ULEB");
    }
    std::int64_t s() {
        Word r=0;auto begin=pos_;
        for(unsigned i=0;i<10;++i) {
            auto b=byte();require(i!=9||b==0||b==127,"SLEB overflow");
            r|=Word{b&127u}<<(i*7);
            if(!(b&128)) {
                unsigned shift=(i+1)*7;
                if((b&64)&&shift<64)r|=(~Word{0})<<shift;
                auto signed_r=std::bit_cast<std::int64_t>(r);Bytes canon;put_s(canon,signed_r);
                auto wire=bytes_.subspan(begin,pos_-begin);
                require(std::equal(canon.begin(),canon.end(),wire.begin(),wire.end()),"noncanonical SLEB");
                return signed_r;
            }
        }
        throw Error("unterminated SLEB");
    }
    Id id(){auto n=u();require(n<none,"ID overflow");return static_cast<Id>(n);}
    std::size_t count(std::size_t max=max_items){auto n=u();require(n<=max&&n<=remaining(),"count limit/truncated items");return static_cast<std::size_t>(n);}
};
inline void put_text(Bytes& b,std::string_view s){put_u(b,s.size());b.insert(b.end(),s.begin(),s.end());}
inline std::string get_text(Reader& r){auto n=r.count(1048576);auto b=r.take(n);return std::string(b.begin(),b.end());}
inline void put_ids(Bytes& b,const std::vector<Id>& v){put_u(b,v.size());for(auto x:v)put_u(b,x);}
inline std::vector<Id> get_ids(Reader& r,std::size_t max=max_items){
    auto n=r.count(max);std::vector<Id> v;v.reserve(n);while(n--)v.push_back(r.id());return v;
}
namespace object_detail {
inline void encode_instruction(Bytes& code,const Instruction& i,bool include_opcode) {
    auto info=lookup(i.op);
    require(info&&operand_count(*info)==i.args.size(),"invalid instruction");
    if(include_opcode)code.push_back(static_cast<std::uint8_t>(i.op));
    auto kinds=info->operands;
    for(auto x:i.args) {
        auto comma=kinds.find(',');auto kind=kinds.substr(0,comma);
        if(kind=="integer_immediate")put_s(code,x);
        else {require(x>=0&&static_cast<Word>(x)<none,"unsigned operand out of range");put_u(code,static_cast<Word>(x));}
        if(comma!=std::string_view::npos)kinds.remove_prefix(comma+1);
    }
}
} // namespace object_detail
inline void encode_instruction(Bytes& code,const Instruction& i) {
    object_detail::encode_instruction(code,i,true);
}
inline Instruction decode_instruction(Reader& r) {
    Instruction i{static_cast<Opcode>(r.byte()),{}};auto info=lookup(i.op);
    require(info,"unknown/reserved opcode");auto kinds=info->operands;
    while(!kinds.empty()) {
        auto comma=kinds.find(',');auto k=kinds.substr(0,comma);
        if(k=="integer_immediate")i.args.push_back(r.s());else i.args.push_back(r.id());
        if(comma==std::string_view::npos)break;
        kinds.remove_prefix(comma+1);
    }
    return i;
}
// P8BC draft section IDs, all mandatory in this local 0.1 profile.
enum Section : Id { MANIFEST=1, TYPS, SIGS, CNST, FUNC, BLKS, CODE };
struct SectionData { Bytes bytes; Word count=0; };
namespace object_detail {
template<class EmitBlock>
Bytes encode(const Module& m,EmitBlock emit_block) {
    validate_catalogue(m); // structural serialization can preserve not-yet-executable opcodes
    std::array<SectionData,7> sec;
    auto& man=sec[MANIFEST-1];man.count=1;put_u(man.bytes,m.entry);
    if(!m.globals.empty()||!m.tls.empty()||!m.tasklocals.empty()||extended_manifest(m)){
        for(const auto* ds:{&m.globals,&m.tls,&m.tasklocals}){put_u(man.bytes,ds->size());for(auto d:*ds){put_u(man.bytes,d.type);put_u(man.bytes,d.initial==none?0:Word{d.initial}+1);}}
    }
    if(extended_manifest(m)){
        put_u(man.bytes,m.handlers.size());for(auto h:m.handlers){put_u(man.bytes,h.function);put_u(man.bytes,h.type);put_u(man.bytes,h.block);}
        put_ids(man.bytes,m.imports);
        put_u(man.bytes,m.witnesses.size());for(const auto& w:m.witnesses){put_u(man.bytes,w.signature);put_ids(man.bytes,w.methods);}
        put_u(man.bytes,m.texts.size());for(const auto& x:m.texts)put_text(man.bytes,x);
        put_u(man.bytes,m.commands.size());for(const auto& c:m.commands){put_text(man.bytes,c.program);put_u(man.bytes,c.arity);put_u(man.bytes,c.args.size());for(const auto& a:c.args){put_u(man.bytes,a.slot==none?0:Word{a.slot}+1);put_text(man.bytes,a.literal);}}
    }
    auto& typ=sec[TYPS-1];typ.count=m.types.size();
    for(const auto& t:m.types) {
        typ.bytes.push_back(static_cast<std::uint8_t>(t.kind));put_u(typ.bytes,t.arg);
        put_u(typ.bytes,t.variants.size());for(const auto& v:t.variants)put_ids(typ.bytes,v);
    }
    auto& sig=sec[SIGS-1];sig.count=m.signatures.size();
    for(const auto& s:m.signatures){put_ids(sig.bytes,s.params);put_ids(sig.bytes,s.results);}
    auto& cn=sec[CNST-1];cn.count=m.constants.size();
    for(auto c:m.constants){put_u(cn.bytes,c.type);put_fixed(cn.bytes,c.bits,8);}
    auto& fs=sec[FUNC-1];fs.count=m.functions.size();
    auto& bs=sec[BLKS-1];auto& cs=sec[CODE-1];
    for(const auto& f:m.functions) {
        put_u(fs.bytes,f.signature);put_ids(fs.bytes,f.captures);put_ids(fs.bytes,f.locals);
        put_u(fs.bytes,f.case_tables.size());for(const auto& t:f.case_tables)put_ids(fs.bytes,t);
        put_u(fs.bytes,f.async?1:0);put_u(fs.bytes,f.resumes.size());
        for(auto r:f.resumes){put_u(fs.bytes,r.pending==none?0:Word{r.pending}+1);put_u(fs.bytes,r.ready);}
        put_u(fs.bytes,f.blocks.size());bs.count+=f.blocks.size();
        for(const auto& b:f.blocks) {
            put_u(bs.bytes,b.input.size());
            for(auto t:b.input){put_u(bs.bytes,t.type);put_u(bs.bytes,t.variant==none?0:Word{t.variant}+1);}
            put_u(bs.bytes,cs.bytes.size());
            put_u(bs.bytes,b.code.size());cs.count+=b.code.size();
            emit_block(cs.bytes,b.code);
        }
    }
    Bytes out{'P','8','B','C'};put_fixed(out,0,2);put_fixed(out,1,2);
    put_fixed(out,m.required,8);put_fixed(out,m.optional,8);put_fixed(out,sec.size(),4);put_fixed(out,36,8);
    Word offset=36+32*sec.size();
    for(Id j=0;j<sec.size();++j) {
        const auto& s=sec[j];
        require(s.bytes.size()<=max_bytes-offset,"object size limit");
        put_fixed(out,j+1,4);put_fixed(out,0,4);put_fixed(out,offset,8);
        put_fixed(out,s.bytes.size(),8);put_fixed(out,s.count,8);offset+=s.bytes.size();
    }
    for(const auto& s:sec)out.insert(out.end(),s.bytes.begin(),s.bytes.end());
    return out;
}
} // namespace object_detail
inline Bytes encode(const Module& m) {
    return object_detail::encode(m,[](Bytes& bytes,const std::vector<Instruction>& code) {
        for(const auto& instruction:code)encode_instruction(bytes,instruction);
    });
}
inline Module decode(std::span<const std::uint8_t> bytes) {
    require(bytes.size()<=max_bytes,"object size limit");Reader r(bytes);
    require(r.byte()=='P'&&r.byte()=='8'&&r.byte()=='B'&&r.byte()=='C',"bad P8BC magic");
    require(r.fixed(2)==0&&r.fixed(2)==1,"unsupported P8BC version");
    Module m;m.required=r.fixed(8);m.optional=r.fixed(8);
    require(r.fixed(4)==7&&r.fixed(8)==36,"unsupported section directory");
    struct Entry { Word offset,size,count; };std::array<Entry,7> directory{};
    Word offset=36+7*32;
    for(Id j=0;j<7;++j) {
        require(r.fixed(4)==j+1&&r.fixed(4)==0,"section ID/order/flags");
        auto o=r.fixed(8),n=r.fixed(8),c=r.fixed(8);
        require(o==offset&&o<=bytes.size()&&n<=bytes.size()-o,"section overlap/gap/outside object");
        require(c<=(j==BLKS-1||j==CODE-1?max_code:max_items),"section count limit");
        directory[j]={o,n,c};offset+=n;
    }
    require(offset==bytes.size(),"trailing object bytes");
    auto section=[&](Section id) {
        auto e=directory[id-1];return Reader(bytes.subspan(static_cast<std::size_t>(e.offset),static_cast<std::size_t>(e.size)));
    };
    auto count=[&](Section id){return directory[id-1].count;};
    auto man=section(MANIFEST);require(count(MANIFEST)==1,"manifest count");m.entry=man.id();
    if(man.remaining()){
        for(auto* ds:{&m.globals,&m.tls,&m.tasklocals}){auto n=man.count();while(n--){auto t=man.id(),c=man.id();ds->push_back({t,c?c-1:none});}}
        if(man.remaining()){
            auto n=man.count();while(n--)m.handlers.push_back({man.id(),man.id(),man.id()});
            m.imports=get_ids(man);
            n=man.count();while(n--)m.witnesses.push_back({man.id(),get_ids(man)});
            n=man.count();while(n--)m.texts.push_back(get_text(man));
            n=man.count();while(n--){CommandDesc c{get_text(man),man.id(),{}};auto nargs=man.count(1024);while(nargs--){auto slot=man.id();c.args.push_back({slot?slot-1:none,get_text(man)});}m.commands.push_back(std::move(c));}
            require(extended_manifest(m),"noncanonical empty descriptor extension");
        }
        require(!m.globals.empty()||!m.tls.empty()||!m.tasklocals.empty()||extended_manifest(m),"noncanonical empty storage extension");
    }man.end();
    auto typ=section(TYPS);m.types.clear();
    for(Word j=0;j<count(TYPS);++j) {
        auto kind=typ.byte();require(kind<=static_cast<unsigned>(Kind::event_cap),"unknown type kind");
        Type t{static_cast<Kind>(kind),typ.id(),{}};
        auto n=typ.count();while(n--)t.variants.push_back(get_ids(typ));m.types.push_back(std::move(t));
    }typ.end();
    auto sig=section(SIGS);for(Word j=0;j<count(SIGS);++j)m.signatures.push_back({get_ids(sig,max_stack),get_ids(sig,max_stack)});
    sig.end();
    auto cn=section(CNST);for(Word j=0;j<count(CNST);++j)m.constants.push_back({cn.id(),cn.fixed(8)});cn.end();
    auto fs=section(FUNC),bs=section(BLKS),cs=section(CODE);
    Word total_blocks=0,total_code=0;
    for(Word j=0;j<count(FUNC);++j) {
        Function f;f.signature=fs.id();f.captures=get_ids(fs,max_stack);f.locals=get_ids(fs,max_stack);
        auto n=fs.count();while(n--)f.case_tables.push_back(get_ids(fs));
        auto async=fs.id();require(async<=1,"bad async flag");f.async=async!=0;
        auto resumes=fs.count();while(resumes--){auto pending=fs.id(),ready=fs.id();f.resumes.push_back({pending?pending-1:none,ready});}
        auto blocks=fs.u();require(blocks<=max_items&&blocks<=count(BLKS)-total_blocks,"function block count");total_blocks+=blocks;
        while(blocks--) {
            Block b;auto inputs=bs.count(max_stack);
            while(inputs--) {auto t=bs.id(),v=bs.id();b.input.push_back({t,v?v-1:none});}
            require(bs.u()==directory[CODE-1].size-cs.remaining(),"noncanonical code offset");
            auto nc=bs.u();require(nc<=count(CODE)-total_code&&nc<=cs.remaining(),"block code count");total_code+=nc;
            while(nc--)b.code.push_back(decode_instruction(cs));
            f.blocks.push_back(std::move(b));
        }
        m.functions.push_back(std::move(f));
    }
    require(total_blocks==count(BLKS)&&total_code==count(CODE),"section record count mismatch");
    fs.end();bs.end();cs.end();validate_catalogue(m);return m;
}
inline Module load_verified(std::span<const std::uint8_t> bytes){auto m=decode(bytes);verify(m);return m;}
} // namespace p8code
