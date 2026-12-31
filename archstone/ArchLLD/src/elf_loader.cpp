#include <archlld/elf_loader.hpp>
#include <algorithm>
#include <limits>
#include <iterator>
#include <set>
#include <stdexcept>
namespace archlld::loader {
namespace {
using View=archbfo::View;
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
Address add(Address a,Address b){check(b<=UINT64_MAX-a,"ELF address overflow");return a+b;}
Address mul(Address a,Address b){check(!a||b<=UINT64_MAX/a,"ELF size overflow");return a*b;}
Address word(View b,Address o,unsigned w){return archbfo::read(b,o,w,archbfo::Endian::little);}
Address metadata(const archbfo::Object& o,std::string_view k){auto i=o.metadata.find(k);check(i!=o.metadata.end(),"missing ELF metadata");return i->second;}
struct Signed {bool negative;Address magnitude;};
Signed signed_word(Address raw,unsigned width){auto high=Address(1)<<(width*8-1);if(!(raw&high))return {false,raw};return {true,width==8?Address(0)-raw:(Address(1)<<(width*8))-raw};}
std::int64_t signed_addend(Signed a){
    check(a.magnitude<=Address(INT64_MAX)+(a.negative?1u:0u),"ELF addend outside proof profile");
    if(a.negative&&a.magnitude==Address(INT64_MAX)+1)return INT64_MIN;
    auto magnitude=static_cast<std::int64_t>(a.magnitude);return a.negative?-magnitude:magnitude;
}
Address sum(Signed a,Signed b,Address limit){if(a.negative==b.negative){check(!a.negative||!(a.magnitude||b.magnitude),"ELF relocation underflow");check(a.magnitude<=limit&&b.magnitude<=limit-a.magnitude,"ELF relocation overflow");return a.magnitude+b.magnitude;}
    auto p=a.negative?b:a,n=a.negative?a:b;check(p.magnitude>=n.magnitude&&p.magnitude-n.magnitude<=limit,"ELF relocation underflow/overflow");return p.magnitude-n.magnitude;}
std::string str(View strings,Address offset){check(offset<strings.size(),"ELF string offset out of range");auto s=strings.subspan(static_cast<std::size_t>(offset));auto i=std::find(s.begin(),s.end(),0);check(i!=s.end()&&i-s.begin()<=4096,"ELF symbol name limit/unterminated");return std::string(s.begin(),i);}
struct Types {Address machine;unsigned width;Address relative,absolute,global,jump;bool addend_global;};
Types profile(Address machine,unsigned width){if(machine==62&&width==8)return {machine,width,8,1,6,7,false};if(machine==183&&width==8)return {machine,width,1027,257,1025,1026,true};if(machine==243&&width==8)return {machine,width,3,2,UINT64_MAX,5,false};if(machine==3&&width==4)return {machine,width,8,1,6,7,false};throw std::runtime_error("unsupported ELF machine/word profile");}
struct Symbol {std::string name;Address value,size;unsigned bind,type,visibility,section;};
}
ElfPrepared prepare_elf(const archbfo::Object& obj,Address base,const GuestResolver& resolver){
    ElfPrepared out;out.image=inspect(obj);auto& img=out.image;for(auto& name:img.imports)check(!name.empty(),"empty ELF dependency name");check(img.format=="elf64le"||img.format=="elf32le","only little-endian ELF32/ELF64 shared objects are supported");auto file_type=metadata(obj,"type");check(file_type==3||file_type==2,"ELF guest preparation requires ET_DYN or fixed-base ET_EXEC");
    unsigned width=img.format=="elf64le"?8:4;auto t=profile(metadata(obj,"machine"),width);Address max=width==8?UINT64_MAX:UINT32_MAX;
    auto preferred=img.preferred_base;check(file_type!=2||base==preferred,"ET_EXEC cannot be rebased");auto extent=add(img.regions.back().address,img.regions.back().size)-preferred;check(base<=max&&extent&&extent-1<=max-base,"ELF guest address range overflow");Signed bias{base<preferred,base<preferred?preferred-base:base-preferred};
    auto guest=[&](Address link){return sum({false,link},bias,max);};
    const Image original=img;
    auto raw=[&](Address link,Address count)->View{for(auto& r:original.regions)if(link>=r.address&&link-r.address<=r.contents.size()&&count<=r.contents.size()-(link-r.address))return archbfo::slice(r.contents,link-r.address,count);throw std::runtime_error("ELF metadata outside file-backed load segment");};
    auto contains=[&](Address link,Address count,unsigned permissions=0){for(auto& r:original.regions)if(link>=r.address&&link-r.address<r.size&&count<=r.size-(link-r.address)&&(r.permissions&permissions)==permissions)return true;return false;};
    auto locate=[&](Address link,Address count){for(auto& r:img.regions)if(link>=r.address&&link-r.address<r.size&&count<=r.size-(link-r.address))return std::pair<Region*,Address>{&r,link-r.address};throw std::runtime_error("ELF relocation outside mapped region");};
    auto read_value=[&](Address link){auto [r,offset]=locate(link,width);Address v=0;for(unsigned i=0;i<width;++i)if(offset+i<r->contents.size())v|=Address(r->contents[offset+i])<<(i*8);return v;};
    std::map<Address,Address> patched;
    auto write_value=[&](Address link,Address value){check(value<=max&&patched.size()<32768,"ELF relocation count/value limit");auto [r,offset]=locate(link,width);check((r->permissions&write_permission)!=0,"ELF text/nonwritable relocation unsupported");auto finish=add(link,width);auto i=patched.lower_bound(link);check(i==patched.end()||finish<=i->first,"overlapping ELF fixups");check(i==patched.begin()||link>=std::prev(i)->second,"overlapping ELF fixups");patched.emplace(link,finish);if(offset+width>r->contents.size())r->contents.resize(static_cast<std::size_t>(offset+width));for(unsigned j=0;j<width;++j)r->contents[offset+j]=std::uint8_t(value>>(8*j));};
    std::map<Address,Address> tags;const archbfo::Entity* dynamic=nullptr;
    for(auto* r:obj.select(archbfo::Role::segment)){
        auto kind=r->get("type");if(kind==1||kind==7){auto alignment=r->get("alignment");check(!alignment||!(alignment&(alignment-1)),"invalid ELF segment alignment");if(kind==1&&alignment>1)check(r->get("address")%alignment==r->get("offset")%alignment&&base%alignment==preferred%alignment,"ELF load-base/segment alignment mismatch");}check(kind!=3,"ELF PT_INTERP executables are not supported");
        if(kind==2){check(!dynamic,"multiple ELF dynamic segments");dynamic=r;}
        if(kind==7){check(!out.tls&&r->get("file_size")<=r->get("size")&&contains(r->get("address"),r->get("size")),"invalid ELF TLS template");auto initial=obj.contents(*r);auto mapped=raw(r->get("address"),initial.size());check(std::equal(initial.begin(),initial.end(),mapped.begin(),mapped.end()),"ELF TLS file/virtual mapping mismatch");out.tls=ElfTLS{guest(r->get("address")),r->get("size"),std::max<Address>(1,r->get("alignment")),Bytes(initial.begin(),initial.end())};}
    }
    if(file_type==2)check(!dynamic,"dynamic ET_EXEC unsupported");
    if(!dynamic)check(obj.select(archbfo::Role::relocation).empty(),"ELF without dynamic relocation directory contains relocation records");
    if(img.entry)check(contains(img.entry,1,execute_permission),"ELF entry outside executable load segment");
    if(dynamic){auto bytes=raw(dynamic->get("address"),dynamic->get("file_size"));auto disk=obj.contents(*dynamic);check(std::equal(bytes.begin(),bytes.end(),disk.begin(),disk.end()),"ELF dynamic file/virtual mapping mismatch");check(bytes.size()%(2*width)==0&&bytes.size()/(2*width)<=4096,"invalid ELF dynamic table length");bool terminated=false;
        const std::set<Address> supported={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,23,24,25,26,27,28,29,30,0x6ffffef5,0x6ffffff9,0x6ffffffa,0x6ffffffb};
        for(Address i=0;i<bytes.size();i+=2*width){Address tag=word(bytes,i,width),v=word(bytes,i+width,width);if(tag==0){terminated=true;break;}check(supported.contains(tag),"unsupported ELF dynamic tag (versions, RELR, TLS execution or platform extension)");if(tag==1)continue;check(tags.emplace(tag,v).second,"duplicate ELF dynamic tag");}check(terminated,"unterminated ELF dynamic table");
    }
    auto tag=[&](Address key){auto i=tags.find(key);return i==tags.end()?Address(0):i->second;};
    check((tag(30)&~Address(2|8))==0,"unsupported ELF DF flags (text/TLS/origin)");check((tag(0x6ffffffb)&~Address(1))==0,"unsupported ELF DF_1 flags");
    View strings;Address straddr=tag(5),strsize=tag(10),symaddr=tag(6),syment=tag(11),symcount=0;
    if(straddr||strsize){check(straddr&&strsize,"incomplete ELF dynamic strings");strings=raw(straddr,strsize);}
    if(symaddr||syment){check(symaddr&&syment==(width==8?24u:16u)&&!strings.empty(),"invalid dynamic symbol table");
        if(tag(4)){auto header=raw(tag(4),8);auto buckets=word(header,0,4);symcount=word(header,4,4);check(buckets&&buckets<=65536&&symcount<=65536,"ELF hash bounds");(void)raw(tag(4),add(8,mul(4,add(buckets,symcount))));}
        if(tag(0x6ffffef5)){auto address=tag(0x6ffffef5);auto header=raw(address,16);auto buckets=word(header,0,4),offset=word(header,4,4),bloom=word(header,8,4);check(buckets&&buckets<=65536&&bloom&&bloom<=65536&&offset<=65536,"ELF GNU hash bounds");auto bucket_address=add(address,add(16,mul(bloom,width)));auto bucketbytes=raw(bucket_address,mul(buckets,4));auto chain_address=add(bucket_address,mul(buckets,4));Address count=offset,gas=131072;for(Address i=0;i<buckets;++i){auto n=word(bucketbytes,i*4,4);if(!n)continue;check(n>=offset,"invalid GNU hash bucket");for(;;){check(gas--&&n<65536,"GNU hash chain limit");auto v=word(raw(add(chain_address,mul(n-offset,4)),4),0,4);count=std::max(count,n+1);if(v&1)break;++n;}}check(!symcount||count<=symcount,"inconsistent ELF hash symbol counts");if(!symcount)symcount=count;}
        if(!symcount)for(auto* s:obj.select(archbfo::Role::section))if(s->get("type")==11&&s->get("address")==symaddr){check(s->get("entsize")==syment&&s->get("size")%syment==0,"invalid dynamic section entry size");symcount=s->get("size")/syment;break;}
        check(symcount&&symcount<=65536,"cannot bound ELF dynamic symbols");(void)raw(symaddr,mul(symcount,syment));
    }
    auto symbol=[&](Address index){check(index<symcount,"ELF relocation symbol index out of range");auto entry=raw(add(symaddr,mul(index,syment)),syment);unsigned info=static_cast<unsigned>(word(entry,width==8?4:12,1)),other=static_cast<unsigned>(word(entry,width==8?5:13,1));Symbol s{str(strings,word(entry,0,4)),word(entry,width==8?8:4,width),word(entry,width==8?16:8,width),info>>4,info&15,other&3,static_cast<unsigned>(word(entry,width==8?6:14,2))};return s;};
    auto own=[&](const Symbol& s){check(s.section!=0&&s.section!=0xfff2&&s.type!=6&&s.type!=10,"unsupported ELF TLS, IFUNC, common or undefined symbol");if(s.section==0xfff1)return s.value;bool present=s.size?contains(s.value,s.size):std::any_of(original.regions.begin(),original.regions.end(),[&](const auto& r){return s.value>=r.address&&s.value-r.address<=r.size;});check(s.section<0xff00&&present,"ELF symbol outside load segments");return guest(s.value);};
    std::map<std::string,std::optional<Address>> scope_cache;std::size_t name_budget=8u<<20;auto spend=[&](std::string_view n){check(n.size()<=name_budget,"ELF symbol metadata budget exhausted");name_budget-=n.size();};
    auto resolve=[&](const Symbol& s){check((s.bind==0||s.bind==1||s.bind==2)&&s.type!=6&&s.type!=10,"unsupported ELF symbol binding/type");if(s.section&&(s.bind==0||s.visibility!=0||tags.contains(16)||(tag(30)&2)))return own(s);check(s.section||(s.bind!=0&&s.visibility==0),"invalid undefined ELF symbol visibility/binding");check(!s.name.empty(),"missing ELF symbol name");auto found=scope_cache.find(s.name);if(found==scope_cache.end()){spend(s.name);found=scope_cache.emplace(s.name,resolver.resolve("",s.name)).first;}auto v=found->second;if(v){check(*v&&*v<=max,"invalid ELF resolver address");return *v;}if(s.section)return own(s);check(s.bind==2,"unresolved ELF import");return Address(0);};
    std::set<std::string> export_names;
    for(Address i=1;i<symcount;++i){auto s=symbol(i);if(s.section&&(s.bind==1||s.bind==2)&&(s.visibility==0||s.visibility==3)&&!s.name.empty()&&s.type!=6&&s.type!=10){spend(s.name);check(export_names.insert(s.name).second,"ambiguous ELF dynamic export");out.exports.push_back({s.name,own(s),s.size,s.bind==2});}}
    std::map<Address,Address> relocation_tables;
    auto relocations=[&](Address address,Address size,Address entsize,bool rela,Address relative_count){auto expected=Address(width)*(rela?3:2);check(address&&size&&entsize==expected&&size%entsize==0&&size/entsize<=32768,"malformed ELF relocation table");auto end=add(address,size);auto next=relocation_tables.lower_bound(address);check(next==relocation_tables.end()||end<=next->first,"overlapping ELF relocation tables");check(next==relocation_tables.begin()||address>=std::prev(next)->second,"overlapping ELF relocation tables");relocation_tables.emplace(address,end);auto bytes=raw(address,size);
        for(Address pos=0;pos<size;pos+=entsize){auto link=word(bytes,pos,width),info=word(bytes,pos+width,width),kind=info&(width==8?UINT32_MAX:255),index=info>>(width==8?32:8);if(pos/entsize<relative_count)check(kind==t.relative&&!index,"invalid ELF relative relocation prefix");if(!kind)continue;
            check(kind==t.relative||kind==t.absolute||kind==t.global||kind==t.jump,"unsupported ELF relocation kind (COPY/IFUNC/TLS/instruction/PC-relative)");auto a=signed_word(rela?word(bytes,pos+2*width,width):read_value(link),width);Address value=0,operand=0;Signed effective=a;
            if(kind==t.relative){check(!index,"ELF relative relocation has a symbol");value=sum(bias,a,max);
                if(!bias.negative)operand=bias.magnitude;
                else {
                    // Normalize (base-preferred)+A to base+(A-preferred).
                    // The claim accepts only an unsigned symbol/signed int64 pair.
                    operand=base;
                    if(a.negative)effective={true,add(a.magnitude,preferred)};
                    else effective=preferred>a.magnitude?Signed{true,preferred-a.magnitude}:Signed{false,a.magnitude-preferred};
                }}
            else {check(index,"ELF symbol relocation lacks symbol index");auto s=symbol(index);auto resolved=resolve(s);operand=resolved;if(kind==t.absolute||t.addend_global)value=sum({false,resolved},a,max);else{check(!a.magnitude||!rela,"unexpected ELF GOT/PLT addend");value=resolved;effective={false,0};}if(!s.section||resolved!=own(s)){spend(s.name);img.bindings.push_back({"",s.name,{},guest(link),resolved});}}
            write_value(link,value);
            img.fixups.push_back({guest(link),operand,signed_addend(effective),width*8,value,false,false,
                kind==t.relative?"ELF_RELATIVE":kind==t.absolute?"ELF_ABSOLUTE":kind==t.global?"ELF_GLOB_DAT":"ELF_JUMP_SLOT"});
        }
    };
    if(tag(0x6ffffff9))check(tag(9)&&tag(0x6ffffff9)<=tag(8)/tag(9),"invalid ELF relative relocation count");
    if(tag(0x6ffffffa))check(tag(19)&&tag(0x6ffffffa)<=tag(18)/tag(19),"invalid ELF relative relocation count");
    if(tag(7)||tag(8))relocations(tag(7),tag(8),tag(9),true,tag(0x6ffffff9));
    if(tag(17)||tag(18))relocations(tag(17),tag(18),tag(19),false,tag(0x6ffffffa));
    if(tag(23)||tag(2)){check(tag(20)==7||tag(20)==17,"invalid ELF PLT relocation type");bool rela=tag(20)==7;relocations(tag(23),tag(2),Address(width)*(rela?3:2),rela,0);}
    auto executable_guest=[&](Address v){for(auto& r:original.regions){auto a=guest(r.address);if((r.permissions&execute_permission)&&v>=a&&v-a<r.size)return true;}return false;};
    auto record=[&](std::vector<Address>& list,Address v){if(v){check(executable_guest(v),"ELF initializer/finalizer target outside guest executable region");list.push_back(v);}};
    auto array=[&](std::vector<Address>& list,Address addr,Address size,bool reverse){if(!addr&&!size)return;check(addr&&size&&size%width==0&&size/width<=4096&&contains(addr,size),"invalid ELF initializer/finalizer array");for(Address i=0;i<size/width;++i){auto slot=reverse?size/width-1-i:i;record(list,read_value(add(addr,mul(slot,width))));}};
    if(tag(12))record(out.initializers,guest(tag(12)));
    array(out.initializers,tag(25),tag(27),false);array(out.finalizers,tag(26),tag(28),true);
    if(tag(13))record(out.finalizers,guest(tag(13)));
    for(auto& r:img.regions)r.address=guest(r.address);
    img.entry=img.entry?guest(img.entry):0;img.preferred_base=base;img.fixed_base=true;img.position_independent=false;return out;
}
}
