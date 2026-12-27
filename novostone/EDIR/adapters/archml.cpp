#include "internal.hpp"
#include <ArchML.hpp>
#include <charconv>
#include <limits>
namespace edir::adapters {
namespace arch=sandstone::archml;
namespace {
const arch::Node* value(const arch::Node& node,std::string_view property) {
    const auto* p=node.property(property);
    return p&&p->children.size()==2?&p->children[1]:nullptr;
}
std::string read_value(const arch::Node& node,std::string_view key) {
    const auto* p=value(node,key);
    return p?p->text:"";
}
std::uint64_t number(const arch::Node& node) {
    std::string_view s=node.text;
    int base=10;
    if(s.starts_with("0x")||s.starts_with("0X")||s.starts_with("#x")||s.starts_with("#X")) {
        s.remove_prefix(2);base=16;
    }else if(s.starts_with("#b")||s.starts_with("#B")) {
        s.remove_prefix(2);base=2;
    }else if(s.starts_with("#o")||s.starts_with("#O")) {
        s.remove_prefix(2);base=8;
    }
    std::uint64_t n{};
    const auto [end,ec]=std::from_chars(s.data(),s.data()+s.size(),n,base);
    if(s.empty()||ec!=std::errc{}||end!=s.data()+s.size())
        throw std::invalid_argument("invalid validated ArchML integer "+node.text);
    return n;
}
std::vector<std::string> references(const arch::Node& rec,std::string_view prop,std::string_view kind) {
    std::vector<std::string> out;
    if(auto* p=rec.property(prop))for(std::size_t i=1;i<p->children.size();++i){
        const auto& ref=p->children[i];
        if(ref.head()=="ref"&&ref.children.size()==3&&ref.children[1].text==kind)out.push_back(ref.children[2].text);
        else throw std::invalid_argument("invalid ArchML reference in "+std::string(prop));
    }
    return out;
}
// Audit the five shipped fixed NOP specializations. A general byte overlap
// is never an architectural alias. Only the known source operation, literal
// P-code, exact mode/feature contract and exact singleton wire witness are
// considered. Partition the generic form by first logical operand differing
// from that witness, not by an implicit ranking.
void partition_nop(ImportResult& out,const arch::Document& doc){
    struct Rule{std::string_view arch,generic,pcode;Bytes bytes;};
    const Rule rules[]{
        {"loongarch64","andi","(pcode (write rd (bvand 64 (read rj) (read imm))))",{0,0,0x40,3}},
        {"mips","sll","(pcode (write rd (bvshl 32 (read rt) (read shamt))))",{0,0,0,0}},
        {"msp430","mov","(pcode (write dst (read src)))",{3,0x43}},
        {"ppc64","ori","(pcode (write rd (bvor 64 (read ra) (read imm))))",{0x60,0,0,0}},
        {"sparc","sethi","(pcode (write rd (bvshl 32 (read imm) (const 32 10))))",{1,0,0,0}}
    };
    auto& p=out.profile;
    for(const auto& rule:rules){
        if(p.architecture!=rule.arch||p.name!=rule.arch)continue;
        auto it=std::find_if(p.forms.begin(),p.forms.end(),[&](const auto& f){return f.id==rule.generic;});
        const auto* nop=find_form(p,"nop");
        if(it==p.forms.end()||!nop||nop->availability!=Availability::codec||
           it->availability!=Availability::codec||nop->fixed!=rule.bytes||
           nop->mask!=Bytes(nop->fixed.size(),255)||!nop->operands.empty()||
           nop->fixed.size()!=it->fixed.size()||nop->effects!=std::vector<std::string>{"pure"}||
           it->effects!=nop->effects||it->modes!=nop->modes||
           it->requires_features!=nop->requires_features||it->excludes_features!=nop->excludes_features)
            continue;
        const auto* generic=doc.find("instruction",rule.generic);
        const auto* no=doc.find("instruction","nop");
        if(!generic||!no||!generic->property("pcode")||!no->property("pcode")||
           arch::format(*generic->property("pcode"))!=rule.pcode||
           arch::format(*no->property("pcode"))!="(pcode (nop))")continue;
        // The two records must actually agree on a single encodable witness.
        std::vector<std::uint64_t> witness;
        bool valid=true;
        for(std::size_t k=0;k<it->fixed.size();++k)
            if((nop->fixed[k]&it->mask[k])!=it->fixed[k])valid=false;
        for(const auto& operand:it->operands){
            std::uint64_t raw=0,logical=0;
            if(operand.encoding!=OperandEncoding::bits||operand.slices.empty()){valid=false;break;}
            for(const auto& slice:operand.slices)for(unsigned b=0;b<slice.width;++b){
                const auto bit=static_cast<unsigned>(slice.wire_bit)+b;
                if(nop->fixed[bit/8]&(1u<<(bit%8)))raw|=std::uint64_t{1}<<(slice.value_bit+b);
            }
            if(!unpack_operand(p,operand,raw,logical)){valid=false;break;}
            witness.push_back(logical);
        }
        if(!valid||witness.empty()||doc.encode(rule.generic,witness)!=rule.bytes)continue;
        // Pin the audited architectural specializations' operands as well.
        // MSP430 MOV #0,R3 uses register encoding 3 on both operands; the
        // other NOP specializations have all zero operands.
        const auto expected=std::vector<std::uint64_t>(witness.size(),rule.arch=="msp430"?3u:0u);
        if(witness!=expected)continue;
        const Form original=*it;
        std::vector<Form> variants;
        for(std::size_t k=0;k<witness.size();++k){
            Form variant=original;
            for(std::size_t j=0;j<k;++j)variant.operands[j].constant=witness[j];
            auto& operand=variant.operands[k];
            if(operand.constant)continue;
            operand.excluded.push_back(witness[k]);
            if(variants.empty())variant.id=original.id;
            else variant.id=original.id+".not_nop."+std::to_string(k);
            variant.provenance+=":source="+original.id+":not-nop:"+std::to_string(k);
            variants.push_back(std::move(variant));
        }
        if(variants.empty())continue;
        *it=std::move(variants.front());
        for(std::size_t k=1;k<variants.size();++k){
            out.variants.push_back({variants[k].id,original.id});
            p.forms.push_back(std::move(variants[k]));
        }
        out.notes.push_back({original.id,"canonical-specialization",
            "audited fixed NOP singleton removed from generic operand domain; nop remains canonical"});
    }
}

}
ImportResult import_archml(const std::filesystem::path& path, ImportOptions options) {
    const auto text=detail::read(path,options);
    const auto doc=arch::Document::parse(text,path.string());
    detail::ensure_count(doc.instructions().size(),options);
    ImportResult out;
    out.source_metadata=arch::format(doc.root());
    auto& p=out.profile;p.name=doc.name();p.architecture=doc.name();
    std::set<std::string> ambiguous_banks;
    for(std::size_t i=3;i<doc.root().children.size();++i) {
        const auto& rec=doc.root().children[i];if(rec.children.size()<2)continue;
        const auto name=rec.children[1].text;
        if(rec.head()=="target") {
            p.architecture=name;
            p.byte_order=read_value(rec,"endian")=="big"?ByteOrder::big:ByteOrder::little;
            p.default_features=references(rec,"default-features","feature");
            if(auto modes=references(rec,"default-mode","mode");!modes.empty())p.default_mode=modes.front();
        } else if(rec.head()=="feature") {
            p.features.push_back({name,references(rec,"requires","feature"),references(rec,"conflicts","feature")});
        } else if(rec.head()=="mode") p.modes.push_back(name);
        else if(rec.head()=="regclass") {
            std::map<std::uint64_t,Register> regs;
            for(const auto& member:references(rec,"members","register")){
                const auto* r=doc.find("register",member);
                if(!r||!value(*r,"encoding")||!value(*r,"bits"))continue;
                const auto encoding=number(*value(*r,"encoding"));
                const auto bits=number(*value(*r,"bits"));
                if(!bits||bits>UINT16_MAX){ambiguous_banks.insert(name);continue;}
                Register reg{member,name,encoding,static_cast<std::uint16_t>(bits),{}};
                auto [it,ok]=regs.emplace(encoding,reg);
                if(!ok){
                    // Merge only actual encoding aliases of the same view. A
                    // class that contextualizes different physical registers is
                    // not representable by one numeric register bank.
                    auto* prev=doc.find("register",it->second.name);
                    if(prev&&read_value(*prev,"storage")==read_value(*r,"storage")&&
                        read_value(*prev,"offset")==read_value(*r,"offset")&&
                        read_value(*prev,"write")==read_value(*r,"write")&&it->second.bits==reg.bits)
                        it->second.aliases.push_back(member);
                    else ambiguous_banks.insert(name);
                }
            }
            if(!ambiguous_banks.contains(name))for(auto& [code,reg]:regs)p.registers.push_back(std::move(reg));
        }
    }
    if(p.default_mode.empty()&&p.modes.size()==1)p.default_mode=p.modes.front();
    for(const auto& orig:doc.instructions()){
        Form f;
        f.id=orig.name;f.mnemonic=detail::mnemonic(orig.assembly,orig.name);f.syntax=orig.assembly;
        f.fixed=orig.base;f.mask=Bytes(orig.base.size(),255);
        f.modes=orig.modes;f.requires_features=orig.features;
        const auto* rec=doc.find(orig.base.empty()?"operation":"instruction",orig.name);
        f.provenance=path.filename().string()+(rec?":"+std::to_string(rec->location.line):"");
        bool unrepresentable=false;
        if(rec)if(auto effects=rec->property("effects"))
            for(std::size_t k=1;k<effects->children.size();++k)detail::add_effect(f,effects->children[k].text);
        for(std::size_t i=0;i<orig.operands.size();++i){
            const auto& o=orig.operands[i];
            Operand op;
            op.name=o.name;op.width=static_cast<std::uint8_t>(o.bits);
            op.is_signed=o.is_signed;op.scale=o.scale;
            if(o.kind=="register"){
                op.kind=OperandKind::reg;op.allowed=o.registers;
                if(rec)if(const auto* operands=rec->property("operands"))
                    if(i+1<operands->children.size())if(const auto* cls=value(operands->children[i+1],"class"))
                        if(cls->head()=="ref"&&cls->children.size()==3)op.register_bank=cls->children[2].text;
                if(op.register_bank.empty()||ambiguous_banks.contains(op.register_bank)){
                    op.kind=OperandKind::selector;op.register_bank.clear();unrepresentable=true;
                }
            }
            // EDIR represents exclusions as a set of numerically
            // representable values. Drop duplicates and no-op exclusions.
            Operand numeric;
            numeric.width=op.width;numeric.is_signed=op.is_signed;numeric.scale=op.scale;
            for(auto excluded:o.excluded){
                std::uint64_t raw;
                if(pack_operand(p,numeric,excluded,raw))op.excluded.push_back(excluded);
            }
            std::sort(op.excluded.begin(),op.excluded.end());
            op.excluded.erase(std::unique(op.excluded.begin(),op.excluded.end()),op.excluded.end());
            f.operands.push_back(std::move(op));
        }
        if(orig.base.size()>max_instruction_bytes)unrepresentable=true;
        if(!unrepresentable)for(const auto& sf:orig.fields){
            auto& op=f.operands.at(sf.operand);
            for(unsigned bit=0;bit<sf.width;++bit)
                detail::bitmaps(f,op,static_cast<unsigned>(sf.offset)+bit,sf.shift+bit);
        }
        if(orig.base.empty())
            detail::unavailable(out,f,"ArchML text/IR operation has no byte encoding","",Availability::metadata_only);
        else if(unrepresentable)
            detail::unavailable(out,f,"register class or instruction length requires contextual interpretation","sandstone.archml");
        p.forms.push_back(std::move(f));
    }
    if(options.overlap_policy==OverlapPolicy::reject_ambiguous)partition_nop(out,doc);
    detail::finish(out,options,"sandstone.archml",true);
    return out;
}
}
