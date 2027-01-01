#include <archlld/link.hpp>
#include <archlld/debug.hpp>
#include <archbfo/bfoir.hpp>
#include <openssl/sha.h>
#include <set>
#include <tuple>

namespace archlld {
namespace {
using namespace archbfo;
constexpr U page=4096, abs_index=0xfff1, common_index=0xfff2;
using SymKey=std::pair<U,U>;
using Ref=std::pair<size_t,SymKey>;
struct Wire {
    Bytes bytes;
    void number(U n) {for(unsigned i=0;i<8;i++){bytes.push_back(n&255);n>>=8;}}
    void blob(View data){number(data.size());if(!data.empty())bytes.insert(bytes.end(),data.begin(),data.end());}
    void text(std::string_view s){blob(View(reinterpret_cast<const uint8_t*>(s.data()),s.size()));}
    void ints(const std::map<std::string,U,std::less<>>& m){number(m.size());for(auto& [k,v]:m){text(k);number(v);}}
    std::string key()const{
        unsigned char digest[SHA256_DIGEST_LENGTH];
        require(SHA256(bytes.data(),bytes.size(),digest)!=nullptr,"cache hash failed");
        std::string result;constexpr char hex[]="0123456789abcdef";
        for(auto c:digest){result+=hex[c>>4];result+=hex[c&15];}return result;
    }
};
struct Reader {
    View bytes;U strings_left;
    U number(){auto n=read(bytes,0,8,Endian::little);bytes=bytes.subspan(8);return n;}
    std::string text(){auto n=number();require(n<=strings_left,"cached string budget");strings_left-=n;auto s=as_text(slice(bytes,0,n));bytes=bytes.subspan(n);return s;}
    U count(U max){auto n=number();require(n<=max&&n<=bytes.size()/8,"cached count limit");return n;}
    std::map<std::string,U,std::less<>> ints(){std::map<std::string,U,std::less<>> v;for(U n=count(UINT64_MAX);n--;){auto k=text();require(v.emplace(std::move(k),number()).second,"duplicate cached field");}return v;}
};
Object open_cached(const Registry& r,const Bytes& data,std::string_view kind,const Limits& limits,
                   const LinkCache* cache,IncrementalStats& stats,bool top){
    std::string key;
    if(cache){
        Wire w;w.text("archlld-parsed-v2");w.text(kind);
        w.number(limits.file);w.number(limits.rows);w.number(limits.descriptor);w.number(limits.operations);w.number(limits.strings);
        w.blob(encode_bfoir(*r.get(kind)));w.blob(data);key=w.key();
        if(auto hit=cache->load(key)){
            Reader rd{*hit,hit->size()};require(rd.text()=="ALC2","cached parse version");
            Object obj;obj.format=r.get(kind);obj.native=std::make_shared<const Bytes>(data);obj.metadata=rd.ints();
            for(U n=rd.count(limits.rows);n--;){
                Entity e;U role=rd.number();require(role<=U(Role::member),"cached role");e.role=Role(role);e.table=rd.text();
                e.row=rd.number();e.parent=rd.number();e.source_offset=rd.number();e.integers=rd.ints();
                for(U k=rd.count(UINT64_MAX);k--;){auto name=rd.text(),value=rd.text();require(e.strings.emplace(std::move(name),std::move(value)).second,"duplicate cached string");}
                if(e.role==Role::section||e.role==Role::segment||e.role==Role::member){(void)obj.contents(e);require(power2_or_zero(e.get("alignment")),"cached alignment");}
                obj.entities.push_back(std::move(e));
            }
            require(rd.bytes.empty(),"cached parse trailing bytes");++stats.parsed_hits;if(top)++stats.input_hits;return obj;
        }
    }
    auto obj=r.open(data,kind,limits);
    if(cache){
        Wire w;w.text("ALC2");w.ints(obj.metadata);w.number(obj.entities.size());
        for(auto& e:obj.entities){w.number(U(e.role));w.text(e.table);w.number(e.row);w.number(e.parent);w.number(e.source_offset);w.ints(e.integers);w.number(e.strings.size());for(auto& [k,v]:e.strings){w.text(k);w.text(v);}}
        cache->save(key,w.bytes);++stats.parsed_misses;if(top)++stats.input_misses;
    }
    return obj;
}
struct Parsed {
    std::string name;
    Object object;
    std::map<U,const Entity*> sections;
    std::map<SymKey,const Entity*> symbols;
    std::map<U,size_t> placements;
};
const Entity& find_section(const Parsed& p,U index) {
    auto it=p.sections.find(index);
    require(it!=p.sections.end(),"invalid section index");
    return *it->second;
}
const Entity& find_symbol(const Parsed& p,SymKey key) {
    auto it=p.symbols.find(key);
    require(it!=p.symbols.end(),"invalid symbol-table index");
    return *it->second;
}
// GNU as 2.47 emits informational x86 *_USED properties by default. These
// do not impose loader requirements, unlike *_NEEDED and FEATURE_1_AND.
// Accept only their exact, well-formed encoding; never silently discard
// unknown or security-relevant properties.
void validate_used_note(const Object& object,const Entity& section) {
    require(section.text("name")==".note.gnu.property"&&section.get("flags")==2&&
            section.get("alignment")==8&&section.get("link")==0&&section.get("info")==0&&
            section.get("entsize")==0,"unsupported allocated note section");
    auto data=object.contents(section);
    require(data.size()>=16&&read(data,0,4,Endian::little)==4&&
            read(data,8,4,Endian::little)==5&&read(data,12,4,Endian::little)==0x00554e47,
            "malformed GNU property note");
    U size=read(data,4,4,Endian::little);
    require(size==data.size()-16&&size!=0&&size%16==0,"malformed GNU property descriptor");
    std::set<U> seen;
    for(U pos=16;pos<data.size();pos+=16) {
        U type=read(data,pos,4,Endian::little);
        require((type==0xc0010001||type==0xc0010002)&&seen.insert(type).second&&
                read(data,pos+4,4,Endian::little)==4&&read(data,pos+12,4,Endian::little)==0,
                "unsupported or malformed GNU property");
    }
}
Parsed parse(const Registry& r,const Input& input,const Limits& limits,const LinkCache* cache,IncrementalStats& stats,bool top) {
    Parsed p{input.name,open_cached(r,input.bytes,"elf64le",limits,cache,stats,top),{},{},{}};
    require(p.object.metadata.at("machine")==62&&p.object.metadata.at("type")==1,
            "only AMD64 ELF64 relocatables accepted");
    require(p.object.metadata.at("phcount")==0,"relocatable has program headers");
    for(auto* s:p.object.select(Role::section)) {
        auto id=s->get("index");
        require(p.sections.emplace(id,s).second,"duplicate section index");
        auto flags=s->get("flags");
        if(flags&2) {
            require(!(flags&(0x400|0x800|0x200)),"TLS, compressed and COMDAT alloc sections unsupported");
            require((flags&5)!=5,"writable executable input rejected");
            require(s->text("name")!=".note.gnu.property"||s->get("type")==7,
                    "invalid GNU property section type");
            if(s->get("type")==7)validate_used_note(p.object,*s);
            require(s->get("type")==1||s->get("type")==7||s->get("type")==8||
                    s->get("type")==14||s->get("type")==15||s->get("type")==16,
                    "unsupported allocated section type "+std::to_string(s->get("type"))+" in "+input.name+":"+std::string(s->text("name")));
        }
        if(s->text("name")==".note.GNU-stack")
            require(!(flags&4),"executable stack requested");
    }
    for(auto* s:p.object.select(Role::symbol)) {
        require(p.symbols.emplace(SymKey{s->get("symbol_table"),s->get("index")},s).second,
                "duplicate symbol index");
        U sec=s->get("section"),bind=s->get("binding"),kind=s->get("type");
        require(bind<=2,"unsupported symbol binding");
        if(sec&&sec!=abs_index&&sec!=common_index) {
            auto& target=find_section(p,sec);
            if(target.get("flags")&2) {
                require(kind==0||kind==1||kind==2||kind==3,"unsupported allocated symbol type");
                require(s->get("value")<=target.get("size")&&
                        s->get("size")<=target.get("size")-s->get("value"),"symbol crosses section");
            }
        }
        if(sec==common_index) {
            require(bind!=0 && power2_or_zero(s->get("value")),"invalid common symbol");
            require(!s->text("name").empty(),"unnamed common symbol");
        }
    }
    for(auto* rel:p.object.select(Role::relocation))if(rel->get("type")) {
        auto& target=find_section(p,rel->get("section"));
        require(target.get("type")!=7||!(target.get("flags")&2),
                "relocations against GNU property notes unsupported");
    }
    return p;
}
bool defined(const Entity& s) {return s.get("section")!=0;}
unsigned strength(const Entity& s) {
    if(!defined(s))return 0;
    if(s.get("binding")==2)return 1;
    if(s.get("section")==common_index)return 2;
    return 3;
}
using Globals=std::map<std::string,Ref,std::less<>>;
Globals globals(const std::vector<Parsed>& objects) {
    Globals out;
    for(size_t i=0;i<objects.size();++i)for(auto [key,s]:objects[i].symbols) {
        if(!s->get("binding")||!defined(*s)||s->text("name").empty())continue;
        auto name=std::string(s->text("name"));
        auto [it,inserted]=out.emplace(name,Ref{i,key});
        if(inserted)continue;
        auto [old,k]=it->second;
        auto& previous=find_symbol(objects[old],k);
        auto a=strength(previous),b=strength(*s);
        require(!(a==3&&b==3),"multiple strong definitions: "+name);
        if(b>a)it->second={i,key};
    }
    return out;
}
std::set<std::string,std::less<>> needed(const std::vector<Parsed>& objects,const Globals& g,
                                           std::string_view entry) {
    std::set<std::string,std::less<>> result;
    if(!g.contains(entry))result.emplace(entry);
    for(auto& p:objects)for(auto [key,s]:p.symbols) {
        (void)key;
        if(!defined(*s)&&s->get("binding")==1&&!s->text("name").empty()&&!g.contains(s->text("name")))
            result.emplace(s->text("name"));
    }
    return result;
}
bool wanted(const Parsed& p,const std::set<std::string,std::less<>>& names) {
    for(auto [key,s]:p.symbols) {
        (void)key;
        if(defined(*s)&&s->get("binding")&&names.contains(s->text("name")))return true;
    }
    return false;
}
std::string trim(std::string name) {
    while(!name.empty()&&(name.back()==' '||name.back()=='/'))name.pop_back();
    return name;
}
void append_input(const Registry& registry,const Input& input,const LinkOptions& opts,
                  std::vector<Parsed>& objects,const LinkCache* cache,IncrementalStats& stats) {
    if(!matches(*registry.get("ar"),input.bytes,opts.limits)) {
        objects.push_back(parse(registry,input,opts.limits,cache,stats,true));
        (void)globals(objects);return;
    }
    auto archive=open_cached(registry,input.bytes,"ar",opts.limits,cache,stats,true);
    std::vector<Parsed> candidates;
    View names{};
    for(auto* e:archive.select(Role::member))if(e->text("name")=="//")names=archive.contents(*e);
    for(auto* e:archive.select(Role::member)) {
        auto name=std::string(e->text("name"));
        if(name=="/"||name=="//"||name=="/SYM64/"||name.starts_with("__.SYMDEF"))continue;
        auto data=archive.contents(*e);
        if(name.starts_with("#1/")) {
            auto suffix=name.substr(3);
            require(!suffix.empty()&&suffix.find_first_not_of("0123456789")==std::string::npos,"bad BSD archive name");
            U n=std::stoull(suffix);
            name=as_text(slice(data,0,n));data=data.subspan(n);
            while(!name.empty()&&name.back()==0)name.pop_back();
        } else if(name.size()>1&&name[0]=='/'&&name[1]>='0'&&name[1]<='9') {
            auto suffix=name.substr(1);
            require(suffix.find_first_not_of("0123456789")==std::string::npos,"bad GNU archive name");
            U n=std::stoull(suffix);require(n<names.size(),"archive name offset outside table");
            size_t end=n;while(end<names.size()&&names[end]!='\n'&&names[end]!=0)++end;
            require(end<names.size(),"unterminated archive name");
            name=as_text(names.subspan(n,end-n));
        }
        name=trim(name);
        require(!name.empty(),"empty archive member name");
        candidates.push_back(parse(registry,{input.name+"("+name+")",Bytes(data.begin(),data.end())},opts.limits,cache,stats,false));
    }
    std::vector<bool> used(candidates.size());
    bool progress=true;
    while(progress) {
        progress=false;
        for(size_t i=0;i<candidates.size();++i)if(!used[i]) {
            auto gs=globals(objects);
            if(wanted(candidates[i],needed(objects,gs,opts.entry))) {
                objects.push_back(std::move(candidates[i]));used[i]=true;progress=true;
                (void)globals(objects);
            }
        }
    }
}
unsigned segment_flags(U section_flags) {
    return 4u|((section_flags&1)?2u:0u)|((section_flags&4)?1u:0u);
}
}
static LinkResult run_link(const Registry& registry,const std::vector<Input>& inputs,const LinkOptions& opts,const LinkCache* cache) {
    IncrementalStats stats;
    require(!inputs.empty(),"no linker inputs");
    require(opts.base>=page&&opts.base%page==0&&opts.base<0x800000000000ULL,"image base must be a canonical page-aligned user address");
    for(auto& [name,a]:opts.section_alignment)require(!name.empty()&&a&&power2_or_zero(a)&&a<=page,"invalid section alignment override");
    require(!opts.entry.empty(),"missing entry symbol");
    U totalInput=0;
    for(auto& in:inputs) {
        totalInput=add(totalInput,in.bytes.size());
        require(totalInput<=opts.limits.file,"aggregate input limit");
    }
    std::vector<Parsed> objects;
    if(opts.relocatable) {
        require(inputs.size()==1&&opts.section_alignment.empty()&&opts.retain_sections.empty()&&opts.section_order.empty()&&!opts.gc_sections,"relocatable mode currently preserves one ELF64 object exactly");
        (void)parse(registry,inputs.front(),opts.limits,cache,stats,true);
        LinkResult out;out.image=inputs.front().bytes;out.inputs.push_back(inputs.front().name);out.cache=stats;return out;
    }
    for(auto& input:inputs)append_input(registry,input,opts,objects,cache,stats);
    auto gs=globals(objects);
    require(gs.contains(opts.entry),"undefined entry symbol");
    LinkResult out;
    using SectionRef=std::pair<size_t,U>;
    std::set<SectionRef> live;
    std::vector<SectionRef> queue;
    auto mark=[&](size_t i,U index) {
        if(!index||index==abs_index||index==common_index)return;
        auto& section=find_section(objects[i],index);
        if((section.get("flags")&2)&&live.emplace(i,index).second)queue.emplace_back(i,index);
    };
    std::set<std::string,std::less<>> requested,available;
    for(auto& name:opts.retain_sections)require(!name.empty()&&requested.insert(name).second,"duplicate/empty retained section");
    std::map<std::string,size_t,std::less<>> priority;
    for(auto& name:opts.section_order) {
        require(!name.empty()&&priority.emplace(name,priority.size()).second,"duplicate/empty ordered section");
        requested.insert(name);
    }
    for(auto& [name,a]:opts.section_alignment){(void)a;requested.insert(name);}
    std::map<SectionRef,std::vector<const Entity*>> edges;
    for(size_t i=0;i<objects.size();++i) {
        auto& p=objects[i];out.inputs.push_back(p.name);
        for(auto [index,s]:p.sections) {
            U flags=s->get("flags");if(!(flags&2))continue;
            available.emplace(s->text("name"));
            // Retain every non-code section (including constructor tables,
            // unwind metadata and data whose addresses may be observed).
            if(!opts.gc_sections || !(flags&4) || (flags&0x200000) ||
               requested.contains(s->text("name")))mark(i,index);
        }
        // All named global/weak definitions are roots, not merely the winner.
        for(auto [key,s]:p.symbols) {
            (void)key;
            if(defined(*s)&&s->get("binding"))mark(i,s->get("section"));
        }
        for(auto* r:p.object.select(Role::relocation))
            if(r->get("type"))edges[{i,r->get("section")}].push_back(r);
    }
    for(auto& name:requested)require(available.contains(name),"requested section not allocated");
    // Closure of explicit object relocation edges. A non-local reference
    // follows the chosen global definition; local references retain their
    // exact input-scoped target. Nonrelocation address guesses are prohibited.
    for(size_t step=0;step<queue.size();++step) {
        auto [i,index]=queue[step];
        auto found=edges.find({i,index});if(found==edges.end())continue;
        for(auto* r:found->second) {
            auto* sym=&find_symbol(objects[i],{r->get("symbol_table"),r->get("symbol")});
            size_t provider=i;
            if(sym->get("binding")&&!sym->text("name").empty())
                if(auto global=gs.find(sym->text("name"));global!=gs.end()) {
                    provider=global->second.first;
                    sym=&find_symbol(objects[provider],global->second.second);
                }
            mark(provider,sym->get("section"));
        }
    }
    std::map<std::string,std::pair<U,U>,std::less<>> commons;
    for(auto& p:objects)for(auto [key,s]:p.symbols) {
        (void)key;
        if(s->get("section")!=common_index)continue;
        auto& v=commons[std::string(s->text("name"))];
        v.first=std::max(v.first,s->get("size"));v.second=std::max(v.second,std::max<U>(1,s->get("value")));
    }
    // A separate read-only header mapping and page-separated permission groups
    // prevent writable/executable page sharing. Materialized NOBITS simplifies
    // file range verification and provides deterministic zero-filled content.
    U cursor=page;
    out.image.resize(page);
    out.segments.push_back({opts.base,0,page,page,4});
    std::map<std::string,U,std::less<>> common_address;
    std::set<std::string,std::less<>> applied_overrides;
    auto reserve=[&](U size,U alignment){
        require(alignment<=page,"section/common alignment greater than loader page");
        cursor=align(cursor,alignment); U at=cursor;cursor=add(cursor,size);
        require(cursor<=opts.limits.file&&cursor<=SIZE_MAX&&add(opts.base,cursor)<=0x800000000000ULL,"output size or canonical address limit");
        out.image.resize(cursor);return at;
    };
    for(unsigned flags:{5u,4u,6u}) {
        U start=reserve(0,page);
        bool has=false;
        std::vector<SectionRef> placements;
        for(size_t i=0;i<objects.size();++i)for(auto [index,s]:objects[i].sections) {
            auto f=s->get("flags");if(!(f&2)||segment_flags(f)!=flags)continue;
            if(!live.contains({i,index})) {
                out.discarded_sections.push_back({objects[i].name,std::string(s->text("name")),index,0,0,
                                                  s->get("size"),std::max<U>(1,s->get("alignment")),flags});
                continue;
            }
            placements.emplace_back(i,index);
        }
        auto rank=[&](SectionRef x) {
            auto name=find_section(objects[x.first],x.second).text("name");
            auto it=priority.find(name);return it==priority.end()?priority.size():it->second;
        };
        std::stable_sort(placements.begin(),placements.end(),[&](SectionRef a,SectionRef b){return rank(a)<rank(b);});
        for(auto [i,index]:placements) {
            auto& p=objects[i];auto* s=&find_section(p,index);
            U alignment=std::max<U>(1,s->get("alignment")),size=s->get("size");
            if(auto override=opts.section_alignment.find(s->text("name"));override!=opts.section_alignment.end()) {
                alignment=std::max(alignment,override->second);applied_overrides.insert(override->first);
            }
            U off=reserve(size,alignment);
            auto view=p.object.contents(*s);
            require(view.empty()||view.size()==size,"section payload mismatch");
            if(!cache)std::copy(view.begin(),view.end(),out.image.begin()+off);
            p.placements.emplace(index,out.sections.size());
            out.sections.push_back({p.name,std::string(s->text("name")),index,add(opts.base,off),off,size,alignment,flags});
            has|=size!=0;
        }
        if(flags==6)for(auto& [name,dim]:commons) {
            auto [i,key]=gs.at(name);
            if(find_symbol(objects[i],key).get("section")!=common_index)continue;
            auto off=reserve(dim.first,dim.second);
            common_address[name]=add(opts.base,off);has|=dim.first!=0;
            out.sections.push_back({"<common>",name,0,add(opts.base,off),off,dim.first,dim.second,flags});
        }
        if(has)out.segments.push_back({add(opts.base,start),start,cursor-start,cursor-start,flags});
    }
    require(applied_overrides.size()==opts.section_alignment.size(),"alignment override has no allocated section");
    auto resolve=[&](size_t i,const Entity& symbol)->std::pair<U,std::string> {
        auto* s=&symbol;
        if(s->get("binding")&&!s->text("name").empty()) {
            auto it=gs.find(s->text("name"));
            if(it!=gs.end()){i=it->second.first;s=&find_symbol(objects[i],it->second.second);}
        }
        U sec=s->get("section");
        if(sec==abs_index)return {s->get("value"),objects[i].name};
        if(sec==common_index)return {common_address.at(std::string(s->text("name"))),objects[i].name};
        if(sec==0) {
            require(s->get("binding")==2||s->get("index")==0,"undefined symbol: "+std::string(s->text("name")));
            return {0,""};
        }
        auto it=objects[i].placements.find(sec);
        require(it!=objects[i].placements.end(),"symbol refers to nonallocated section");
        return {add(out.sections[it->second].address,s->get("value")),objects[i].name};
    };
    for(auto& [name,ref]:gs) {
        auto [i,key]=ref;auto& sym=find_symbol(objects[i],key);
        U sec=sym.get("section");
        if(sec!=abs_index&&sec!=common_index&&!objects[i].placements.contains(sec))continue;
        auto [address,provider]=resolve(i,sym);
        out.symbols.push_back({name,provider,address,sec==common_index?commons.at(name).first:sym.get("size"),
                               unsigned(sym.get("binding")),sec==abs_index,sec==common_index});
    }
    for(size_t i=0;i<objects.size();++i)for(auto [key,s]:objects[i].symbols) {
        (void)key;
        auto sec=s->get("section");
        if(s->get("binding")||s->text("name").empty()||
           (sec!=abs_index&&!objects[i].placements.contains(sec)))continue;
        auto [address,provider]=resolve(i,*s);
        out.symbols.push_back({std::string(s->text("name")),provider,address,s->get("size"),0,sec==abs_index,false});
    }
    auto entryref=gs.at(opts.entry);
    auto& es=find_symbol(objects[entryref.first],entryref.second);
    out.entry=resolve(entryref.first,es).first;
    require(std::any_of(out.sections.begin(),out.sections.end(),[&](const auto& s){
        return (s.flags&1)&&out.entry>=s.address&&out.entry-s.address<s.size;
    }),"entry not in executable section");
    std::map<std::pair<size_t,U>,std::set<U>> patched;
    struct Patch { U off; unsigned width; U value; };
    std::map<std::pair<size_t,U>,std::vector<Patch>> patches;
    for(size_t i=0;i<objects.size();++i) {
        auto& p=objects[i];
        for(auto* rel:p.object.select(Role::relocation)) {
            auto target=p.placements.find(rel->get("section"));
            if(target==p.placements.end()) {
                require(!(find_section(p,rel->get("section")).get("flags")&2)||!live.contains({i,rel->get("section")}),"missing live allocated placement");
                continue;
            }
            U type=rel->get("type");if(!type)continue;
            require(rel->get("explicit_addend")==1,"implicit-addend AMD64 relocation unsupported");
            require(!rel->get("tls_reloc"),"TLS relocations unsupported");
            // In a closed static image PLT32 resolves directly using S+A-P.
            auto& recipe=relocation(*p.object.format,62,type);
            require(recipe.field==RelocField::plain&&!recipe.bias,"encoded instruction relocation requires a target-native linker");
            const auto& section=out.sections[target->second];
            U off=rel->get("offset");
            require(off<=section.size&&recipe.width<=section.size-off,"relocation crosses section");
            auto& seen=patched[{i,section.index}];
            for(U b=0;b<recipe.width;++b)require(seen.insert(off+b).second,"overlapping relocations");
            auto& sym=find_symbol(p,{rel->get("symbol_table"),rel->get("symbol")});
            auto [addr,provider]=resolve(i,sym);
            I addend=signed_value(rel->get("addend"),64);
            U place=add(section.address,off);
            U value=relocation_value(recipe,addr,addend,place);
            if(cache)patches[{i,section.index}].push_back({off,recipe.width,value});
            else put(out.image,add(section.offset,off),recipe.width,value,Endian::little);
            out.relocations.push_back({p.name,std::string(sym.text("name")),section.index,off,type,
                                       place,addr,value,addend,recipe.width,recipe.width*8,recipe.p==-1,recipe.sign});
            if(!provider.empty()&&provider!=p.name)out.dependencies.push_back({p.name,provider,std::string(sym.text("name"))});
        }
    }
    if(cache)for(size_t i=0;i<objects.size();++i)for(auto [index,pindex]:objects[i].placements){
        auto& placement=out.sections[pindex];if(!placement.size)continue;
        auto raw=objects[i].object.contents(find_section(objects[i],index));
        auto& fixes=patches[{i,index}];
        Wire w;w.text("archlld-fragment-v2");w.number(placement.size);w.blob(raw);w.number(fixes.size());
        for(auto& f:fixes){w.number(f.off);w.number(f.width);w.number(f.value);}
        auto key=w.key();auto hit=cache->load(key);
        if(hit){
            require(hit->size()==placement.size,"cached fragment size");
            // Verify every byte against the just-resolved relocation equations
            // and raw object contents, without rewriting the cached fragment.
            size_t cursor=0;
            auto compare_raw=[&](size_t end){
                if(raw.empty())require(std::all_of(hit->begin()+cursor,hit->begin()+end,[](auto x){return x==0;}),"cached zero fragment mismatch");
                else require(std::equal(hit->begin()+cursor,hit->begin()+end,raw.begin()+cursor),"cached fragment payload mismatch");
            };
            auto ordered=fixes;std::sort(ordered.begin(),ordered.end(),[](auto& a,auto& b){return a.off<b.off;});
            for(auto& f:ordered){compare_raw(f.off);require(read(*hit,f.off,f.width,Endian::little)==f.value,"cached relocation mismatch");cursor=f.off+f.width;}
            compare_raw(hit->size());
            std::copy(hit->begin(),hit->end(),out.image.begin()+placement.offset);++stats.fragment_hits;
        }else{
            Bytes fragment(placement.size);std::copy(raw.begin(),raw.end(),fragment.begin());
            for(auto& f:fixes)put(fragment,f.off,f.width,f.value,Endian::little);
            cache->save(key,fragment);std::copy(fragment.begin(),fragment.end(),out.image.begin()+placement.offset);++stats.fragment_misses;
        }
    }
    out.cache=stats;
    // Generate a genuine ELF64 executable using ArchBFO checked layout fields.
    auto set=[&](U off,unsigned n,U value){put(out.image,off,n,value,Endian::little);};
    out.image[0]=0x7f;out.image[1]='E';out.image[2]='L';out.image[3]='F';
    out.image[4]=2;out.image[5]=1;out.image[6]=1;
    set(16,2,2);set(18,2,62);set(20,4,1);set(24,8,out.entry);set(32,8,64);
    set(52,2,64);set(54,2,56);set(56,2,out.segments.size()+1);set(58,2,64);
    U phoff=64;
    for(auto& segment:out.segments) {
        set(phoff,4,1);set(phoff+4,4,segment.flags);set(phoff+8,8,segment.offset);
        set(phoff+16,8,segment.address);set(phoff+24,8,segment.address);
        set(phoff+32,8,segment.file_size);set(phoff+40,8,segment.memory_size);set(phoff+48,8,page);
        phoff+=56;
    }
    set(phoff,4,0x6474e551);set(phoff+4,4,6);set(phoff+48,8,16);
    U previous=0;for(auto& segment:out.segments){segment.prior_end=previous;previous=add(segment.address,segment.memory_size);}
    if(opts.preserve_debug){
        std::vector<DebugObject> debug;
        for(auto& p:objects)debug.push_back({p.name,&p.object});
        preserve_debug(registry,debug,out,opts);
    }
    auto validated=registry.open(out.image,"elf64le",opts.limits);
    require(validated.metadata.at("entry")==out.entry,"output verification failed");
    auto segments=validated.select(Role::segment);
    require(segments.size()==out.segments.size()+1,"output program-header count mismatch");
    for(size_t i=0;i<out.segments.size();++i){
        auto& claim=out.segments[i];auto& row=*segments[i];
        require(row.get("type")==1&&row.get("address")==claim.address&&row.get("offset")==claim.offset&&
                row.get("file_size")==claim.file_size&&row.get("size")==claim.memory_size&&
                row.get("flags")==claim.flags&&row.get("alignment")==claim.alignment,
                "output load segment differs from layout claim");
        require(claim.address>=claim.prior_end&&claim.address%page==claim.offset%page&&
                (claim.flags&3)!=3,"output segment overlaps or violates mapping permissions");
    }
    return out;
}
LinkResult link(const Registry& registry,const std::vector<Input>& inputs,const LinkOptions& opts){return run_link(registry,inputs,opts,nullptr);}
LinkResult incremental_link(const Registry& registry,const std::vector<Input>& inputs,const LinkOptions& opts,const LinkCache& cache){
    require(bool(cache.load)&&bool(cache.save),"missing cache callbacks");return run_link(registry,inputs,opts,&cache);
}
}
