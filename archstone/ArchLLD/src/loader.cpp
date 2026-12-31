#include <archlld/loader.hpp>
#include <archbfo/pe.hpp>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#endif
namespace archlld::loader {
namespace {
constexpr Address max_extent=64u<<20;
void check(bool v,const char* msg){if(!v)throw std::runtime_error(msg);}
Address add(Address a,Address b){check(b<=UINT64_MAX-a,"address overflow");return a+b;}
Address metadata(const archbfo::Object& o,std::string_view k){auto i=o.metadata.find(k);check(i!=o.metadata.end(),"missing ArchBFO metadata");return i->second;}
std::string bounded_string(archbfo::View bytes){auto n=std::find(bytes.begin(),bytes.end(),0);check(n!=bytes.end(),"unterminated dependency");check(n-bytes.begin()<=4096,"dependency name limit");return std::string(bytes.begin(),n);}
void validate(const Image& image){check(!image.regions.empty()&&image.regions.size()<=1024,"empty or oversized image region list");Address end=image.preferred_base;
    for(auto& r:image.regions){check(r.size&&r.address>=end&&r.contents.size()<=r.size&&!(r.permissions&~7u),"invalid/overlapping image regions");end=add(r.address,r.size);check(end-image.preferred_base<=max_extent,"image extent limit");}
}
std::pair<Address,Address> pe_directory(archbfo::View b,bool wide,unsigned index){
    auto word=[&](Address a,unsigned w){return archbfo::read(b,a,w,archbfo::Endian::little);};
    auto pe=word(60,4),opt=add(pe,24),optsize=word(add(pe,20),2);
    Address countat=wide?108:92,dir=wide?112:96;
    check(optsize>=dir,"short PE optional header");
    auto count=word(add(opt,countat),4);
    check(count<=(optsize-dir)/8,"truncated PE data directories");
    if(index>=count)return {0,0};
    return {word(add(opt,dir+8*index),4),word(add(opt,dir+8*index+4),4)};
}
void imports_pe(Image& out,const archbfo::Object& obj,bool wide){auto b=archbfo::View(*obj.native);auto word=[&](Address a,unsigned w){return archbfo::read(b,a,w,archbfo::Endian::little);};
    auto [rva,size]=pe_directory(b,wide,1);if(!rva&&!size)return;check(rva&&size>=20&&add(rva,size)<=UINT32_MAX+Address(1),"invalid PE import directory");Address gas=1000000;
    auto [offset,length]=archbfo::pe_file_range(b,rva,gas);check(size<=length,"PE import directory extent");bool terminated=false;
    for(Address i=0;i+20<=size;i+=20){bool empty=true;for(unsigned j=0;j<20;++j)empty&=b[offset+i+j]==0;if(empty){terminated=true;break;}check(out.imports.size()<4096,"import count limit");auto name=word(offset+i+12,4);check(name,"missing PE import module name");auto [p,n]=archbfo::pe_file_range(b,name,gas);auto module=bounded_string(archbfo::slice(b,p,n));check(!module.empty(),"empty PE import module name");out.imports.push_back(std::move(module));}
    check(terminated,"unterminated PE import directory");
}
}
Image inspect(const archbfo::Object& obj){check(bool(obj.native)&&bool(obj.format),"invalid ArchBFO object");Image out;out.format=obj.format->name;
    auto b=archbfo::View(*obj.native);auto endian=obj.format->endian;auto word=[&](Address a,unsigned w){return archbfo::read(b,a,w,endian);};
    auto push=[&](Address addr,Address size,unsigned perm,archbfo::View data){if(!size){check(data.empty(),"zero segment with data");return;}check(data.size()<=size&&size<=max_extent,"segment extent");out.regions.push_back({addr,size,perm,Bytes(data.begin(),data.end())});};
    if(out.format.starts_with("elf")){
        auto type=metadata(obj,"type");check(type==2||type==3,"ELF file is not loadable");out.entry=metadata(obj,"entry");bool dynamic=false,tls=false;
        for(auto* r:obj.select(archbfo::Role::segment)){auto k=r->get("type");dynamic|=k==2||k==3;tls|=k==7;if(k!=1)continue;unsigned f=static_cast<unsigned>(r->get("flags"));push(r->get("address"),r->get("size"),((f&4)?1u:0u)|((f&2)?2u:0u)|((f&1)?4u:0u),obj.contents(*r));}
        auto d=obj.tables.find("dynamic");if(d!=obj.tables.end()){
            Address straddr=0,strsize=0;std::vector<Address> needed;
            for(auto& row:d->second){auto tag=row.values.at("tag"),value=row.values.at("value");if(tag==1)needed.push_back(value);if(tag==5)straddr=value;if(tag==10)strsize=value;}
            if(!needed.empty()){check(straddr&&strsize,"missing dynamic string table");const Region* found=nullptr;for(auto& r:out.regions)if(straddr>=r.address&&straddr-r.address<=r.contents.size()&&strsize<=r.contents.size()-(straddr-r.address))found=&r;
                check(found,"dynamic string table not file-backed");for(auto n:needed){check(n<strsize&&out.imports.size()<4096,"invalid dependency index");out.imports.push_back(bounded_string(archbfo::slice(found->contents,straddr-found->address+n,strsize-n)));}}
        }
        out.position_independent=type==3&&!dynamic&&!tls&&obj.select(archbfo::Role::relocation).empty();
    }else if(out.format=="pe32"||out.format=="pe64"){
        Address base=metadata(obj,"image_base"),opt=word(60,4)+24;out.entry=add(base,word(opt+16,4));auto headers=word(opt+60,4);if(headers)push(base,headers,1,archbfo::slice(b,0,headers));
        for(auto* r:obj.select(archbfo::Role::section)){auto f=r->get("flags");push(add(base,r->get("address")),r->get("size"),((f&0x40000000u)?1u:0u)|((f&0x80000000u)?2u:0u)|((f&0x20000000u)?4u:0u),obj.contents(*r));}
        imports_pe(out,obj,out.format=="pe64");
    }else if(out.format.starts_with("macho")){
        bool wide=out.format.starts_with("macho64");auto type=metadata(obj,"type");check(type==2||type==6||type==8,"Mach-O file is not loadable");
        for(auto* r:obj.select(archbfo::Role::segment)){if(r->text("name")=="__PAGEZERO")continue;auto f=word(r->source_offset+(wide?60:44),4);push(r->get("address"),r->get("size"),static_cast<unsigned>(f&7),obj.contents(*r));}
        auto commands=obj.tables.find("commands");if(commands!=obj.tables.end())for(auto& row:commands->second){auto k=row.values.at("cmd")&0x7fffffffu;if(k==0xc||k==0x18||k==0x1f||k==0x20||k==0x23){auto size=row.values.at("size");check(size>=24,"short dylib command");auto off=word(row.offset+8,4);check(off>=24&&off<size,"invalid dylib string offset");check(out.imports.size()<4096,"import count limit");out.imports.push_back(bounded_string(archbfo::slice(b,row.offset+off,size-off)));}}
    }else throw std::runtime_error("unsupported image format");
    std::sort(out.regions.begin(),out.regions.end(),[](auto& a,auto& b){return a.address<b.address;});check(!out.regions.empty(),"image has no loadable segments");out.preferred_base=out.regions.front().address;validate(out);return out;
}
std::vector<PEExport> pe_exports(const archbfo::Object& obj){
    check(obj.native&&obj.format&&(obj.format->name=="pe32"||obj.format->name=="pe64"),"PE export inspection requires PE");
    bool wide=obj.format->name=="pe64";auto b=archbfo::View(*obj.native);
    auto [rva,size]=pe_directory(b,wide,0);
    if(!rva&&!size)return {};
    check(rva&&size>=40&&add(rva,size)<=UINT32_MAX+Address(1),"invalid export directory");
    Address gas=1000000;auto fetch=[&](Address a,Address n){auto [off,span]=archbfo::pe_file_range(b,a,gas);check(n<=span,"PE export table exceeds file span");return archbfo::slice(b,off,n);};
    auto d=fetch(rva,40);auto get=[&](Address off){return archbfo::read(d,off,4,archbfo::Endian::little);};
    auto base=get(16),count=get(20),names=get(24),functions=get(28),name_table=get(32),ordinal_table=get(36);
    check(count<=65536&&names<=65536&&(!count||base+count-1<=UINT32_MAX),"PE export count limit");
    if(!count){check(!names,"names without functions");return {};}
    check(functions&&(!names||(name_table&&ordinal_table)),"missing PE export table");
    auto fn=fetch(functions,count*4);auto ns=names?fetch(name_table,names*4):archbfo::View{};auto ord=names?fetch(ordinal_table,names*2):archbfo::View{};
    std::map<Address,std::vector<std::string>> aliases;std::set<std::string> unique;
    for(Address i=0;i<names;++i){
        auto index=archbfo::read(ord,i*2,2,archbfo::Endian::little),name=archbfo::read(ns,i*4,4,archbfo::Endian::little);check(index<count&&name,"invalid PE export ordinal/name");
        auto [p,n]=archbfo::pe_file_range(b,name,gas);auto alias=bounded_string(archbfo::slice(b,p,n));check(!alias.empty()&&unique.insert(alias).second,"duplicate/empty PE export name");aliases[index].push_back(std::move(alias));
    }
    auto image=inspect(obj);std::vector<PEExport> result;
    for(Address i=0;i<count;++i){
        auto address=archbfo::read(fn,i*4,4,archbfo::Endian::little);
        if(!address){check(!aliases.contains(i),"named PE export has no target");continue;}
        std::string forwarder;
        if(address>=rva&&address-rva<size){auto [p,n]=archbfo::pe_file_range(b,address,gas);forwarder=bounded_string(archbfo::slice(b,p,std::min(n,size-(address-rva))));check(!forwarder.empty(),"empty PE export forwarder");}
        else {auto target=add(image.preferred_base,address);bool mapped=false;for(auto& x:image.regions)if(target>=x.address&&target-x.address<x.size)mapped=true;check(mapped,"PE export target outside image");}
        auto add_export=[&](std::string name){check(result.size()<131072,"PE export result limit");result.push_back({static_cast<std::uint32_t>(base+i),std::move(name),forwarder,address});};
        if(!aliases.contains(i))add_export({});else for(auto& name:aliases.at(i))add_export(name);
    }
    return result;
}
std::optional<Address> GuestResolver::resolve_ordinal(std::string_view module,unsigned ordinal)const{return resolve(module,"#"+std::to_string(ordinal));}
Image prepare_pe(const archbfo::Object& obj,Address base,const GuestResolver& resolver){return prepare_pe(obj,base,resolver,std::nullopt);}
Image prepare_pe(const archbfo::Object& obj,Address base,const GuestResolver& resolver,std::optional<unsigned> tls_index){
    Image image=inspect(obj);check(image.format=="pe32"||image.format=="pe64","prepare_pe requires a PE image");
    bool wide=image.format=="pe64";unsigned pointer=wide?8u:4u;Address max=wide?UINT64_MAX:UINT32_MAX;
    auto b=archbfo::View(*obj.native);auto word=[&](Address a,unsigned w){return archbfo::read(b,a,w,archbfo::Endian::little);};
    auto pe=word(60,4),opt=pe+24,optsize=word(pe+20,2);Address countat=wide?108:92,dir=wide?112:96;
    check(optsize>=dir,"short PE optional header");auto dirs=word(opt+countat,4);check(dirs<=(optsize-dir)/8,"truncated PE data directories");
    auto directory=[&](unsigned i){if(i>=dirs)return std::pair<Address,Address>{0,0};return std::pair{word(opt+dir+8*i,4),word(opt+dir+8*i+4,4)};};
    for(unsigned i:{11u,14u}){auto [rva,size]=directory(i);check(!rva&&!size,"bound import directory and CLR images are not implemented");}
    auto preferred=metadata(obj,"image_base");check(image.preferred_base==preferred,"PE image lacks mapped header base");
    auto extent=add(image.regions.back().address,image.regions.back().size)-preferred;
    check(base<=max&&extent&&extent-1<=max-base,"PE address range overflow");
    Address gas=1000000;std::map<Address,Address> patched;
    auto raw=[&](Address rva,Address size){auto [offset,available]=archbfo::pe_file_range(b,rva,gas);check(size<=available,"PE directory/thunk is not file-backed");return archbfo::slice(b,offset,size);};
    auto patch_location=[&](Address rva,unsigned width){check(rva<=UINT32_MAX&&width<=UINT64_MAX-rva,"PE patch RVA overflow");auto addr=add(preferred,rva);for(auto& r:image.regions)if(addr>=r.address&&addr-r.address<=r.size&&width<=r.size-(addr-r.address))return std::pair<Region*,Address>{&r,addr-r.address};throw std::runtime_error("PE patch target outside mapped regions");};
    auto read_value=[&](Address rva,unsigned width){auto [r,offset]=patch_location(rva,width);Address v=0;for(unsigned i=0;i<width;++i)if(offset+i<r->contents.size())v|=Address(r->contents[offset+i])<<(8*i);return v;};
    auto write_value=[&](Address rva,unsigned width,Address value){check(width==8||value<=UINT32_MAX,"PE patch pointer overflow");auto finish=add(rva,width);check(patched.size()<32768,"PE patch count limit");
        auto next=patched.lower_bound(rva);
        check(next==patched.end()||finish<=next->first,"overlapping PE fixups");
        check(next==patched.begin()||rva>=std::prev(next)->second,"overlapping PE fixups");
        patched.emplace(rva,finish);auto [r,offset]=patch_location(rva,width);if(offset+width>r->contents.size())r->contents.resize(static_cast<std::size_t>(offset+width));for(unsigned i=0;i<width;++i)r->contents[offset+i]=std::uint8_t(value>>(8*i));};
    auto evidence=[&](Address rva,unsigned width,Address symbol,std::int64_t addend,Address encoded,const char* kind){
        Fixup f{};f.address=add(base,rva);f.symbol=symbol;f.addend=addend;f.bits=width*8;
        f.encoded=encoded;f.pc_relative=false;f.is_signed=false;f.kind=kind;
        image.fixups.push_back(std::move(f));
    };
    auto [rel_rva,rel_size]=directory(5);check(bool(rel_rva)==bool(rel_size),"incomplete PE base relocation directory");check(base==preferred||rel_size,"cannot rebase PE without base relocations");check(base==preferred||!(word(pe+22,2)&1),"PE relocation records stripped");
    if(rel_size){auto rel=raw(rel_rva,rel_size);Address pos=0;while(pos<rel.size()){
        check(rel.size()-pos>=8,"truncated PE base relocation block");auto page=archbfo::read(rel,pos,4,archbfo::Endian::little),size=archbfo::read(rel,pos+4,4,archbfo::Endian::little);
        check(page%4096==0&&size>=8&&size%2==0&&size<=rel.size()-pos,"invalid PE base relocation block");for(Address i=8;i<size;i+=2){auto item=archbfo::read(rel,pos+i,2,archbfo::Endian::little),kind=item>>12;if(!kind)continue;
            check(kind==(wide?10u:3u),"unsupported PE base relocation kind");
            auto rva=add(page,item&4095),original=read_value(rva,pointer),v=original;
            std::int64_t signed_delta=0;
            if(base>=preferred){auto delta=base-preferred;check(delta<=max-v,"PE relocation overflow");
                check(delta<=Address(INT64_MAX),"PE rebase delta exceeds proof addend range");signed_delta=static_cast<std::int64_t>(delta);v+=delta;}
            else{auto delta=preferred-base;check(delta<=v,"PE relocation underflow");
                check(delta<=Address(INT64_MAX)+1,"PE rebase delta exceeds proof addend range");
                signed_delta=delta==Address(INT64_MAX)+1?INT64_MIN:-static_cast<std::int64_t>(delta);v-=delta;}
            write_value(rva,pointer,v);evidence(rva,pointer,original,signed_delta,v,wide?"PE_DIR64":"PE_HIGHLOW");
        }pos+=size;
    }}
    auto [tls_rva,tls_size]=directory(9);
    check(bool(tls_rva)==bool(tls_size),"incomplete PE TLS directory");
    if(tls_size){
        check(tls_size==(wide?40u:24u),"invalid PE TLS directory size");
        (void)raw(tls_rva,tls_size);
        auto start=read_value(tls_rva,pointer),finish=read_value(add(tls_rva,pointer),pointer);
        auto index=read_value(add(tls_rva,2*pointer),pointer),callbacks=read_value(add(tls_rva,3*pointer),pointer);
        auto zero=read_value(add(tls_rva,4*pointer),4),flags=read_value(add(tls_rva,4*pointer+4),4);
        auto alignment=(flags>>20)&15;
        check((flags&~Address(0x00f00000))==0 && alignment<15,"unsupported PE TLS characteristics");
        PETLS tls;tls.zero_fill=zero;tls.alignment=alignment?Address(1)<<(alignment-1):pointer;tls.index_address=index;tls.index=tls_index;
        check(finish>=start&&finish-start<=max_extent&&zero<=max_extent-(finish-start),"PE TLS template limit");
        if(start||finish){
            check(start>=base&&finish>=base,"TLS template below guest base");
            auto len=finish-start;
            if(len){auto [r,off]=patch_location(start-base,static_cast<unsigned>(len));
                check((r->permissions&read_permission)&&off+len<=r->contents.size(),"TLS template must be file-backed and readable");
                tls.initial.assign(r->contents.begin()+static_cast<std::ptrdiff_t>(off),r->contents.begin()+static_cast<std::ptrdiff_t>(off+len));}
            else (void)patch_location(start-base,0);
        }
        check(index>=base&&index%4==0,"invalid PE TLS index address");
        auto [ir,io]=patch_location(index-base,4);(void)io;
        check(ir->permissions&write_permission,"PE TLS index slot is not writable");
        if(tls_index){write_value(index-base,4,*tls_index);evidence(index-base,4,*tls_index,0,*tls_index,"PE_TLS_INDEX");}
        if(callbacks){
            check(callbacks>=base&&callbacks%pointer==0,"invalid PE TLS callback array");
            bool terminated=false;
            for(Address i=0;i<4096;++i){
                auto off=add(callbacks-base,i*pointer);auto [r,delta]=patch_location(off,pointer);
                check((r->permissions&read_permission)&&delta+pointer<=r->contents.size(),"TLS callback array must be file-backed");
                auto target=read_value(off,pointer);if(!target){terminated=true;break;}
                check(target>=base,"PE TLS callback below guest base");
                auto [cr,co]=patch_location(target-base,1);(void)co;
                check(cr->permissions&execute_permission,"PE TLS callback is not executable");
                tls.callbacks.push_back(target);image.pe_attach.push_back({LifecycleKind::tls_callback,target});
            }check(terminated,"unterminated PE TLS callbacks");
        }
        image.pe_tls=std::move(tls);
    }else check(!tls_index,"TLS index supplied for image without TLS");
    auto [import_rva,import_size]=directory(1);check(bool(import_rva)==bool(import_size),"incomplete PE import directory");
    if(import_size){auto desc=raw(import_rva,import_size);bool terminated=false;for(Address pos=0;pos+20<=desc.size();pos+=20){auto field=[&](unsigned at){return archbfo::read(desc,pos+at,4,archbfo::Endian::little);};auto lookup=field(0),timestamp=field(4),chain=field(8),name=field(12),iat=field(16);
        if(!(lookup|timestamp|chain|name|iat)){terminated=true;break;}check(!chain&&name&&iat&&(!timestamp||lookup),"unsupported or malformed PE import descriptor");if(!lookup)lookup=iat;
        auto [nameoff,namelen]=archbfo::pe_file_range(b,name,gas);auto module=bounded_string(archbfo::slice(b,nameoff,namelen));check(!module.empty(),"empty PE module name");
        bool thunks_end=false;auto ordinal_flag=Address(1)<<(pointer*8-1);for(Address i=0;i<16384;++i){auto item=archbfo::read(raw(add(lookup,i*pointer),pointer),0,pointer,archbfo::Endian::little);if(!item){check(read_value(add(iat,i*pointer),pointer)==0,"PE IAT terminator is not zero");thunks_end=true;break;}
            ImportBinding binding;binding.module=module;binding.slot=add(base,add(iat,i*pointer));std::optional<Address> value;
            if(item&ordinal_flag){check((item&~(ordinal_flag|0xffffu))==0,"invalid PE ordinal thunk");binding.ordinal=static_cast<unsigned>(item&0xffff);binding.symbol="#"+std::to_string(*binding.ordinal);value=resolver.resolve_ordinal(module,*binding.ordinal);}
            else{check(item<=UINT32_MAX,"invalid PE import name RVA");auto [off,length]=archbfo::pe_file_range(b,item,gas);check(length>=3,"short PE hint/name");binding.symbol=bounded_string(archbfo::slice(b,off+2,length-2));check(!binding.symbol.empty(),"empty PE import symbol");value=resolver.resolve(module,binding.symbol);}
            check(value.has_value()&&*value&&*value<=max,"unresolved or out-of-range PE import");binding.address=*value;write_value(add(iat,i*pointer),pointer,*value);evidence(add(iat,i*pointer),pointer,*value,0,*value,"PE_IAT");image.bindings.push_back(std::move(binding));
        }check(thunks_end,"unterminated or oversized PE thunk array");
    }check(terminated,"unterminated PE import descriptor array");}
    auto [delay_rva,delay_size]=directory(13);check(bool(delay_rva)==bool(delay_size),"incomplete PE delay import directory");
    if(delay_size){
        auto desc=raw(delay_rva,delay_size);bool terminated=false;
        for(Address pos=0;pos+32<=desc.size();pos+=32){
            auto f=[&](unsigned at){return archbfo::read(desc,pos+at,4,archbfo::Endian::little);};
            auto attrs=f(0),name=f(4),handle=f(8),iat=f(12),lookup=f(16),bound=f(20),unload=f(24),stamp=f(28);
            if(!(attrs|name|handle|iat|lookup|bound|unload|stamp)){terminated=true;break;}
            check(attrs==1&&name&&iat&&lookup&&lookup!=iat&&!bound&&!unload&&!stamp,"unsupported PE delay import descriptor");
            if(handle){auto [hr,ho]=patch_location(handle,pointer);(void)ho;check(hr->permissions&write_permission,"delay module slot not writable");}
            auto [nameoff,namelen]=archbfo::pe_file_range(b,name,gas);
            auto module=bounded_string(archbfo::slice(b,nameoff,namelen));check(!module.empty(),"empty PE delay module");
            if(std::find(image.imports.begin(),image.imports.end(),module)==image.imports.end()){check(image.imports.size()<4096,"delay import count limit");image.imports.push_back(module);}
            auto ordinal_flag=Address(1)<<(pointer*8-1);bool end=false;
            for(Address i=0;i<16384;++i){
                auto item=archbfo::read(raw(add(lookup,i*pointer),pointer),0,pointer,archbfo::Endian::little);
                auto slot=add(iat,i*pointer);
                if(!item){check(!read_value(slot,pointer),"PE delay IAT terminator is not zero");end=true;break;}
                ImportBinding binding;binding.module=module;binding.slot=add(base,slot);binding.delayed=true;
                std::optional<Address> value;
                if(item&ordinal_flag){check((item&~(ordinal_flag|0xffffu))==0,"invalid PE delay ordinal thunk");binding.ordinal=static_cast<unsigned>(item&0xffff);binding.symbol="#"+std::to_string(*binding.ordinal);value=resolver.resolve_ordinal(module,*binding.ordinal);}
                else{check(item<=UINT32_MAX,"invalid PE delay import name RVA");auto [off,length]=archbfo::pe_file_range(b,item,gas);check(length>=3,"short PE delay hint/name");binding.symbol=bounded_string(archbfo::slice(b,off+2,length-2));check(!binding.symbol.empty(),"empty PE delay import symbol");value=resolver.resolve(module,binding.symbol);}
                check(value&&*value&&*value<=max,"unresolved PE delay import");binding.address=*value;write_value(slot,pointer,*value);evidence(slot,pointer,*value,0,*value,"PE_DELAY_IAT");image.bindings.push_back(std::move(binding));
            }check(end,"unterminated PE delay thunk array");
        }check(terminated,"unterminated PE delay descriptors");
    }
    // A nonzero PE entry RVA is a declaration, not a call. DLL attach plans
    // require executable memory; non-DLL entry is not a loader initializer.
    if((word(pe+22,2)&0x2000)&&word(opt+16,4)){
        auto entry_rva=word(opt+16,4);auto [er,eo]=patch_location(entry_rva,1);(void)eo;
        check(er->permissions&execute_permission,"PE DLL entry is not executable");
        image.pe_attach.push_back({LifecycleKind::image_entry,add(base,entry_rva)});
    }
    for(auto& region:image.regions)region.address=add(base,region.address-preferred);
    image.entry=add(base,image.entry-preferred);image.preferred_base=base;image.fixed_base=true;image.position_independent=false;validate(image);return image;
}
namespace {
std::string pe_module_name(std::string_view input){
    check(!input.empty()&&input.size()<=255,"invalid PE module name");
    std::string name(input);
    for(auto& c:name){check((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-',"invalid PE module name");
        if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');}
    check(name!="."&&name!=".."&&!name.starts_with(".")&&!name.ends_with("."),"invalid PE module name");
    if(name.find('.')==std::string::npos)name+=".dll";
    return name;
}
class PEGraphResolver final: public GuestResolver {
public:
    struct Module {PEModule supplied;std::vector<PEExport> exports;std::set<std::string> deps;std::optional<Image> image;};
    const PEModuleProvider& provider;
    const GuestResolver* external;
    mutable std::map<std::string,Module,std::less<>> modules;
    mutable std::set<std::string> absent;
    mutable std::string current;
    mutable std::size_t lookups=0;
    mutable Address total_bytes=0;
    mutable std::string format;
    mutable Address machine=0;
    PEGraphResolver(const PEModuleProvider& p,const GuestResolver* e):provider(p),external(e){}
    Module* load(const std::string& name)const{
        if(auto it=modules.find(name);it!=modules.end())return &it->second;
        if(absent.contains(name))return nullptr;
        check(modules.size()+absent.size()<1024,"PE graph module count limit");
        auto module=provider(name);
        if(!module){absent.insert(name);return nullptr;}
        check(module->object.native&&module->object.native->size()<=max_extent,"PE graph native file limit");
        auto layout=inspect(module->object);
        auto extent=add(layout.regions.back().address,layout.regions.back().size)-layout.preferred_base;
        auto charge=add(extent,module->object.native->size());
        check(charge<= (Address(256)<<20)-total_bytes,"PE graph image byte budget");total_bytes+=charge;
        auto exports=pe_exports(module->object);
        auto native=archbfo::View(*module->object.native);
        auto coff=add(archbfo::read(native,60,4,archbfo::Endian::little),4);
        auto kind=archbfo::read(native,coff,2,archbfo::Endian::little);
        if(format.empty()){format=module->object.format->name;machine=kind;}
        check(module->object.format->name==format&&kind==machine,"PE graph mixes pointer widths or machine types");
        auto [it,ok]=modules.emplace(name,Module{std::move(*module),std::move(exports),{},{}});
        check(ok,"duplicate PE graph module");return &it->second;
    }
    std::optional<Address> lookup(std::string_view requested,std::string_view symbol,std::optional<unsigned> ordinal)const{
        std::set<std::pair<std::string,std::string>> active;
        std::string from=current,module=pe_module_name(requested),target(symbol);
        for(unsigned depth=0;depth<64;++depth){
            check(++lookups<=100000,"PE graph lookup limit");
            auto key=std::pair{module,ordinal?"#"+std::to_string(*ordinal):"name:"+target};
            check(active.insert(key).second,"cyclic PE export forwarder");
            auto* m=load(module);
            if(!m){
                if(!external)return {};
                return ordinal?external->resolve_ordinal(module,*ordinal):external->resolve(module,target);
            }
            if(from!=module)modules.at(from).deps.insert(module);
            const PEExport* found=nullptr;
            for(const auto& item:m->exports)if(ordinal?item.ordinal==*ordinal:item.name==target){found=&item;break;}
            if(!found)return {};
            if(found->forwarder.empty())return add(m->supplied.base,found->rva);
            auto text=std::string_view(found->forwarder);auto dot=text.rfind('.');
            check(dot!=text.npos&&dot&&dot+1<text.size(),"malformed PE export forwarder");
            from=module;module=pe_module_name(text.substr(0,dot));target=std::string(text.substr(dot+1));ordinal.reset();
            if(target.starts_with("#")){
                unsigned n=0;auto digits=std::string_view(target).substr(1);auto [p,err]=std::from_chars(digits.data(),digits.data()+digits.size(),n);
                check(!digits.empty()&&err==std::errc{}&&p==digits.data()+digits.size()&&n<=65535,"invalid forwarded ordinal");
                ordinal=n;
            }
        }throw std::runtime_error("PE export forwarding depth limit");
    }
    std::optional<Address> resolve(std::string_view module,std::string_view symbol)const override{return lookup(module,symbol,{});}
    std::optional<Address> resolve_ordinal(std::string_view module,unsigned ordinal)const override{return lookup(module,"",ordinal);}
};
}
PEGraphPlan prepare_pe_graph(AddressSpace& space,std::string_view root_name,const PEModuleProvider& provider,const GuestResolver* external){
    check(bool(provider),"PE graph provider required");auto version=space.version();
    PEGraphResolver resolver(provider,external);auto root=pe_module_name(root_name);
    check(resolver.load(root)!=nullptr,"PE graph root unavailable");
    std::set<unsigned> tls_indices;
    for(;;){
        auto it=std::find_if(resolver.modules.begin(),resolver.modules.end(),[](auto& item){return !item.second.image;});
        if(it==resolver.modules.end())break;
        resolver.current=it->first;auto& m=it->second;
        if(m.supplied.tls_index)check(tls_indices.insert(*m.supplied.tls_index).second,"duplicate PE graph TLS index");
        m.image=prepare_pe(m.supplied.object,m.supplied.base,resolver,m.supplied.tls_index);
        for(const auto& imported:m.image->imports){
            auto dep=pe_module_name(imported);
            if(resolver.load(dep)){if(dep!=it->first)m.deps.insert(dep);}
            else check(external!=nullptr,"PE graph dependency unavailable");
        }
    }
    PEGraphPlan result;
    std::set<std::string> done,active;
    std::function<void(const std::string&)> visit=[&](const std::string& name){
        if(done.contains(name))return;
        check(active.insert(name).second,"cyclic PE dependency lifecycle");
        for(const auto& dep:resolver.modules.at(name).deps)visit(dep);
        active.erase(name);done.insert(name);result.dependency_order.push_back(name);
    };
    visit(root);
    for(const auto& [name,module]:resolver.modules){(void)module;visit(name);}
    for(const auto& name:result.dependency_order){
        auto plan=space.plan(name,*resolver.modules.at(name).image);
        check(plan.version()==version,"PE graph namespace changed during planning");result.plans.push_back(std::move(plan));
        result.exports.push_back(resolver.modules.at(name).exports);
    }
    // Inter-plan address overlap must fail before returning a plan.
    std::vector<std::pair<Address,Address>> ranges;
    for(const auto& [name,m]:resolver.modules){(void)name;const auto& image=*m.image;ranges.emplace_back(image.preferred_base,add(image.regions.back().address,image.regions.back().size));}
    std::sort(ranges.begin(),ranges.end());for(std::size_t i=1;i<ranges.size();++i)check(ranges[i-1].second<=ranges[i].first,"PE graph image overlap");
    check(space.version()==version,"PE graph namespace changed during planning");
    return result;
}
struct AddressSpace::Entry {std::string name;Image image;Address base;std::uint64_t version;};
namespace {Address end(const Image& i,Address b){return add(b,add(i.regions.back().address,i.regions.back().size)-i.preferred_base);}}
AddressSpace::Plan AddressSpace::plan(std::string name,const Image& img,std::optional<Address> requested)const{
    validate(img);check(!name.empty()&&name.size()<=4096,"invalid image name");std::lock_guard lock(mutex_);check(!entries_.contains(name),"duplicate image name");Address base=requested.value_or(img.preferred_base);check(!img.fixed_base||base==img.preferred_base,"prepared image cannot be rebased again");auto limit=end(img,base);
    for(auto& [key,e]:entries_){(void)key;check(limit<=e->base||base>=end(e->image,e->base),"image address collision");}
    Plan p;p.owner_=identity_;p.generation_=generation_;p.name_=std::move(name);p.image_=img;p.base_=base;return p;
}
AddressSpace::Plan AddressSpace::plan_replace(std::string name,const Image& img,std::optional<Address> requested)const{
    validate(img);check(!name.empty()&&name.size()<=4096,"invalid replacement name");std::lock_guard lock(mutex_);
    auto old=entries_.find(name);check(old!=entries_.end()&&old->second.use_count()==1,"replacement requires existing quiescent module");
    auto base=requested.value_or(old->second->base);check(!img.fixed_base||base==img.preferred_base,"prepared replacement cannot be rebased");
    auto limit=end(img,base);
    for(auto& [key,entry]:entries_)if(key!=name)check(limit<=entry->base||base>=end(entry->image,entry->base),"replacement address collision");
    Plan p;p.owner_=identity_;p.generation_=generation_;p.name_=std::move(name);p.image_=img;p.base_=base;p.replace_=true;return p;
}
void AddressSpace::commit(const Plan& p){commit_batch(std::span<const Plan>(&p,1));}
void AddressSpace::commit_batch(std::span<const Plan> plans){
    std::lock_guard lock(mutex_);
    check(!plans.empty()&&plans.size()<=1024,"load batch limit");
    check(generation_!=UINT64_MAX,"namespace version exhausted");
    std::set<std::string> names;
    for(auto& p:plans){
        check(p.owner_.lock()==identity_&&p.generation_==generation_&&names.insert(p.name_).second,"stale, foreign or duplicate plan");
        if(p.replace_){auto old=entries_.find(p.name_);check(old!=entries_.end()&&old->second.use_count()==1,"replacement module has active leases");}
    }
    auto next=entries_;
    // Remove all quiescent replacement victims in the staged map only.
    for(auto& p:plans)if(p.replace_)next.erase(p.name_);
    for(auto& p:plans){
        check(p.owner_.lock()==identity_&&p.generation_==generation_,"stale or foreign plan");
        check(!next.contains(p.name_),"duplicate image");
        auto limit=end(p.image_,p.base_);
        for(auto& [key,entry]:next){(void)key;check(limit<=entry->base||p.base_>=end(entry->image,entry->base),"image address collision");}
        auto entry=std::make_shared<const Entry>(Entry{p.name_,p.image_,p.base_,generation_+1});
        check(next.emplace(p.name_,std::move(entry)).second,"duplicate image");
    }
    entries_.swap(next);++generation_;
}
AddressSpace::Lease AddressSpace::lease(std::string_view n)const{std::lock_guard lock(mutex_);auto i=entries_.find(n);check(i!=entries_.end(),"unknown image");return Lease(i->second);}
void AddressSpace::unload(std::string_view n){std::lock_guard lock(mutex_);auto i=entries_.find(n);check(i!=entries_.end(),"unknown image");check(i->second.use_count()==1,"image has active leases");check(generation_!=UINT64_MAX,"namespace version exhausted");entries_.erase(i);++generation_;}
std::uint64_t AddressSpace::version()const{std::lock_guard lock(mutex_);return generation_;}
const Image& AddressSpace::Lease::image()const{return entry_->image;}
Address AddressSpace::Lease::base()const{return entry_->base;}
std::string AddressSpace::Lease::name()const{return entry_->name;}
std::uint64_t AddressSpace::Lease::version()const{return entry_->version;}
Bytes AddressSpace::read(const Lease& l,Address address,std::size_t count){check(address>=l.base(),"address outside image");auto rel=address-l.base();for(auto& r:l.image().regions){auto off=r.address-l.image().preferred_base;if(rel>=off&&rel-off<r.size&&count<=r.size-(rel-off)){check(r.permissions&read_permission,"region is not readable");Bytes result(count,0);auto delta=rel-off;if(delta<r.contents.size())std::copy_n(r.contents.begin()+static_cast<std::ptrdiff_t>(delta),std::min<std::size_t>(count,r.contents.size()-delta),result.begin());return result;}}throw std::runtime_error("unmapped range");}
struct HostMapping::State {
    AddressSpace::Lease lease;std::byte* ptr{};std::size_t size{};
    explicit State(AddressSpace::Lease l):lease(std::move(l)){}
    ~State(){if(ptr){
#ifdef _WIN32
        VirtualFree(ptr,0,MEM_RELEASE);
#else
        munmap(ptr,size);
#endif
    }}
};
HostMapping HostMapping::map(const AddressSpace::Lease& lease,bool permit_execute){
    const auto& image=lease.image();validate(image);check(!permit_execute||image.position_independent,"image does not meet explicit PIC mapping policy");
#ifdef _WIN32
    SYSTEM_INFO info{};GetSystemInfo(&info);std::size_t page=info.dwPageSize;
#else
    auto ps=sysconf(_SC_PAGESIZE);check(ps>0,"cannot determine page size");auto page=static_cast<std::size_t>(ps);
#endif
    auto round=[&](Address n){return add(n,page-1)/page*page;};Address previous=0;
    for(auto& r:image.regions){Address offset=r.address-image.preferred_base;check(offset%page==0&&offset>=previous,"host mappings require disjoint page-aligned regions");check((r.permissions&6)!=6,"W^X host mapping violation");previous=round(add(offset,r.size));}
    auto state=std::make_shared<State>(lease);state->size=static_cast<std::size_t>(previous);
#ifdef _WIN32
    state->ptr=static_cast<std::byte*>(VirtualAlloc(nullptr,state->size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));check(state->ptr!=nullptr,"VirtualAlloc failed");
#else
    auto mem=mmap(nullptr,state->size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);check(mem!=MAP_FAILED,"mmap failed");state->ptr=static_cast<std::byte*>(mem);
#endif
    for(auto& r:image.regions)if(!r.contents.empty())std::memcpy(state->ptr+(r.address-image.preferred_base),r.contents.data(),r.contents.size());
#ifdef _WIN32
    DWORD old;check(VirtualProtect(state->ptr,state->size,PAGE_NOACCESS,&old)!=0,"VirtualProtect failed");
#else
    check(mprotect(state->ptr,state->size,PROT_NONE)==0,"mprotect failed");
#endif
    for(auto& r:image.regions){auto perm=r.permissions;if(!permit_execute)perm&=~execute_permission;auto* p=state->ptr+(r.address-image.preferred_base);auto n=static_cast<std::size_t>(round(r.size));
#ifdef _WIN32
        DWORD prot=PAGE_NOACCESS;
        if(perm&execute_permission)prot=(perm&read_permission)?PAGE_EXECUTE_READ:PAGE_EXECUTE;
        else if(perm&write_permission)prot=PAGE_READWRITE;
        else if(perm&read_permission)prot=PAGE_READONLY;
        check(VirtualProtect(p,n,prot,&old)!=0,"VirtualProtect failed");
        if(perm&execute_permission)check(FlushInstructionCache(GetCurrentProcess(),p,n)!=0,"FlushInstructionCache failed");
#else
        int prot=PROT_NONE;if(perm&read_permission)prot|=PROT_READ;if(perm&write_permission)prot|=PROT_WRITE;if(perm&execute_permission)prot|=PROT_EXEC;
        check(mprotect(p,n,prot)==0,"mprotect failed");
#endif
    }
    HostMapping m;m.state_=std::move(state);return m;
}
const std::byte* HostMapping::host_address(Address address,std::size_t count)const{check(bool(state_),"unmapped host image");auto& l=state_->lease;check(address>=l.base(),"address outside image");auto relative=address-l.base();for(auto& r:l.image().regions){auto off=r.address-l.image().preferred_base;if(relative>=off&&relative-off<r.size&&count<=r.size-(relative-off)){check(r.permissions&read_permission,"host region not readable");return state_->ptr+relative;}}throw std::runtime_error("unmapped host range");}
struct SystemLibrary::State {
#ifdef _WIN32
    HMODULE handle{};~State(){if(handle)FreeLibrary(handle);}
#else
    void* handle{};~State(){if(handle)dlclose(handle);}
#endif
};
SystemLibrary SystemLibrary::open(const std::filesystem::path& path){check(!path.empty()&&path.is_absolute(),"system library requires an explicit absolute path");auto state=std::make_shared<State>();
#ifdef _WIN32
    state->handle=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);check(state->handle!=nullptr,"LoadLibraryExW failed");
#else
    state->handle=dlopen(path.c_str(),RTLD_NOW|RTLD_LOCAL);if(!state->handle){auto* error=dlerror();throw std::runtime_error(error?error:"dlopen failed");}
#endif
    SystemLibrary lib;lib.state_=std::move(state);return lib;
}
SystemLibrary::SymbolLease SystemLibrary::symbol(std::string_view name)const{check(bool(state_)&&!name.empty()&&name.size()<=4096&&name.find('\0')==std::string_view::npos,"invalid symbol request");std::string str(name);SymbolLease result;
#ifdef _WIN32
    auto p=GetProcAddress(state_->handle,str.c_str());check(p!=nullptr,"GetProcAddress failed");static_assert(sizeof(p)==sizeof(result.address_));std::memcpy(&result.address_,&p,sizeof(p));
#else
    dlerror();result.address_=dlsym(state_->handle,str.c_str());auto* error=dlerror();if(error)throw std::runtime_error(error);
#endif
    result.state_=state_;return result;
}
}
