#include "internal.hpp"
#include <simple_isa.hpp>

namespace edir::adapters {
namespace si=qarch::simple_isa;
namespace {
using detail::mask;
unsigned width(si::Width w) {
    switch(w){
    case si::Width::bits16:return 16;
    case si::Width::bits32:return 32;
    case si::Width::bits48:return 48;
    case si::Width::bits64:return 64;
    default:throw std::invalid_argument("not a fixed-width field encoding");
    }
}
std::string bank_name(const si::ISA& isa,const si::Operation& op,std::string_view name,std::string_view kind){
    if(isa.name=="aarch64"&&kind=="GPR")
        return std::ranges::find(op.stack_operands,name)!=op.stack_operands.end()?"GPR.sp":"GPR.zr";
    if(isa.name=="m68k"&&kind=="GPR" &&
       (op.name=="move_l"||op.name=="add_l"||op.name=="sub_l"))return "GPR.data";
    return std::string(kind);
}
bool in_bank(std::string_view bank,const si::Register& r){
    if(bank=="GPR.sp")return r.regclass=="GPR"&&(r.number!=31||r.name=="sp");
    if(bank=="GPR.zr")return r.regclass=="GPR"&&(r.number!=31||r.name!="sp");
    if(bank=="GPR.data")return r.regclass=="GPR"&&r.name.starts_with("d");
    return bank==r.regclass;
}
void banks(ImportResult& out,const si::ISA& isa){
    std::set<std::string> names;
    for(const auto& [unused,r]:isa.registers)names.insert(r.regclass);
    if(isa.name=="aarch64"){names.erase("GPR");names.insert("GPR.sp");names.insert("GPR.zr");}
    if(isa.name=="m68k")names.insert("GPR.data");
    for(const auto& bank:names){
        std::map<unsigned,Register> canonical;
        for(const auto& [name,r]:isa.registers){
            if(!in_bank(bank,r))continue;
            if(r.width>UINT16_MAX)throw std::invalid_argument("register width exceeds EDIR");
            auto [it,ok]=canonical.emplace(r.number,Register{name,bank,r.number,static_cast<std::uint16_t>(r.width),{}});
            // These are numeric encoding aliases in the .isa contract,
            // not a claim that the architectural views have equal semantics.
            // Prefer a wider named view so A64 xN remains canonical.
            if(!ok){
                if(it->second.bits<r.width){it->second.aliases.push_back(it->second.name);it->second.name=name;it->second.bits=static_cast<std::uint16_t>(r.width);}
                else it->second.aliases.push_back(name);
            }
            for(const auto& [alias,target]:isa.aliases)if(target==name)
                it->second.aliases.push_back(alias);
        }
        for(auto& [unused,reg]:canonical){
            std::sort(reg.aliases.begin(),reg.aliases.end());
            reg.aliases.erase(std::unique(reg.aliases.begin(),reg.aliases.end()),reg.aliases.end());
            out.profile.registers.push_back(std::move(reg));
        }
    }
}
Operand make_op(const Profile& p,const si::ISA& isa,const si::Operation& f,
                const std::string& name,const std::string& kind,unsigned bits,
                bool signedness,std::uint64_t scale=1){
    if(!bits||bits>64)throw std::invalid_argument("invalid source operand width");
    Operand op;
    op.name=name;op.width=static_cast<std::uint8_t>(bits);op.is_signed=signedness;op.scale=scale;
    if(kind=="GPR"||kind=="FPR"){
        if(signedness||scale!=1)throw std::invalid_argument("non-identity register field");
        op.kind=OperandKind::reg;op.register_bank=bank_name(isa,f,name,kind);
        for(const auto& r:p.registers)if(r.bank==op.register_bank&&r.encoding<=mask(bits))op.allowed.push_back(r.encoding);
        if(op.allowed.empty())throw std::invalid_argument("register bank has no encodable values");
    }else if(kind=="rel")op.kind=OperandKind::relative;
    else if(kind=="mem")throw std::invalid_argument("memory expression requires contextual codec");
    return op;
}
void emit_field(Form& form,Operand& operand,unsigned nbits,ByteOrder order){
    const auto at=static_cast<unsigned>(form.fixed.size())*8u;
    detail::append(form.fixed,0,nbits/8,order);
    form.mask.insert(form.mask.end(),nbits/8,255);
    for(unsigned bit=0;bit<nbits;++bit) {
        const auto wire=order==ByteOrder::little?bit:(nbits/8-1-bit/8)*8+bit%8;
        detail::bitmaps(form,operand,at+wire,bit);
    }
}
void fixed(Form& f,const Profile& p,const si::ISA& isa,const si::Operation& op,const si::Encoding& enc){
    const auto bits=width(enc.width);
    detail::append(f.fixed,enc.base,bits/8,p.byte_order);f.mask=Bytes(f.fixed.size(),255);
    for(const auto& [name,kind]:op.operands){
        std::uint64_t cover=0;
        for(const auto& field:enc.fields)if(field.source==name){
            auto raw=mask(field.bits)<<field.source_low;
            if(cover&raw)throw std::invalid_argument("duplicate source bit");
            cover|=raw;
        }
        if(!cover)throw std::invalid_argument("unencoded logical operand "+name);
        const auto low=static_cast<unsigned>(std::countr_zero(cover));
        const auto used=static_cast<unsigned>(64-std::countl_zero(cover))-low;
        if((cover>>low)!=mask(used)||low>=63)throw std::invalid_argument("noncontiguous source value field");
        const auto scale=std::uint64_t{1}<<low;
        const auto align=si::detail::directive(enc,"alignment");
        if(kind=="imm"||kind=="rel"){
            const auto constraint=align.empty()?std::uint64_t{1}:si::detail::number(align);
            if(constraint!=scale)throw std::invalid_argument("source alignment does not exactly justify omitted bits");
        }
        const bool sign=(kind=="imm"||kind=="rel")&&si::detail::directive(enc,"signed")=="1";
        auto operand=make_op(p,isa,op,name,kind,used,sign,scale);
        for(const auto& field:enc.fields)if(field.source==name)
            for(unsigned bit=0;bit<field.bits;++bit){
                const auto n=field.low+bit;
                const auto wire=p.byte_order==ByteOrder::little?n:(bits/8-1-n/8)*8+n%8;
                detail::bitmaps(f,operand,wire,field.source_low+bit-low);
            }
        f.operands.push_back(std::move(operand));
    }
}
Bytes leb_constant(std::uint64_t n,bool sign){
    Bytes out;
    if(!sign)do{
        auto b=static_cast<std::uint8_t>(n&127);n>>=7;out.push_back(static_cast<std::uint8_t>(b|(n?128:0)));
    }while(n);else{
        auto sn=std::bit_cast<std::int64_t>(n);
        for(;;){
            auto b=static_cast<std::uint8_t>(sn&127);
            sn=sn/128-(sn<0&&sn%128!=0?1:0);
            const bool more=!((sn==0&&!(b&64))||(sn==-1&&(b&64)));
            out.push_back(static_cast<std::uint8_t>(b|(more?128:0)));if(!more)break;
        }
    }
    return out;
}
void stream(Form& f,const Profile& p,const si::ISA& isa,const si::Operation& op,const si::Encoding& enc){
    const auto seq=si::detail::directive(enc,"sequence");
    const auto limit=si::detail::small(si::detail::directive(enc,"leb_bits","64"));
    std::map<std::string,Operand> fixed_ops;
    std::vector<std::string> tail_order;
    bool seen_tail=false;
    for(std::size_t pos=0;pos<seq.size();){
        auto a=seq.find('(',pos),b=seq.find(')',a);
        const auto type=seq.substr(pos,a-pos),arg=seq.substr(a+1,b-a-1);
        pos=b+1;if(pos<seq.size())++pos;
        auto found=std::find_if(op.operands.begin(),op.operands.end(),[&](const auto& pair){return pair.first==arg;});
        const bool is_leb=type=="uleb"||type=="sleb";
        const bool variable=found!=op.operands.end();
        if(variable){
            if(fixed_ops.contains(arg))throw std::invalid_argument("stream repeats an operand");
            const auto bits=type=="byte"?8u:type=="word"?32u:limit;
            auto operand=make_op(p,isa,op,arg,found->second,bits,type=="sleb");
            if(is_leb){
                seen_tail=true;operand.encoding=type=="sleb"?OperandEncoding::sleb:OperandEncoding::uleb;
                tail_order.push_back(arg);
            }else{
                if(seen_tail)throw std::invalid_argument("fixed field after variable stream tail");
                emit_field(f,operand,bits,p.byte_order);
            }
            fixed_ops.emplace(arg,std::move(operand));
        }else{
            if(seen_tail)throw std::invalid_argument("constant after variable stream tail");
            const auto n=si::detail::number(arg);Bytes bytes;
            if(is_leb){
                si::detail::check_fit(si::Value(n),limit,type=="sleb",arg);
                bytes=leb_constant(n,type=="sleb");
            }else {
                unsigned size=type=="byte"?1:4;
                si::detail::check_fit(si::Value(n),size*8,false,arg);detail::append(bytes,n,size,p.byte_order);
            }
            f.fixed.insert(f.fixed.end(),bytes.begin(),bytes.end());f.mask.insert(f.mask.end(),bytes.size(),255);
        }
    }
    std::vector<std::string> declared_tails;
    for(const auto& [name,kind]:op.operands){
        auto found=fixed_ops.find(name);
        if(found==fixed_ops.end())throw std::invalid_argument("unencoded stream operand "+name);
        if(found->second.encoding!=OperandEncoding::bits)declared_tails.push_back(name);
        f.operands.push_back(std::move(found->second));
    }
    if(tail_order!=declared_tails)throw std::invalid_argument("stream tail order differs from declared operand order");
}
void x86(Form& f,const Profile& p,const si::ISA& isa,const si::Operation& op,const si::Encoding& enc){
    const auto modrm=si::detail::directive(enc,"modrm");
    const auto opreg=si::detail::directive(enc,"opreg");
    const bool rex_w=si::detail::directive(enc,"rex_w")=="1";
    if(!modrm.empty()&&!opreg.empty())throw std::invalid_argument("combined opcode/register and ModR/M requires context");
    if(auto pref=si::detail::directive(enc,"prefix");!pref.empty())
        for(auto s:si::detail::split(pref,','))f.fixed.push_back(static_cast<std::uint8_t>(si::detail::number(s)));
    const auto rex_at=static_cast<unsigned>(f.fixed.size())*8;
    if(rex_w)f.fixed.push_back(0x48);
    const auto opcode=si::detail::number(si::detail::directive(enc,"opcode"));
    if(!opreg.empty()&&(!rex_w||(opcode&7u)))throw std::invalid_argument("variable REX/opcode-register encoding requires context");
    const unsigned op_bytes=opcode>0xffffff?4:opcode>0xffff?3:opcode>255?2:1;
    detail::append(f.fixed,opcode,op_bytes,ByteOrder::big);
    const auto op_at=(static_cast<unsigned>(f.fixed.size())-1)*8;
    const auto mod_at=static_cast<unsigned>(f.fixed.size())*8;
    if(!modrm.empty()){
        if(!rex_w)throw std::invalid_argument("variable REX/ModR/M encoding requires context");
        f.fixed.push_back(0xc0);
    }
    f.mask=Bytes(f.fixed.size(),255);
    std::map<std::string,Operand> operands;
    auto create=[&](const std::string& n,unsigned bits,bool sign){
        if(operands.contains(n))throw std::invalid_argument("multiple wire sources for operand "+n);
        const auto k=si::detail::kind_of(op,n);
        if(k.empty())throw std::invalid_argument("unknown source operand");
        return make_op(p,isa,op,n,k,bits,sign);
    };
    if(!opreg.empty()){
        const auto kind=si::detail::kind_of(op,opreg);
        if(kind!="GPR"&&kind!="FPR")
            throw std::invalid_argument("opcode-register source is not a register");
        auto operand=create(opreg,4,false);
        for(unsigned b=0;b<3;++b)detail::bitmaps(f,operand,op_at+b,b);
        detail::bitmaps(f,operand,rex_at,3);
        operands.emplace(opreg,std::move(operand));
    }
    if(!modrm.empty()){
        auto names=si::detail::split(modrm,',');
        if(names.size()!=2||names[0]==names[1])throw std::invalid_argument("repeated ModR/M source");
        const bool selector=si::detail::kind_of(op,names[0])=="imm";
        auto reg=create(names[0],selector?3:4,false);
        if(selector)reg.kind=OperandKind::selector;
        auto rm=create(names[1],4,false);
        for(unsigned b=0;b<3;++b){detail::bitmaps(f,reg,mod_at+3+b,b);detail::bitmaps(f,rm,mod_at+b,b);}
        if(!selector)detail::bitmaps(f,reg,rex_at+2,3);
        detail::bitmaps(f,rm,rex_at,3);
        operands.emplace(names[0],std::move(reg));operands.emplace(names[1],std::move(rm));
    }
    auto immediate=[&](const std::string& n,unsigned bits){
        auto operand=create(n,bits,true);
        if(operand.kind==OperandKind::relative)
            operand.relocation=Relocation{"x86.pc-relative-"+std::to_string(bits),true,true,0};
        emit_field(f,operand,bits,ByteOrder::little);
        operands.emplace(n,std::move(operand));
    };
    for(const auto& [key,v]:enc.directives)
        if(auto size=si::detail::immediate_size(key))immediate(v,size*8);
    if(const auto rel=si::detail::directive(enc,"rel32");!rel.empty())immediate(rel,32);
    for(const auto& [name,unused]:op.operands){
        auto found=operands.find(name);
        if(found==operands.end())throw std::invalid_argument("unencoded x86 operand "+name);
        f.operands.push_back(std::move(found->second));
    }
}
}
ImportResult import_simple_isa(const std::filesystem::path& path,ImportOptions options){
    ImportResult out;out.source_metadata=detail::read(path,options);
    const auto isa=si::parse(out.source_metadata);
    detail::ensure_count(isa.operations.size(),options);
    auto& p=out.profile;p.name=isa.name;p.architecture=isa.name;
    p.byte_order=isa.endian=="big"?ByteOrder::big:ByteOrder::little;
    banks(out,isa);
    for(const auto& [id,op]:isa.operations){
        const auto& enc=isa.encodings.at(op.encoding);
        Form f;f.id=id;f.mnemonic=detail::mnemonic(op.syntax,id);f.syntax=op.syntax;
        f.provenance=path.filename().string()+":"+enc.name;
        if(!op.category.empty())detail::add_effect(f,"category."+op.category);
        if(enc.width==si::Width::text){
            detail::unavailable(out,f,"SimpleISA text-only operation","",Availability::metadata_only);
        }else{
            try{
                if(enc.width==si::Width::stream)stream(f,p,isa,op,enc);
                else if(enc.width==si::Width::variable)x86(f,p,isa,op,enc);
                else fixed(f,p,isa,op,enc);
                if(f.fixed.empty()||maximum_length(f)>max_instruction_bytes)
                    throw std::invalid_argument("unsupported prefix or overlong instruction");
            }catch(const std::invalid_argument& e){
                f.operands.clear();detail::unavailable(out,f,e.what(),"sandstone.simple_isa");
            }catch(const si::ISAError& e){
                f.operands.clear();detail::unavailable(out,f,e.what(),"sandstone.simple_isa");
            }
        }
        // Unavailable records still preserve the source operand inventory,
        // with widths marked as unknown (generic 64-bit metadata placeholders).
        if(f.availability!=Availability::codec&&f.operands.empty())
            for(const auto& [name,kind]:op.operands){
                Operand o;o.name=name;o.width=64;
                o.kind=kind=="rel"?OperandKind::relative:kind=="mem"?OperandKind::memory_component:OperandKind::selector;
                f.operands.push_back(std::move(o));
            }
        p.forms.push_back(std::move(f));
    }
    detail::finish(out,options,"sandstone.simple_isa",false);
    return out;
}
}
