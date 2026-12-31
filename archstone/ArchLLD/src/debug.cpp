#include <archlld/debug.hpp>
#include <set>
#ifdef ARCHLLD_WITH_YELLOWSTONE
#include <qdwarf/qdwarf.hpp>
#endif
namespace archlld {
using namespace archbfo;
namespace {
bool debug_name(std::string_view name){return name.starts_with(".debug_")||name.starts_with(".zdebug_")||name==".gdb_index";}
bool debug_present(const std::vector<DebugObject>& objects){bool present=false;for(auto& input:objects){require(input.object,"missing debug input object");for(auto* s:input.object->select(Role::section))if(debug_name(s->text("name")))present=true;}return present;}
#ifdef ARCHLLD_WITH_YELLOWSTONE
struct OutputSection {std::string name;Bytes data;U offset=0,address=0,flags=0,alignment=1,size=0;};
using Ref=std::pair<std::size_t,U>;
struct DebugPlacement {std::string section;U offset,size;};
#endif
}
bool debug_available() noexcept {
#ifdef ARCHLLD_WITH_YELLOWSTONE
    return true;
#else
    return false;
#endif
}
DebugReport inspect_debug(std::span<const std::uint8_t> image){
#ifdef ARCHLLD_WITH_YELLOWSTONE
    // Relocatable ELF addresses are section-relative, even when no relocation
    // records remain. They cannot be reported as linked virtual addresses.
    if(image.size()>=18&&image[0]==0x7f&&image[1]=='E'&&image[2]=='L'&&image[3]=='F'){
        if((image[5]==1&&image[16]==1&&image[17]==0)||
           (image[5]==2&&image[16]==0&&image[17]==1))
            throw Error("DWARF source inspection requires a linked ELF image, not ET_REL");
    }
    qdwarf::Options options;options.lines=true;
    auto decoded=qdwarf::inspect(image,options);DebugReport result;
    for(auto& section:decoded.unit_sections){require(!section.has_relocation_records,"unapplied DWARF unit relocations");for(auto& u:section.units)result.units.push_back({section.name,u.offset,u.unit_length,u.abbrev_offset,u.version,u.address_size});}
    for(auto& t:decoded.line_tables){
        for(std::size_t i=0;i+1<t.rows.size();++i){auto& row=t.rows[i];auto& next=t.rows[i+1];
            if(row.end_sequence||next.address<=row.address)continue;
            const auto* file=t.file(row.file);require(file,"invalid DWARF source file index");const auto* dir=t.directory(*file);
            result.lines.push_back({row.address,next.address,row.line,row.column,row.discriminator,file->path,dir?*dir:std::string{},row.is_stmt});
        }
    }
    return result;
#else
    (void)image;throw Error("Yellowstone debug provider disabled");
#endif
}
std::optional<SourceRange> lookup_source(const DebugReport& report,U address){
    for(auto& row:report.lines)if(row.begin<=address&&address<row.end)return row;
    return {};
}
void preserve_debug(const Registry& registry,const std::vector<DebugObject>& objects,LinkResult& output,const LinkOptions& opts){
    if(!opts.preserve_debug||!debug_present(objects))return;
#ifndef ARCHLLD_WITH_YELLOWSTONE
    (void)registry;(void)output;throw Error("DWARF preservation requires enabled Yellowstone provider");
#else
    std::set<std::string,std::less<>> names;
    std::map<std::string,OutputSection,std::less<>> debug;
    std::map<Ref,DebugPlacement> placements;
    U total=output.image.size();
    for(std::size_t i=0;i<objects.size();++i){auto& input=objects[i];require(names.insert(input.name).second,"duplicate input identity in DWARF link");
        for(auto* s:input.object->select(Role::section)){
            auto name=std::string(s->text("name"));if(!debug_name(name))continue;
            auto flags=s->get("flags");require(name.starts_with(".debug_")&&name!=".debug_names"&&name!=".debug_cu_index"&&name!=".debug_tu_index"&&name!=".debug_sup"&&!name.ends_with(".dwo")&&!(flags&(2|0x80|0x200|0x800))&&s->get("type")==1,"unsupported compressed, split, indexed, grouped or allocated DWARF section");
            auto alignment=std::max<U>(1,s->get("alignment"));require(alignment<=4096,"debug alignment exceeds limit");
            auto& target=debug[name];target.name=name;target.alignment=std::max(target.alignment,alignment);
            U at=align(target.data.size(),alignment);auto bytes=input.object->contents(*s);require(bytes.size()==s->get("size"),"debug section size mismatch");
            auto end=add(at,bytes.size());total=add(total,end-target.data.size());require(total<=opts.limits.file&&end<=SIZE_MAX,"debug output size limit");
            target.data.resize(end);std::copy(bytes.begin(),bytes.end(),target.data.begin()+at);target.size=end;
            require(placements.emplace(Ref{i,s->get("index")},DebugPlacement{name,at,bytes.size()}).second,"duplicate debug section placement");
        }
    }
    // Debug sections are nonallocated: symbol references to their contributions
    // use section-relative offsets, references to retained code/data use final VA.
    std::map<std::pair<std::string,U>,const SectionPlacement*> allocated;
    for(auto& s:output.sections)if(s.input!="<common>")require(allocated.emplace(std::make_pair(s.input,s.index),&s).second,"ambiguous section placement");
    std::map<std::string,const ResolvedSymbol*,std::less<>> globals;
    for(auto& s:output.symbols)if(s.binding)globals.emplace(s.name,&s);
    for(std::size_t i=0;i<objects.size();++i){auto& input=objects[i];auto& object=*input.object;
        std::map<std::pair<U,U>,const Entity*> symbols;
        for(auto* s:object.select(Role::symbol))require(symbols.emplace(std::make_pair(s->get("symbol_table"),s->get("index")),s).second,"duplicate debug symbol");
        std::map<U,std::set<U>> patched;
        auto resolve=[&](const Entity& s)->U{
            U idx=s.get("section");auto name=s.text("name");
            if(s.get("binding")&&!name.empty()){auto it=globals.find(name);if(it!=globals.end())return it->second->address;}
            if(idx==0xfff1)return s.get("value");
            if(!idx){require(s.get("binding")==2||s.get("index")==0,"undefined DWARF symbol");return 0;}
            if(auto it=placements.find({i,idx});it!=placements.end()){require(s.get("value")<=it->second.size,"debug symbol outside contribution");return add(it->second.offset,s.get("value"));}
            auto live=allocated.find({input.name,idx});require(live!=allocated.end(),"DWARF references discarded or unsupported section (disable preservation to strip debug metadata)");require(s.get("value")<=live->second->size,"DWARF symbol outside allocated section");return add(live->second->address,s.get("value"));
        };
        for(auto* r:object.select(Role::relocation)){auto found=placements.find({i,r->get("section")});if(found==placements.end()||!r->get("type"))continue;
            auto& section=found->second;auto type=r->get("type");require((type==1||type==10||type==11)&&r->get("explicit_addend")==1,"unsupported DWARF relocation (only AMD64 absolute 64/32/32S)");
            auto& recipe=relocation(*object.format,62,type);U off=r->get("offset");require(off<=section.size&&recipe.width<=section.size-off,"DWARF relocation outside contribution");
            for(U b=0;b<recipe.width;++b)require(patched[r->get("section")].insert(off+b).second,"overlapping DWARF relocation");
            auto sym=symbols.find({r->get("symbol_table"),r->get("symbol")});require(sym!=symbols.end(),"unknown DWARF relocation symbol");
            U address=resolve(*sym->second);I addend=signed_value(r->get("addend"),64);U value=relocation_value(recipe,address,addend,0);
            put(debug.at(section.section).data,add(section.offset,off),recipe.width,value,Endian::little);
        }
    }
    // Append genuine nonallocated section contents/string table/section headers,
    // leaving every existing load segment and file-backed byte unchanged.
    Bytes image=output.image;
    auto reserve=[&](U size,U alignment){auto at=align(image.size(),alignment);auto end=add(at,size);require(end<=opts.limits.file&&end<=SIZE_MAX,"DWARF image size limit");image.resize(end);return at;};
    std::vector<OutputSection> sections;
    for(auto& s:output.sections){OutputSection row;row.name=s.name;row.address=s.address;row.offset=s.offset;row.size=s.size;row.alignment=s.alignment;row.flags=2|((s.flags&2)?1:0)|((s.flags&1)?4:0);sections.push_back(std::move(row));}
    for(auto& [name,s]:debug){(void)name;s.offset=reserve(s.data.size(),s.alignment);std::copy(s.data.begin(),s.data.end(),image.begin()+s.offset);s.data.clear();sections.push_back(std::move(s));}
    require(sections.size()<0xff00-2,"DWARF section count limit");
    Bytes strings{0};std::vector<U> offsets;auto string_entry=[&](std::string_view s){require(s.find('\0')==std::string_view::npos,"invalid section name");auto id=strings.size();strings.insert(strings.end(),s.begin(),s.end());strings.push_back(0);return id;};
    for(auto& s:sections)offsets.push_back(string_entry(s.name));
    offsets.push_back(string_entry(".shstrtab"));
    OutputSection shstr;shstr.name=".shstrtab";shstr.offset=reserve(strings.size(),1);shstr.size=strings.size();std::copy(strings.begin(),strings.end(),image.begin()+shstr.offset);sections.push_back(shstr);
    U table=reserve(mul(sections.size()+1,64),8);auto set=[&](U where,unsigned n,U value){put(image,where,n,value,Endian::little);};
    for(std::size_t i=0;i<sections.size();++i){auto& s=sections[i];auto at=table+64*(i+1);set(at,4,offsets[i]);set(at+4,4,i+1==sections.size()?3:1);set(at+8,8,s.flags);set(at+16,8,s.address);set(at+24,8,s.offset);set(at+32,8,s.size);set(at+48,8,s.alignment);}
    set(40,8,table);set(58,2,64);set(60,2,sections.size()+1);set(62,2,sections.size());
    (void)registry.open(image,"elf64le",opts.limits);
    (void)inspect_debug(image); // require the real Yellowstone decoder to accept line programs and headers
    output.image=std::move(image);
#endif
}
}
