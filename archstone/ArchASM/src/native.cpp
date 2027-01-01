#include <archasm/native.h>
#include <archbfo/archbfo.hpp>
#include <qmr/Qmr.hpp>
#include <liblr/LALR.hpp>
#include <qdwarf/line_writer.hpp>
#include <cstdlib>
#include <cstring>
#include <set>
#include <numeric>
namespace {
using namespace archbfo;
constexpr size_t limit=16u<<20;
thread_local std::string error;
template<class F> int guard(F f) noexcept {
    try {error.clear();f();return 0;}
    catch(const std::exception& e){error=e.what();}
    catch(...){error="unknown ArchASM native error";}
    return 1;
}
void output(View bytes,aa_buffer *out) {
    require(out&&bytes.size()<=limit,"invalid or oversized output");
    auto *p=static_cast<uint8_t*>(std::malloc(bytes.empty()?1:bytes.size()));
    require(p,"allocation failed");
    if(!bytes.empty())std::memcpy(p,bytes.data(),bytes.size());
    out->data=p;out->size=bytes.size();
}
std::string checked_name(const char *name) {
    require(name,"missing name");std::string s(name);require(!s.empty()&&s.size()<=1024,"invalid name");
    return s;
}
std::shared_ptr<const Descriptor> descriptor(const char *path) {
    require(path,"missing ArchBFO descriptor");
    auto d=compile(as_text(load_file(path,Limits{}.descriptor)));
    return std::make_shared<const Descriptor>(std::move(d));
}
uint64_t string_add(Bytes& table,const std::string& value) {
    U n=table.size();require(value.size()+1<=limit-n,"string table limit");
    table.insert(table.end(),value.begin(),value.end());table.push_back(0);return n;
}
struct Sec { std::string name;U type=0,flags=0,off=0,size=0,link=0,info=0,alignment=0,entsize=0; };
U implicit_addend(const aa_relocation& r,const Reloc& spec){
    if(spec.field!=RelocField::plain){
        require(r.addend==0,"encoded COFF/Mach-O relocation currently requires zero implicit addend");
        return 0;
    }
    if(spec.instruction&&spec.sign)return fit_relocation(r.addend,r.width*8,true);
    if(r.width==8)return static_cast<U>(r.addend);
    auto bits=r.width*8;require(bits&&bits<64&&r.addend>=-(I(1)<<(bits-1))&&(r.addend<0||U(r.addend)<(U(1)<<bits)),"implicit addend overflow");
    return U(r.addend)&((U(1)<<bits)-1);
}
std::vector<std::vector<const aa_relocation*>> object_relocs(const Descriptor& d,const aa_object_plan& p){
    std::vector<std::vector<const aa_relocation*>> rows(p.section_count);
    for(size_t i=0;i<p.relocation_count;++i){
        auto& r=p.relocations[i];require(r.section<p.section_count&&r.symbol<p.symbol_count,"relocation index");
        auto& s=p.sections[r.section];auto& spec=relocation(d,p.machine,r.type);
        require(!s.nobits&&r.width==spec.width&&r.offset<=s.size&&r.width<=s.size-r.offset,"relocation extent");
        require(s.data&&s.data_size==s.size,"missing relocation section bytes");
        auto old=read(View(s.data,s.data_size),r.offset,r.width,d.endian);
        validate_relocation_template(spec,old);
        require(!(old&relocation_mask(spec)),"nonzero relocation field placeholder");
        rows[r.section].push_back(&r);
    }
    for(auto& row:rows){std::sort(row.begin(),row.end(),[](auto a,auto b){return a->offset<b->offset;});
        for(size_t j=1;j<row.size();++j)require(row[j-1]->offset+row[j-1]->width<=row[j]->offset,"overlapping relocations");
    }return rows;
}
Bytes elf(const std::shared_ptr<const Descriptor>& d,const aa_object_plan& p) {
    require(p.abi_version==ARCHASM_NATIVE_ABI,"object plan ABI mismatch");
    require(p.bits==32||p.bits==64,"invalid ELF class");
    require(p.big_endian<=1&&p.machine>0&&p.machine<=65535,"invalid ELF target");
    const auto endian=p.big_endian?Endian::big:Endian::little;
    require(d->name==std::string(p.bits==64?"elf64":"elf32")+(p.big_endian?"be":"le")&&d->endian==endian&&d->bits==p.bits,"descriptor/target mismatch");
    require(p.section_count>0&&p.section_count<=4096&&p.sections,"section count limit");
    require(p.symbol_count<=100000&&(!p.symbol_count||p.symbols),"symbol count limit");
    require(p.relocation_count<=100000&&(!p.relocation_count||p.relocations),"relocation count limit");
    Limits limits{};limits.file=limit;
    Layout l(endian,limits);
    // The reviewed MIPS32 O32 data relocation has an in-place addend.
    constexpr unsigned mips_abi_mask=0xf000,mips_abi2=0x20,mips_o32=0x1000;
    const bool implicit=p.bits==32&&p.machine==8&&(p.flags&(mips_abi_mask|mips_abi2))==mips_o32;
    require(p.machine!=8||!p.relocation_count||implicit,"MIPS relocations require reviewed ELF32 O32 identity");
    auto& header=d->record("Header");auto& sh=d->record("Shdr");auto& sym=d->record("Sym");
    auto& rel=d->record(implicit?"Rel":"Rela");
    l.reserve(header.size);std::vector<Sec> sections(1);
    std::set<std::string> names;
    for(size_t i=0;i<p.section_count;++i) {
        const auto& s=p.sections[i];std::string n=checked_name(s.name);
        require(names.insert(n).second&&n!=".symtab"&&n!=".strtab"&&n!=".shstrtab"&&!n.starts_with(".rela"),"reserved/duplicate section name");
        require(s.alignment&&s.alignment<=1048576&&power2_or_zero(s.alignment)&&s.size<=limit&&s.nobits<=1,"invalid section extent");
        require(s.nobits?s.data_size==0:s.data_size==s.size,"inconsistent section size");
        require(!s.data_size||s.data,"missing section data");
        U off=s.nobits?align(l.bytes().size(),s.alignment):l.append(View(s.data,s.data_size),s.alignment);
        sections.push_back({std::move(n),s.nobits?8u:1u,s.flags,off,s.size,0,0,s.alignment,0});
    }
    const auto symidx=sections.size();sections.push_back({".symtab",2,0,0,0,0,0,p.bits/8,sym.size});
    const auto stridx=sections.size();sections.push_back({".strtab",3,0,0,0,0,0,1,0});
    std::vector<size_t> order(p.symbol_count);
    std::iota(order.begin(),order.end(),0);
    std::stable_sort(order.begin(),order.end(),[&](size_t a,size_t b){return (p.symbols[a].binding==0)>(p.symbols[b].binding==0);});
    std::vector<U> remap(p.symbol_count);
    Bytes strings{0};std::set<std::string> symbols;
    U local=1;U so=l.reserve(mul(sym.size,p.symbol_count+1),p.bits/8);
    for(size_t j=0;j<order.size();++j) {
        size_t i=order[j];const auto& s=p.symbols[i];auto n=checked_name(s.name);
        require(symbols.insert(n).second&&s.binding<=2&&s.type<=6&&s.visibility<=3,"invalid symbol");
        uint64_t section=0;
        if(s.section>=0){
            require(size_t(s.section)<p.section_count,"invalid symbol section");
            const auto& a=p.sections[s.section];require(s.value<=a.size&&s.size<=a.size-s.value,"symbol extent outside section");section=U(s.section)+1;
        } else if(s.section==-2)section=0xfff1;
        else require(s.section==-1&&s.binding!=0&&!s.value&&!s.size,"invalid undefined symbol");
        remap[i]=j+1;if(s.binding==0)++local;
        l.record(so+(j+1)*sym.size,sym,{{"name",string_add(strings,n)},{"value",s.value},{"size",s.size},
            {"info",U(s.binding<<4|s.type)},{"other",s.visibility},{"shndx",section}});
    }
    sections[symidx].off=so;sections[symidx].size=(p.symbol_count+1)*sym.size;
    sections[symidx].link=stridx;sections[symidx].info=local;
    sections[stridx].off=l.append(strings);sections[stridx].size=strings.size();
    auto relocations=object_relocs(*d,p);
    for(size_t i=0;i<relocations.size();++i) {
        auto& rows=relocations[i];if(rows.empty())continue;
        auto name=std::string(implicit?".rel":".rela")+sections[i+1].name;
        require(names.insert(name).second,"relocation section name collision");
        U off=l.reserve(mul(rel.size,rows.size()),p.bits/8);
        for(size_t j=0;j<rows.size();++j){
            auto& r=*rows[j];U info=(remap[r.symbol]<<32)|r.type;
            if(p.bits==32){
                require(r.type<=255&&remap[r.symbol]<=0xffffff,"ELF32 relocation overflow");
                info=(remap[r.symbol]<<8)|r.type;
            }
            if(implicit){
                auto& spec=relocation(*d,p.machine,r.type);
                auto old=read(View(p.sections[i].data,p.sections[i].data_size),r.offset,r.width,d->endian);
                l.field(sections[i+1].off+r.offset,r.width,(old&~relocation_mask(spec))|implicit_addend(r,spec));
                l.record(off+j*rel.size,rel,{{"offset",r.offset},{"info",info}});
            }else{
                require(p.bits==64||(r.addend>=INT32_MIN&&r.addend<=INT32_MAX),"ELF32 relocation overflow");
                U addend=p.bits==64?U(r.addend):uint32_t(r.addend);
                l.record(off+j*rel.size,rel,{{"offset",r.offset},{"info",info},{"addend",addend}});
            }
        }
        constexpr U shf_info_link=0x40;
        sections.push_back({std::move(name),implicit?9u:4u,shf_info_link,off,mul(rel.size,rows.size()),symidx,i+1,p.bits/8,rel.size});
    }
    Bytes section_names{0};std::vector<U> name_offsets{0};
    for(size_t i=1;i<sections.size();++i)name_offsets.push_back(string_add(section_names,sections[i].name));
    name_offsets.push_back(string_add(section_names,".shstrtab"));auto shstridx=sections.size();
    sections.push_back({".shstrtab",3,0,l.append(section_names),section_names.size(),0,0,1,0});
    U table=l.reserve(mul(sh.size,sections.size()),p.bits/8);
    for(size_t i=1;i<sections.size();++i){
        auto& s=sections[i];l.record(table+i*sh.size,sh,{{"name",name_offsets[i]},{"type",s.type},{"flags",s.flags},
            {"address",0},{"offset",s.off},{"size",s.size},{"link",s.link},{"info",s.info},{"alignment",s.alignment},{"entsize",s.entsize}});
    }
    l.field(0,1,127);l.field(1,1,'E');l.field(2,1,'L');l.field(3,1,'F');
    l.field(4,1,p.bits==64?2:1);l.field(5,1,p.big_endian?2:1);l.field(6,1,1);l.field(20,4,1);
    l.field(p.bits==64?48:36,4,p.flags);
    l.record(0,header,{{"type",1},{"machine",p.machine},{"shoff",table},{"ehsize",header.size},
        {"phentsize",0},{"shentsize",sh.size},{"shnum",sections.size()},{"shstr",shstridx}});
    auto result=l.finish(d);
    require(result.metadata.at("machine")==p.machine&&result.metadata.at("type")==1,"ELF metadata roundtrip mismatch");
    require(result.select(Role::section).size()==sections.size()&&result.select(Role::symbol).size()==p.symbol_count+1&&result.select(Role::relocation).size()==p.relocation_count,"ELF entity roundtrip mismatch");
    for(size_t i=0;i<p.section_count;++i){
        auto& entity=result.section(sections[i+1].name);auto raw=result.contents(entity);auto& s=p.sections[i];
        require(entity.get("size")==s.size&&raw.size()==s.data_size,"ELF payload roundtrip mismatch");
        if(raw.empty())continue;
        U cursor=0;
        if(implicit)for(auto* r:relocations[i]){
            require(std::equal(raw.begin()+cursor,raw.begin()+r->offset,s.data+cursor)&&
                read(raw,r->offset,r->width,endian)==
                    ((read(View(s.data,s.data_size),r->offset,r->width,endian)&~relocation_mask(relocation(*d,p.machine,r->type)))|implicit_addend(*r,relocation(*d,p.machine,r->type))),"ELF REL payload roundtrip mismatch");
            cursor=r->offset+r->width;
        }
        require(std::equal(raw.begin()+cursor,raw.end(),s.data+cursor),"ELF payload roundtrip mismatch");
    }
    return emit_exact(result);
}
void valid_plan(const aa_object_plan& p){
    require(p.abi_version==ARCHASM_NATIVE_ABI&&p.bits==64&&!p.big_endian,"unsupported object class");
    require(p.section_count&&p.section_count<=255&&p.sections&&p.symbol_count<=100000&&(!p.symbol_count||p.symbols)&&p.relocation_count<=100000&&(!p.relocation_count||p.relocations),"object plan count limit");
    std::set<std::string> names;
    for(size_t i=0;i<p.section_count;++i){
        auto& s=p.sections[i];require(names.insert(checked_name(s.name)).second&&s.alignment&&s.alignment<=1048576&&power2_or_zero(s.alignment)&&s.size<=limit&&s.nobits<=1,"invalid section");
        require((s.nobits?s.data_size==0:s.data_size==s.size)&&(!s.data_size||s.data),"invalid section bytes");
        require(!(s.flags&~U(7)),"unsupported COFF/Mach-O section flags");
        require(!s.nobits||!(s.flags&4),"executable zero-fill section unsupported");
    }
    names.clear();
    for(size_t i=0;i<p.symbol_count;++i){
        auto& s=p.symbols[i];require(names.insert(checked_name(s.name)).second&&s.binding<=2&&s.type<=6&&s.visibility<=3,"invalid symbol");
        if(s.section>=0){
            require(size_t(s.section)<p.section_count,"invalid symbol section");auto& a=p.sections[s.section];
            require(s.value<=a.size&&s.size<=a.size-s.value,"symbol extent");
        }else require(s.section==-2||(s.section==-1&&s.binding!=0&&!s.value&&!s.size),"invalid undefined symbol");
    }
}
void fixed_name(Layout& l,U off,std::string_view s,unsigned n){
    require(s.size()<=n,"fixed string too long");
    for(size_t i=0;i<s.size();++i)l.field(off+i,1,static_cast<unsigned char>(s[i]));
}
uint32_t coff_section_checksum(View bytes){
    // COFF section definition checksums use the reflected CRC-32 polynomial
    // with an initial value of zero and no final complement.
    uint32_t checksum=0;
    for(auto byte:bytes){
        checksum^=byte;
        for(unsigned bit=0;bit<8;++bit){
            auto polynomial=(checksum&1u)?0xedb88320u:0u;
            checksum=(checksum>>1)^polynomial;
        }
    }
    return checksum;
}
Bytes coff(const std::shared_ptr<const Descriptor>& d,const aa_object_plan& p){
    valid_plan(p);require(d->name=="coff64"&&(p.machine==0x8664||p.machine==0xaa64)&&!p.flags,"unsupported COFF target");
    auto rows=object_relocs(*d,p);Limits limits{};limits.file=limit;Layout l(Endian::little,limits);
    auto& sh=d->record("Section");auto& sr=d->record("Symbol");auto& rr=d->record("Reloc");
    auto& aux=d->record("SectionDefinition");
    l.reserve(20+p.section_count*sh.size);
    Bytes strings(4);
    auto symbol_name=[&](U off,const std::string& name){
        if(name.size()<=8)fixed_name(l,off,name,8);
        else l.record(off,sr,{{"strindex",string_add(strings,name)}});
    };
    const U first_symbol=2*p.section_count; // Each section symbol has one auxiliary slot.
    const U symbol_count=first_symbol+p.symbol_count;
    std::vector<uint32_t> checksums(p.section_count);
    for(size_t i=0;i<p.section_count;++i){
        auto& s=p.sections[i];require(s.alignment<=8192&&rows[i].size()<=65535,"COFF alignment/relocation limit");
        auto name=checked_name(s.name);U h=20+i*sh.size;
        if(name.size()<=8)fixed_name(l,h,name,8);
        else fixed_name(l,h,"/"+std::to_string(string_add(strings,name)),8);
        U data=s.nobits?0:l.append(View(s.data,s.data_size),s.alignment);
        U ro=rows[i].empty()?0:l.reserve(rows[i].size()*rr.size,4);
        for(size_t j=0;j<rows[i].size();++j){
            auto& r=*rows[i][j];auto& spec=relocation(*d,p.machine,r.type);
            auto old=read(View(s.data,s.data_size),r.offset,r.width,d->endian);
            l.field(data+r.offset,r.width,(old&~relocation_mask(spec))|implicit_addend(r,spec));
            l.record(ro+j*rr.size,rr,{{"offset",r.offset},{"symbol",first_symbol+r.symbol},{"type",r.type}});
        }
        if(!s.nobits)checksums[i]=coff_section_checksum(slice(l.bytes(),data,s.size));
        unsigned flags=(s.flags&4?0x60000020u:s.nobits?0x40000080u:0x40000040u)|
            (s.flags&1?0x80000000u:0u)|(unsigned(std::countr_zero(s.alignment)+1)<<20);
        l.record(h,sh,{{"size",s.size},{"offset",data},{"reloc",ro},{"nreloc",rows[i].size()},{"flags",flags}});
    }
    U symoff=l.reserve(sr.size*symbol_count,4);
    for(size_t i=0;i<p.section_count;++i){
        U off=symoff+2*i*sr.size;
        symbol_name(off,p.sections[i].name);
        l.record(off,sr,{{"section",i+1},{"storage",3},{"aux",1}});
        l.record(off+sr.size,aux,{{"length",p.sections[i].size},{"nreloc",rows[i].size()},
            {"checksum",checksums[i]},{"number",i+1}});
    }
    for(size_t i=0;i<p.symbol_count;++i){
        auto& s=p.symbols[i];require(s.binding<=1&&!s.visibility&&s.type!=6,"COFF weak/visibility/TLS symbols unsupported");
        U off=symoff+(first_symbol+i)*sr.size;
        symbol_name(off,s.name);
        l.record(off,sr,{{"value",s.value},{"section",s.section==-2?65535u:s.section==-1?0u:U(s.section)+1},
            {"type",s.type==2?32u:0u},{"storage",s.binding?2u:3u}});
    }
    put(strings,0,4,strings.size(),Endian::little);l.append(strings);
    l.field(0,2,p.machine);l.field(2,2,p.section_count);l.field(8,4,symoff);l.field(12,4,symbol_count);
    auto result=l.finish(d);
    require(result.select(Role::section).size()==p.section_count&&result.select(Role::symbol).size()==p.section_count+p.symbol_count&&result.select(Role::relocation).size()==p.relocation_count,"COFF entity mismatch");
    return emit_exact(result);
}
Bytes macho(const std::shared_ptr<const Descriptor>& d,const aa_object_plan& p){
    valid_plan(p);require(d->name=="macho64le"&&(p.machine==0x01000007||p.machine==0x0100000c)&&!p.flags,"unsupported Mach-O target");
    auto rows=object_relocs(*d,p);Limits limits{};limits.file=limit;Layout l(Endian::little,limits);
    auto& sh=d->record("Section");auto& seg=d->record("Segment");auto& symcmd=d->record("SymCommand");auto& sym=d->record("Nlist");auto& rr=d->record("Relocation");
    auto& dysym=d->record("DysymCommand");
    U cmdsize=seg.size+p.section_count*sh.size,sc=32+cmdsize,dc=sc+symcmd.size;
    l.reserve(dc+dysym.size);
    U fileoff=l.bytes().size(),address=0;
    std::vector<U> addresses(p.section_count),offsets(p.section_count);
    // Keep section ordinals stable. In the segment image, file-backed sections
    // precede zero-fill and use the same padding for file and virtual offsets.
    for(size_t i=0;i<p.section_count;++i){
        auto& s=p.sections[i];if(s.nobits)continue;
        addresses[i]=align(address,s.alignment);
        l.reserve(addresses[i]-address);
        offsets[i]=l.append(View(s.data,s.data_size));
        address=add(addresses[i],s.size);
    }
    U filesz=address;
    std::set<std::pair<std::string,std::string>> section_names;
    for(size_t i=0;i<p.section_count;++i){
        auto& s=p.sections[i];
        if(s.nobits){addresses[i]=align(address,s.alignment);address=add(addresses[i],s.size);}
        auto name=checked_name(s.name);name=name==".rodata"?"__const":name.starts_with(".")?"__"+name.substr(1):name;
        const char* segment=s.flags&1?"__DATA":"__TEXT";
        require(section_names.emplace(segment,name).second&&name.size()<=16,"Mach-O section name collision/length");
        U h=32+seg.size+i*sh.size;fixed_name(l,h,name,16);fixed_name(l,h+16,segment,16);
        U flags=s.nobits?1u:s.flags&4?0x80000400u:0u;
        l.record(h,sh,{{"address",addresses[i]},{"size",s.size},{"offset",offsets[i]},{"alignment",U(std::countr_zero(s.alignment))},{"flags",flags}});
    }
    // LC_DYSYMTAB partitions the symbol table by class. External relocations
    // always use indices into the reordered table, including local targets.
    auto symbol_class=[](const aa_symbol& symbol){
        return symbol.section==-1?2u:symbol.binding?1u:0u;
    };
    U counts[3]={};
    std::vector<size_t> order(p.symbol_count),remap(p.symbol_count);
    std::iota(order.begin(),order.end(),0);
    std::stable_sort(order.begin(),order.end(),[&](size_t a,size_t b){
        auto& lhs=p.symbols[a];auto& rhs=p.symbols[b];
        auto lc=symbol_class(lhs),rc=symbol_class(rhs);
        if(lc!=rc)return lc<rc;
        return lc!=0&&std::string_view(lhs.name)<std::string_view(rhs.name);
    });
    for(size_t j=0;j<order.size();++j){
        remap[order[j]]=j;
        ++counts[symbol_class(p.symbols[order[j]])];
    }
    for(size_t i=0;i<p.section_count;++i){
        if(rows[i].empty())continue;
        U ro=l.reserve(rr.size*rows[i].size(),4);
        // Mach-O symbolic relocation records; descending address order.
        std::reverse(rows[i].begin(),rows[i].end());
        for(size_t j=0;j<rows[i].size();++j){
            auto& r=*rows[i][j];auto& spec=relocation(*d,p.machine,r.type);
            require(r.type<16&&r.offset<=INT32_MAX&&remap[r.symbol]<0x1000000,"unsupported Mach-O relocation");
            auto old=read(View(p.sections[i].data,p.sections[i].data_size),r.offset,r.width,d->endian);
            l.field(offsets[i]+r.offset,r.width,(old&~relocation_mask(spec))|implicit_addend(r,spec));
            U info=U(remap[r.symbol])|(U(spec.p==-1)<<24)|(U(std::countr_zero(r.width))<<25)|(U(1)<<27)|(U(r.type)<<28);
            l.record(ro+j*rr.size,rr,{{"address",r.offset},{"info",info}});
        }
        l.record(32+seg.size+i*sh.size,sh,{{"reloc",ro},{"nreloc",rows[i].size()}});
    }
    Bytes strings{0};U so=l.reserve(sym.size*p.symbol_count,8);
    for(size_t j=0;j<order.size();++j){
        auto& s=p.symbols[order[j]];require(s.type!=6,"Mach-O TLS symbol unsupported");
        U type=s.section>=0?0xe:s.section==-2?2:0;U value=s.value,sect=0,desc=0;
        if(s.section>=0){sect=U(s.section)+1;value=add(addresses[s.section],s.value);}
        if(s.binding)type|=1;
        if(s.visibility==2&&s.binding)type|=0x10;else require(s.visibility==0,"unsupported Mach-O visibility");
        if(s.binding==2)desc=s.section==-1?0x40:0x80;
        l.record(so+j*sym.size,sym,{{"strx",string_add(strings,checked_name(s.name))},{"type",type},{"sect",sect},{"desc",desc},{"value",value}});
    }
    U stro=l.append(strings);
    l.field(0,4,0xfeedfacf);l.field(4,4,p.machine);l.field(8,4,p.machine==0x01000007?3:0);
    l.field(12,4,1);l.field(16,4,3);l.field(20,4,cmdsize+symcmd.size+dysym.size);
    l.record(32,seg,{{"cmd",25},{"size",cmdsize},{"memsz",address},{"offset",fileoff},{"filesz",filesz},{"nsects",p.section_count}});
    l.field(32+56,4,7);l.field(32+60,4,7);
    l.record(sc,symcmd,{{"cmd",2},{"size",symcmd.size},{"symoff",so},{"count",p.symbol_count},{"stroff",stro},{"strsize",strings.size()}});
    l.record(dc,dysym,{{"cmd",11},{"size",dysym.size},{"ilocal",0},{"nlocal",counts[0]},
        {"iextdef",counts[0]},{"nextdef",counts[1]},{"iundef",counts[0]+counts[1]},{"nundef",counts[2]}});
    auto result=l.finish(d);
    require(result.select(Role::section).size()==p.section_count&&result.select(Role::symbol).size()==p.symbol_count&&result.select(Role::relocation).size()==p.relocation_count,"Mach-O entity mismatch");
    return emit_exact(result);
}

}
struct aa_syntax {
    firestone::lr::LRParser parser;
    std::vector<firestone::lr::Symbol> rules;
    aa_syntax(firestone::lr::Grammar g,std::vector<firestone::lr::Symbol> r):parser(g),rules(std::move(r)){}
};
extern "C" {
aa_syntax* aa_syntax_compile(const aa_syntax_rule* rows,size_t count){
    aa_syntax* out=nullptr;
    auto status=guard([&]{
        require(rows&&count&&count<=512,"syntax profile rule count");
        firestone::lr::Grammar g;auto start=g.nonterminal("instruction");g.setStart(start);
        std::vector<firestone::lr::Symbol> rules;
        size_t total=0;
        for(size_t i=0;i<count;++i){
            require(rows[i].tokens&&rows[i].count>0&&rows[i].count<=128&&
                (total+=rows[i].count)<=4096,"syntax profile token limit");
            auto rule=g.nonterminal("form_"+std::to_string(i));rules.push_back(rule);
            std::vector<firestone::lr::Symbol> rhs;
            for(size_t j=0;j<rows[i].count;++j)rhs.push_back(g.terminal(checked_name(rows[i].tokens[j])));
            g.addProduction(start,{rule});g.addProduction(rule,std::move(rhs));
        }
        out=new aa_syntax(std::move(g),std::move(rules));
    });
    return status?nullptr:out;
}
void aa_syntax_free(aa_syntax* p){delete p;}
int aa_syntax_match(const aa_syntax* p,const char*const* tokens,size_t count,size_t* result){
    bool matched=false;
    auto status=guard([&]{
        require(p&&result&&count<=128&&(!count||tokens),"invalid syntax query");
        auto& g=p->parser.table().grammar();std::vector<firestone::lr::Symbol> input;
        for(size_t i=0;i<count;++i){
            auto tok=g.findTerminal(checked_name(tokens[i]));if(!tok)return;
            input.push_back(*tok);
        }
        auto tree=p->parser.parse(input);if(!tree)return;
        require(tree->children.size()==1,"unexpected syntax derivation");
        auto it=std::find(p->rules.begin(),p->rules.end(),tree->children[0].symbol);
        require(it!=p->rules.end(),"invalid syntax derivation");
        *result=size_t(it-p->rules.begin());matched=true;
    });
    return status?2:matched?0:1;
}
unsigned aa_native_abi_version(void){return ARCHASM_NATIVE_ABI;}
const char* aa_native_error(void){return error.c_str();}
void aa_buffer_free(aa_buffer* b){if(b){std::free(b->data);b->data=nullptr;b->size=0;}}
int aa_debug_line(const aa_debug_row* rows,size_t count,unsigned addr,int big,aa_buffer* out,aa_buffer* fixups){
    return guard([&]{
        require(out&&fixups&&count<=100000&&(!count||rows)&&(big==0||big==1),"invalid DWARF request");
        std::map<uint32_t,qdwarf::SourceSequence> grouped;
        for(size_t i=0;i<count;++i){
            auto& r=rows[i];auto& g=grouped[r.section];
            if(g.rows.empty()){g.section=r.section;g.size=r.section_size;}
            require(g.size==r.section_size&&r.file,"invalid DWARF sequence");
            g.rows.push_back({r.offset,r.file,r.line,r.column});
        }
        std::vector<qdwarf::SourceSequence> sequences;
        for(auto& [key,seq]:grouped){(void)key;sequences.push_back(std::move(seq));}
        auto table=qdwarf::write_line_table(sequences,addr,bool(big));
        std::vector<aa_debug_fixup> f;
        for(auto& x:table.fixups){aa_debug_fixup row{};row.section=x.section;row.offset=x.offset;f.push_back(row);}
        output(table.bytes,out);
        try{output(View(reinterpret_cast<const uint8_t*>(f.data()),f.size()*sizeof(aa_debug_fixup)),fixups);}
        catch(...){aa_buffer_free(out);throw;}
    });
}
int aa_preprocess(const char* source,size_t size,const char* name,const char* root,const aa_define* defs,size_t count,aa_buffer* out){
    return guard([&]{
        require(source&&size<=1u<<20&&count<=4096&&(!count||defs)&&out,"invalid preprocessing input");
        moonstone::qmr::Options options;options.codec=moonstone::qmr::Codec::Plain;
        if(root&&*root)options.resolver=moonstone::qmr::filesystem_resolver(root,options.limits.max_template_bytes);
        moonstone::qmr::Context context;
        for(size_t i=0;i<count;++i){
            auto key=checked_name(defs[i].name);moonstone::qmr::Value val;
            if(defs[i].kind==0){require(defs[i].text,"missing string definition");val=moonstone::qmr::Value(defs[i].text);}
            else if(defs[i].kind==1)val=moonstone::qmr::Value(defs[i].integer);
            else if(defs[i].kind==2)val=moonstone::qmr::Value(bool(defs[i].integer));
            else throw Error("invalid definition type");
            require(context.emplace(std::move(key),std::move(val)).second,"duplicate QMR define");
        }
        auto rendered=moonstone::qmr::Engine(options).render(std::string_view(source,size),context,name?name:"<assembly>");
        output(View(reinterpret_cast<const uint8_t*>(rendered.data()),rendered.size()),out);
    });
}
int aa_relocation_type(const char* path,unsigned machine,unsigned width,int relative,int sign,unsigned* out){
    return guard([&]{
        require(out&&(relative==0||relative==1)&&(sign==0||sign==1),"invalid relocation query");auto d=descriptor(path);
        const Reloc* selected=nullptr;
        for(auto& r:d->relocations)if(!r.instruction&&r.machine==machine&&r.width==width&&r.sign==bool(sign)&&r.s==1&&r.a==1&&r.p==(relative?-1:0)){
            require(!selected,"ambiguous relocation policy");selected=&r;
        }
        require(selected&&selected->id<=UINT32_MAX,"no compatible ArchBFO relocation policy");*out=unsigned(selected->id);
    });
}
int aa_relocate_word(const char* path,unsigned machine,unsigned type,unsigned paired_type,U word,U symbol,I addend,U place,U* result){
    return guard([&]{require(result,"missing relocation output");auto d=descriptor(path);auto& spec=relocation(*d,machine,type);
        require(spec.width==8||word<(U(1)<<(spec.width*8)),"relocation word extent");
        validate_relocation_template(spec,word);
        U encoded=paired_type?paired_relocation_value(spec,relocation(*d,machine,paired_type),symbol,addend,place):relocation_value(spec,symbol,addend,place);
        require(!(encoded&~relocation_mask(spec)),"relocation value outside field");
        *result=(word&~relocation_mask(spec))|encoded;
    });
}
int aa_emit_elf(const char* path,const aa_object_plan* plan,aa_buffer* out){return guard([&]{require(plan&&out,"missing object plan");auto bytes=elf(descriptor(path),*plan);output(bytes,out);});}
int aa_emit_coff(const char* path,const aa_object_plan* plan,aa_buffer* out){return guard([&]{require(plan&&out,"missing object plan");auto bytes=coff(descriptor(path),*plan);output(bytes,out);});}
int aa_emit_macho(const char* path,const aa_object_plan* plan,aa_buffer* out){return guard([&]{require(plan&&out,"missing object plan");auto bytes=macho(descriptor(path),*plan);output(bytes,out);});}
int aa_verify_object(const char* path,const uint8_t* bytes,size_t size){return guard([&]{require(bytes&&size<=limit,"invalid object bytes");auto d=descriptor(path);(void)decode(d,Bytes(bytes,bytes+size));});}
}
