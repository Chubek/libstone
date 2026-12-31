#include <archlld/macho_loader.hpp>
#include <functional>
#include <set>
#include <limits>

namespace archlld::loader {
namespace {
using archbfo::View;
using archbfo::I;
constexpr Address max_operations=1000000,max_patches=32768;
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
Address add(Address a,Address b){check(b<=UINT64_MAX-a,"Mach-O address overflow");return a+b;}
Address add_signed(Address a,I b){
    if(b>=0)return add(a,static_cast<Address>(b));
    auto n=Address(0)-static_cast<Address>(b);check(n<=a,"Mach-O address underflow");return a-n;
}
Address mul(Address a,Address b){check(!a||b<=UINT64_MAX/a,"Mach-O multiplication overflow");return a*b;}
Address read(View b,Address o,unsigned w){return archbfo::read(b,o,w,archbfo::Endian::little);}
struct Cursor {
    View bytes;Address pos=0;
    bool end()const{return pos==bytes.size();}
    unsigned byte(){check(pos<bytes.size(),"truncated dyld stream");return bytes[pos++];}
    Address uleb(){
        Address v=0;
        for(unsigned shift=0;shift<64;shift+=7) {
            unsigned c=byte();Address bits=c&127;
            check(bits<=UINT64_MAX>>shift,"ULEB128 overflow");
            v|=bits<<shift;if(!(c&128))return v;
        }
        throw std::runtime_error("oversized ULEB128");
    }
    I sleb(){
        Address v=0;
        for(unsigned shift=0;shift<64;shift+=7){
            unsigned c=byte();Address bits=c&127;
            if(shift==63)check(bits==0||bits==127,"SLEB128 overflow");
            v|=(bits& (UINT64_MAX>>shift))<<shift;
            if(!(c&128)) {
                if(shift<57&&(c&64))v|=UINT64_MAX<<(shift+7);
                return archbfo::signed_value(v,64);
            }
        }
        throw std::runtime_error("oversized SLEB128");
    }
    std::string string(){
        std::string s;for(;;){unsigned c=byte();if(!c)return s;check(s.size()<4096,"Mach-O name limit");s.push_back(static_cast<char>(c));}
    }
    void padding(){while(!end())check(byte()==0,"unexpected data after dyld DONE");}
};
struct Span {Address offset=0,size=0;};
struct Segment {Address address=0,size=0,offset=0,filesize=0;unsigned maxprot=0,initprot=0;bool pagezero=false;};
struct Model {
    const archbfo::Object& object;
    View raw;
    Image image;
    std::vector<Segment> segments;
    Span rebase,bind,weak,lazy,exports,chains;
    bool dyld=false,chained=false,dynamic_reloc=false,thread_entry=false,has_entry=false;
    Address entryoff=0;
    explicit Model(const archbfo::Object& obj):object(obj),raw(obj.native?View(*obj.native):View{}),image(inspect(obj)){
        check(obj.format&&obj.format->name=="macho64le","Mach-O guest loader supports little-endian 64-bit only");
        auto machine=obj.metadata.at("machine");check(machine==0x1000007||machine==0x100000c,"unsupported Mach-O CPU");
        auto& commands=obj.tables.at("commands");
        Address last=32;
        auto getspan=[&](Address o){Span span{read(raw,o,4),read(raw,o+4,4)};check(bool(span.offset)==bool(span.size),"incomplete dyld info range");if(span.size)(void)archbfo::slice(raw,span.offset,span.size);return span;};
        auto same=[](Span a,Span b){return a.offset==b.offset&&a.size==b.size;};
        for(auto& c:commands){
            auto cmd=c.get("cmd"),n=c.get("size");check(c.offset==last&&n>=8&&n%8==0,"invalid Mach-O load command alignment");last=add(last,n);
            if(cmd==0x19){
                check(n>=72,"short LC_SEGMENT_64");
                Segment s{read(raw,c.offset+24,8),read(raw,c.offset+32,8),read(raw,c.offset+40,8),read(raw,c.offset+48,8),
                    static_cast<unsigned>(read(raw,c.offset+56,4)),static_cast<unsigned>(read(raw,c.offset+60,4)),
                    archbfo::as_text(archbfo::slice(raw,c.offset+8,10))=="__PAGEZERO"};
                check(!(s.maxprot&~7u)&&!(s.initprot&~7u)&&!(s.initprot&~s.maxprot),"invalid Mach-O protection flags");
                check(s.filesize<=s.size,"Mach-O file segment exceeds memory extent");
                if(s.pagezero)check(!s.filesize&&!s.initprot,"invalid PAGEZERO segment");
                else if(s.size)check((s.initprot&6)!=6,"writable executable Mach-O segment");
                segments.push_back(s);
            } else if((cmd&0x7fffffff)==0x22){
                check(!dyld&&n>=48,"duplicate or truncated LC_DYLD_INFO");dyld=true;
                rebase=getspan(c.offset+8);bind=getspan(c.offset+16);weak=getspan(c.offset+24);lazy=getspan(c.offset+32);
                auto e=getspan(c.offset+40);check(!exports.size||!e.size||same(exports,e),"conflicting export trie ranges");if(e.size)exports=e;
            }else if(cmd==0x80000033){
                check(n>=16,"short LC_DYLD_EXPORTS_TRIE");auto e=getspan(c.offset+8);check(!exports.size||same(exports,e),"conflicting export trie ranges");if(e.size)exports=e;
            }else if(cmd==0x80000034){check(!chained&&n>=16,"duplicate or short LC_DYLD_CHAINED_FIXUPS");chained=true;chains=getspan(c.offset+8);check(chains.size,"empty chained fixups");}
            else if(cmd==0xb){
                check(n>=80,"short LC_DYSYMTAB");dynamic_reloc|=read(raw,c.offset+68,4)!=0||read(raw,c.offset+76,4)!=0;
            }else if(cmd==0x80000028){
                check(n>=24&&!has_entry,"duplicate or short LC_MAIN");has_entry=true;entryoff=read(raw,c.offset+8,8);
            }else if(cmd==4||cmd==5)thread_entry=true;
            else if(cmd==0x21||cmd==0x2c){
                check(n>=20&&!read(raw,c.offset+16,4),"encrypted Mach-O image unsupported");
            }
        }
        check(last==add(32,obj.metadata.at("cmds_size")),"Mach-O load command extent mismatch");
        check(std::any_of(segments.begin(),segments.end(),[&](auto& s){
            return !s.pagezero&&s.address==image.preferred_base&&!s.offset&&s.filesize>=32;
        }),"Mach-O image header is not mapped at preferred base");
        std::vector<Span> spans;
        for(auto x:{rebase,bind,weak,lazy,exports,chains})if(x.size){
            check(x.offset>=last,"dyld info overlaps load commands");
            for(auto y:spans)check(add(x.offset,x.size)<=y.offset||add(y.offset,y.size)<=x.offset,"overlapping dyld info ranges");
            spans.push_back(x);
        }
    }
    View view(Span s)const{return archbfo::slice(raw,s.offset,s.size);}
    bool mapped(Address address,bool one_past=false)const{
        for(auto& r:image.regions)if(address>=r.address&&(address-r.address<r.size||(one_past&&address-r.address==r.size)))return true;
        return false;
    }
    std::string module(I ordinal)const{
        if(ordinal>0){check(static_cast<Address>(ordinal)<=image.imports.size(),"dyld library ordinal out of range");return image.imports[static_cast<size_t>(ordinal-1)];}
        if(ordinal==0)return "@self";
        if(ordinal==-1)return "@main";
        if(ordinal==-2)return "@flat";
        if(ordinal==-3)return "@weak";
        throw std::runtime_error("unsupported dyld special library ordinal");
    }
};
std::vector<MachOExport> exports(const Model& m){
    std::vector<MachOExport> out;std::set<std::string,std::less<>> unique;
    auto emit=[&](MachOExport e){check(!e.name.empty()&&unique.insert(e.name).second,"duplicate/empty Mach-O export");check(out.size()<65536,"export count limit");out.push_back(std::move(e));};
    if(m.exports.size){
        auto trie=m.view(m.exports);std::set<Address> active;Address gas=max_operations;
        std::function<void(Address,std::string,unsigned)> walk=[&](Address offset,std::string prefix,unsigned depth){
            check(depth<256&&gas&&offset<trie.size()&&active.insert(offset).second,"invalid/cyclic export trie node");--gas;
            Cursor node{trie,offset};auto size=node.uleb();check(size<=trie.size()-node.pos,"export terminal exceeds trie");
            if(size){
                Cursor t{archbfo::slice(trie,node.pos,size)};auto flags=t.uleb();check(!(flags&~Address(0x1f)),"unknown export flags");
                MachOExport e;e.name=prefix;e.flags=flags;
                if(flags&8){
                    check(!(flags&3)&&!(flags&16),"invalid reexport flags");auto ord=t.uleb();check(ord&&ord<=INT64_MAX,"bad reexport ordinal");
                    e.reexport_module=m.module(static_cast<I>(ord));e.reexport_name=t.string();if(e.reexport_name.empty())e.reexport_name=e.name;
                }else{
                    check(!(flags&16),"stub/resolver export not supported");auto value=t.uleb();auto kind=flags&3;
                    check(kind==0||kind==2,"thread-local/unsupported Mach-O export kind");
                    e.absolute=kind==2;e.address=e.absolute?value:add(m.image.preferred_base,value);e.rva=e.absolute?0:value;
                    check(e.absolute||m.mapped(e.address),"export target outside mapped image");
                }
                check(t.end(),"trailing export terminal bytes");emit(std::move(e));
            }
            node.pos+=size;auto count=node.byte();
            for(unsigned i=0;i<count;++i){
                auto suffix=node.string();check(!suffix.empty()&&prefix.size()+suffix.size()<=4096,"invalid export trie edge");
                auto child=node.uleb();walk(child,prefix+suffix,depth+1);
            }
            active.erase(offset);
        };
        walk(0,{},0);
    }else{
        // A stripped image may omit nlist; where present expose externally
        // visible section/absolute definitions, not undefined/STAB/PEXT.
        for(auto* s:m.object.select(archbfo::Role::symbol)){
            auto type=s->get("type");if((type&0xe0)||!(type&1)||(type&0x10))continue;
            auto kind=type&0xe;if(kind==0)continue;
            check(kind==2||kind==0xe,"unsupported external Mach-O symbol kind");
            MachOExport e;e.name=std::string(s->text("name"));e.address=s->get("value");e.absolute=kind==2;
            if(!e.absolute){check(m.mapped(e.address),"nlist export outside mapped image");e.rva=e.address-m.image.preferred_base;}
            if(s->get("desc")&0x80)e.flags|=4;
            emit(std::move(e));
        }
    }
    return out;
}
struct Fixer {
    Model& m;Address base;const GuestResolver& resolver;
    Address gas=max_operations;
    std::map<Address,unsigned> patched;
    std::map<Address,size_t> proof_index;
    struct State {Address segment=UINT64_MAX,offset=0;unsigned type=1,flags=0;I ordinal=0,addend=0;std::string symbol;};
    Address slide(Address value)const{
        if(base>=m.image.preferred_base)return add(value,base-m.image.preferred_base);
        auto delta=m.image.preferred_base-base;check(delta<=value,"Mach-O slide underflow");return value-delta;
    }
    I slide_delta()const{
        auto preferred=m.image.preferred_base;
        if(base>=preferred){check(base-preferred<=INT64_MAX,"Mach-O proof slide exceeds signed range");return static_cast<I>(base-preferred);}
        auto distance=preferred-base;check(distance<=Address(INT64_MAX)+1,"Mach-O proof slide exceeds signed range");
        return distance==Address(INT64_MAX)+1?INT64_MIN:-static_cast<I>(distance);
    }
    void evidence(Address address,Address symbol,I delta,Address value,const char* kind){
        Fixup f{};f.address=slide(address);f.symbol=symbol;f.addend=delta;f.bits=64;
        f.encoded=value;f.pc_relative=false;f.is_signed=false;f.kind=kind;
        auto [it,fresh]=proof_index.emplace(f.address,m.image.fixups.size());
        if(fresh)m.image.fixups.push_back(std::move(f));
        else m.image.fixups[it->second]=std::move(f);
    }
    void set_segment(State& s,unsigned seg,Address off){
        check(seg<m.segments.size()&&!m.segments[seg].pagezero&&off<=m.segments[seg].size,"invalid dyld segment/offset");
        s.segment=seg;s.offset=off;
    }
    void advance(State& s,Address n){
        check(s.segment<m.segments.size(),"dyld segment not selected");s.offset=add(s.offset,n);
        check(s.offset<=m.segments[s.segment].size,"dyld address exceeds segment");
    }
    std::pair<Region*,Address> slot(State& s,unsigned alignment=8) {
        check(s.type==1,"unsupported dyld fixup type");
        check(s.segment<m.segments.size(),"dyld segment not selected");
        auto& seg=m.segments[s.segment];check(!seg.pagezero&&(seg.maxprot&2)&&!(seg.initprot&4),"fixup into non-writable or executable Mach-O segment");
        check(add(seg.address,s.offset)%alignment==0&&s.offset<=seg.size&&8<=seg.size-s.offset,"fixup pointer outside/alignment of segment");
        for(auto& r:m.image.regions)if(r.address==seg.address&&r.size==seg.size)return {&r,s.offset};
        throw std::runtime_error("fixup segment not mapped");
    }
    Address old(State& s,unsigned alignment=8){auto [r,o]=slot(s,alignment);check(o<=r->contents.size()&&8<=r->contents.size()-o,"rebase pointer is not file-backed");return read(r->contents,o,8);}
    void patch(State& s,Address value,unsigned phase,unsigned alignment=8){
        auto [r,o]=slot(s,alignment);Address address=add(r->address,o);
        check(gas&&patched.size()<max_patches,"dyld fixup budget");--gas;
        auto next=patched.lower_bound(address);
        if(next!=patched.end()&&next->first!=address)check(next->first-address>=8,"overlapping dyld fixups");
        if(next!=patched.begin())check(address-std::prev(next)->first>=8,"overlapping dyld fixups");
        auto [it,inserted]=patched.emplace(address,phase);
        // Classic lazy pointers may first be rebased to a local helper, then
        // eagerly rebound here. Permit only that defined exact-slot transition.
        check(inserted||(it->second==1&&phase==4),"overlapping/duplicate dyld fixups");
        it->second=phase;
        if(o+8>r->contents.size())r->contents.resize(static_cast<size_t>(o+8));
        archbfo::put(r->contents,o,8,value,archbfo::Endian::little);
    }
    void rebase_one(State& s){
        auto value=old(s);check(m.mapped(value,true),"rebase pointer target outside image");auto [r,o]=slot(s);auto relocated=slide(value);patch(s,relocated,1);evidence(add(r->address,o),value,slide_delta(),relocated,"macho-classic-rebase");advance(s,8);
    }
    void chained_fixups(){
        if(!m.chained)return;
        check(!m.rebase.size&&!m.bind.size&&!m.weak.size&&!m.lazy.size,"mixed classic and chained fixups unsupported");
        auto b=m.view(m.chains);check(b.size()>=28&&!read(b,0,4),"unsupported chained fixups header");
        auto starts=read(b,4,4),imports=read(b,8,4),symbols=read(b,12,4),count=read(b,16,4);
        auto fmt=read(b,20,4);check(!read(b,24,4),"compressed chained symbols unsupported");
        check(fmt>=1&&fmt<=3&&count<=max_patches,"unsupported chained imports format/count");
        auto width=fmt==1?4u:fmt==2?8u:16u;
        check(starts>=28&&starts<=imports&&imports<=symbols&&symbols<=b.size()&&mul(count,width)<=symbols-imports,
              "invalid chained metadata extent");
        check(imports-starts>=4,"truncated chained starts");
        auto segcount=read(b,starts,4),start_table_end=add(starts,add(4,mul(segcount,4)));
        check(segcount==m.segments.size()&&start_table_end<=imports,"invalid chained segment table");
        struct Import{std::string module,name;I addend;bool weak;};
        std::vector<Import> targets;targets.reserve(count);
        for(Address i=0;i<count;++i){
            auto off=imports+i*width,word=read(b,off,fmt==3?8:4);
            unsigned bits=fmt==3?16:8;Address mask=(Address(1)<<bits)-1,ord=word&mask;
            // Only top fifteen encodings are signed special ordinals; 0xf0/0xfff0 are positive.
            I ordinal=ord>mask-15?archbfo::signed_value(ord,bits):static_cast<I>(ord);
            check(fmt!=3||!(word&0xfffe0000ULL),"reserved chained import bits");
            auto nameoff=fmt==3?word>>32:word>>9;
            check(nameoff<b.size()-symbols,"chained symbol name offset");
            Cursor c{b,symbols+nameoff};auto name=c.string();check(!name.empty(),"empty chained symbol");
            I delta=fmt==1?0:archbfo::signed_value(read(b,off+(fmt==2?4:8),fmt==2?4:8),fmt==2?32:64);
            targets.push_back({m.module(ordinal),std::move(name),delta,bool((word>>bits)&1)});
        }
        std::vector<Span> ranges;unsigned uniform_format=0;
        for(Address i=0;i<segcount;++i){
            if(!gas)throw std::runtime_error("chained metadata budget");--gas;
            auto relative=read(b,starts+4+i*4,4);if(!relative)continue;
            auto p=add(starts,relative);
            check(p>=start_table_end&&p<=imports&&imports-p>=22,"invalid chained segment metadata offset");
            auto n=read(b,p,4),page=read(b,p+4,2),format=read(b,p+6,2),pages=read(b,p+20,2);
            check(n>=22&&n<=imports-p&&n==add(22,mul(pages,2)),"invalid chained segment metadata size");
            for(auto r:ranges)check(p+n<=r.offset||r.offset+r.size<=p,"overlapping chained segment metadata");
            ranges.push_back({p,n});
            check((format==2||format==6)&&(!uniform_format||uniform_format==format),"unsupported/mixed chained pointer format");
            uniform_format=static_cast<unsigned>(format);
            auto& seg=m.segments[i];
            check(!seg.pagezero&&seg.address>=m.image.preferred_base&&read(b,p+8,8)==seg.address-m.image.preferred_base,
                "chained segment offset mismatch");
            check((page==4096||page==16384)&&!read(b,p+16,4)&&pages<=seg.size/page+(seg.size%page!=0),"invalid chained page layout");
            for(Address j=0;j<pages;++j){
                check(gas,"chained page budget");--gas;
                auto offset=read(b,p+22+j*2,2);
                if(offset==0xffff)continue;
                check(!(offset&0x8000)&&offset%4==0,"unsupported multi-start or unaligned chain");
                auto first=mul(j,page),end=std::min(add(first,page),seg.size);
                State s;set_segment(s,static_cast<unsigned>(i),add(first,offset));
                for(;;){
                    check(s.offset<=end&&8<=end-s.offset,"chained pointer crosses page");
                    auto address=add(seg.address,s.offset);
                    auto next_patch=patched.lower_bound(address);
                    check(next_patch==patched.end()||next_patch->first-address>=8,"overlapping chained fixups");
                    if(next_patch!=patched.begin())check(address-std::prev(next_patch)->first>=8,"overlapping chained fixups");
                    auto raw=old(s,4),next=(raw>>51)&0xfff;
                    if(raw>>63){
                        auto index=raw&0xffffff,small=(raw>>24)&0xff;
                        check(!((raw>>32)&0x7ffff)&&index<targets.size(),"invalid chained bind word");
                        const auto& t=targets[index];
                        check(t.addend<=INT64_MAX-static_cast<I>(small),"chained bind addend overflow");
                        auto delta=t.addend+static_cast<I>(small);
                        auto resolved=resolver.resolve(t.module,t.name);
                        bool found=resolved&&*resolved;
                        check(found||t.weak,"unresolved chained bind");
                        check(found||!delta,"unresolved weak chained bind with addend");
                        auto value=found?add_signed(*resolved,delta):Address(0);
                        patch(s,value,5,4);evidence(address,found?*resolved:Address(0),delta,value,"macho-chained-bind");
                        m.image.bindings.push_back({t.module,t.name,std::nullopt,slide(address),value,false});
                    }else{
                        // High-byte tags are not interpreted by AddressSpace. Reject rather than discard them.
                        check(!((raw>>36)&0x7fff),"tagged or reserved chained rebase bits");
                        auto value=raw&0xfffffffffULL;
                        if(format==6)value=add(m.image.preferred_base,value);
                        check(m.mapped(value,true),"chained rebase target outside image");
                        auto relocated=slide(value);patch(s,relocated,5,4);evidence(address,value,slide_delta(),relocated,"macho-chained-rebase");
                    }
                    if(!next)break;
                    check(next>=2,"overlapping chained pointer stride");
                    advance(s,mul(next,4));
                }
            }
        }
    }
    void rebasing(){
        if(!m.rebase.size)return;
        Cursor c{m.view(m.rebase)};State s;
        while(!c.end()){
            check(gas,"dyld opcode budget");--gas;auto b=c.byte(),op=b&0xf0,imm=b&0xf;
            if(op==0){check(!imm,"invalid rebase DONE");c.padding();return;}
            if(op==0x10){check(imm==1,"unsupported rebase type");s.type=imm;}
            else if(op==0x20){set_segment(s,imm,c.uleb());}
            else if(op==0x30){check(!imm,"reserved rebase bits");advance(s,c.uleb());}
            else if(op==0x40)advance(s,mul(imm,8));
            else if(op==0x50){for(unsigned i=0;i<imm;++i)rebase_one(s);}
            else if(op==0x60){check(!imm,"reserved rebase bits");auto n=c.uleb();check(n<=max_patches,"rebase repeat limit");for(Address i=0;i<n;++i)rebase_one(s);}
            else if(op==0x70){check(!imm,"reserved rebase bits");auto skip=c.uleb();rebase_one(s);advance(s,skip);}
            else if(op==0x80){check(!imm,"reserved rebase bits");auto n=c.uleb(),skip=c.uleb();check(n<=max_patches,"rebase repeat limit");for(Address i=0;i<n;++i){rebase_one(s);advance(s,skip);}}
            else throw std::runtime_error("unsupported dyld rebase opcode");
        }
        throw std::runtime_error("dyld rebase stream missing DONE");
    }
    void bind_one(State& s,unsigned phase){
        check(!s.symbol.empty(),"bind symbol not selected");auto module=m.module(s.ordinal);
        auto value=resolver.resolve(module,s.symbol);
        bool resolved=value.has_value()&&*value!=0;
        check(resolved||(s.flags&1),"unresolved Mach-O bind symbol");
        check(resolved||!s.addend,"unresolved weak import with nonzero addend");
        auto address=resolved?add_signed(*value,s.addend):Address(0);
        auto [r,o]=slot(s);auto target=slide(add(r->address,o));patch(s,address,phase);evidence(add(r->address,o),resolved?*value:Address(0),s.addend,address,"macho-classic-bind");
        m.image.bindings.push_back({module,s.symbol,std::nullopt,target,address,false});advance(s,8);
    }
    void binding(Span span,unsigned phase){
        if(!span.size)return;
        Cursor c{m.view(span)};State s;s.ordinal=phase==3?-3:0;bool done=false;
        while(!c.end()){
            check(gas,"dyld opcode budget");--gas;auto b=c.byte(),op=b&0xf0,imm=b&0xf;
            if(op==0){check(!imm,"invalid bind DONE");done=true;if(phase!=4){c.padding();return;}s=State{};continue;}
            done=false;
            if(op==0x10){s.ordinal=imm;}
            else if(op==0x20){check(!imm,"reserved bind bits");auto ord=c.uleb();check(ord<=INT64_MAX,"dyld ordinal overflow");s.ordinal=static_cast<I>(ord);}
            else if(op==0x30)s.ordinal=imm?static_cast<I>(imm)-16:0;
            else if(op==0x40){check(!(imm&~9u),"unsupported dyld symbol flags");s.flags=imm;s.symbol=c.string();}
            else if(op==0x50){check(imm==1,"unsupported bind fixup type");s.type=imm;}
            else if(op==0x60){check(!imm,"reserved bind bits");s.addend=c.sleb();}
            else if(op==0x70)set_segment(s,imm,c.uleb());
            else if(op==0x80){check(!imm,"reserved bind bits");advance(s,c.uleb());}
            else if(op==0x90){check(!imm,"reserved bind bits");bind_one(s,phase);}
            else if(op==0xa0){check(!imm,"reserved bind bits");auto skip=c.uleb();bind_one(s,phase);advance(s,skip);}
            else if(op==0xb0){bind_one(s,phase);advance(s,mul(imm,8));}
            else if(op==0xc0){check(!imm,"reserved bind bits");auto n=c.uleb(),skip=c.uleb();check(n<=max_patches,"bind repeat limit");for(Address i=0;i<n;++i){bind_one(s,phase);advance(s,skip);}}
            else throw std::runtime_error("unsupported dyld bind opcode (including threaded binds)");
        }
        check(done,"dyld bind stream missing DONE");
    }
};
}
std::vector<MachOExport> macho_exports(const archbfo::Object& obj){return exports(Model(obj));}
Image prepare_macho(const archbfo::Object& obj,Address base,const GuestResolver& resolver){
    Model m(obj);check(!m.dynamic_reloc&&obj.select(archbfo::Role::relocation).empty(),"classic raw Mach-O relocations unsupported");
    check(!m.thread_entry,"LC_THREAD/LC_UNIXTHREAD entry state unsupported");
    check(m.has_entry==(obj.metadata.at("type")==2),"LC_MAIN must be present exactly for executable images");
    for(auto* s:obj.select(archbfo::Role::section))check(!s->get("tls_kind"),"Mach-O TLS/TLV unsupported");
    check(base==m.image.preferred_base||m.rebase.size||m.chained,"cannot slide Mach-O without fixup data");
    // Resolve only the declared classic stream profile. An image without bind
    // records must not silently leave external undefined nlist imports.
    if(!m.chained&&!m.bind.size&&!m.lazy.size&&!m.weak.size)for(auto* s:obj.select(archbfo::Role::symbol))
        if((s->get("type")&0xe1)==1&&(s->get("type")&0xe)==0)check(false,"Mach-O undefined symbols without bind stream");
    (void)exports(m); // reject unsupported export semantics in prepared images
    auto extent=add(m.image.regions.back().address,m.image.regions.back().size)-m.image.preferred_base;
    check(extent<=UINT64_MAX-base,"Mach-O guest image address overflow");
    Fixer fix{m,base,resolver,max_operations,{},{}};fix.chained_fixups();fix.rebasing();fix.binding(m.bind,2);fix.binding(m.weak,3);fix.binding(m.lazy,4);
    for(auto* s:obj.select(archbfo::Role::symbol))
        if((s->get("type")&0xe1)==1&&(s->get("type")&0xe)==0) {
            auto name=s->text("name");
            check(!name.empty()&&std::any_of(m.image.bindings.begin(),m.image.bindings.end(),[&](const auto& b){return b.symbol==name;}),
                  "Mach-O undefined external lacks explicit bind");
        }
    if(m.has_entry){
        bool found=false;for(auto& s:m.segments)if(!s.pagezero&&(s.initprot&4)&&m.entryoff>=s.offset&&m.entryoff-s.offset<s.filesize){
            check(!found,"ambiguous LC_MAIN entry");found=true;m.image.entry=fix.slide(add(s.address,m.entryoff-s.offset));}
        check(found,"LC_MAIN points outside executable file-backed segment");
    }
    for(auto& r:m.image.regions)r.address=fix.slide(r.address);
    m.image.preferred_base=base;m.image.fixed_base=true;m.image.position_independent=false;
    return std::move(m.image);
}
}
