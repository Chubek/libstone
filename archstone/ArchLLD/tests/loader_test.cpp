#ifdef NDEBUG
#undef NDEBUG
#endif
#include <archlld/loader.hpp>
#include <cassert>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif
using namespace archlld::loader;
static void put(Bytes&b,std::size_t o,unsigned n,Address v){for(unsigned i=0;i<n;++i)b.at(o+i)=std::uint8_t(v>>(8*i));}
template<class F>static void rejects(F f){bool caught=false;try{f();}catch(const std::exception&){caught=true;}assert(caught);}
static Bytes pe(bool wide=true){
    Bytes b(0x600);put(b,0,2,0x5a4d);put(b,60,4,0x80);put(b,0x80,4,0x4550);put(b,0x84,2,wide?0x8664:0x14c);put(b,0x86,2,1);unsigned optsize=wide?240:224;put(b,0x94,2,optsize);auto o=0x98u;put(b,o,2,wide?523:267);put(b,o+16,4,0x1000);Address base=wide?0x140000000ull:0x400000;put(b,o+(wide?24:28),wide?8:4,base);put(b,o+60,4,0x200);put(b,o+(wide?108:92),4,16);unsigned dir=o+(wide?112:96);put(b,dir+8,4,0x1020);put(b,dir+12,4,40);put(b,dir+40,4,0x1140);put(b,dir+44,4,12);
    auto s=o+optsize;b[s]='.';b[s+1]='d';put(b,s+8,4,0x500);put(b,s+12,4,0x1000);put(b,s+16,4,0x400);put(b,s+20,4,0x200);put(b,s+36,4,0x40000000);b[0x200]=42;
    put(b,0x220,4,0x10a0);put(b,0x220+12,4,0x1080);put(b,0x220+16,4,0x10d0);b[0x280]='A';b[0x281]='.';b[0x282]='d';b[0x283]='l';b[0x284]='l';unsigned width=wide?8:4;put(b,0x2a0,width,0x1100);put(b,0x2a0+width,width,(Address(1)<<(width*8-1))|17);b[0x302]='F';b[0x303]='o';b[0x304]='o';put(b,0x340,4,0x1000);put(b,0x344,4,12);put(b,0x348,2,((wide?10:3)<<12)|0x180);put(b,0x380,width,base+0x1000);return b;
}
struct Resolver final:GuestResolver {
    bool allowed=true;
    std::optional<Address> resolve(std::string_view module,std::string_view symbol)const override {if(allowed&&module=="A.dll"&&symbol=="Foo")return 0x12345000;return {};}
    std::optional<Address> resolve_ordinal(std::string_view module,unsigned ordinal)const override {if(allowed&&module=="A.dll"&&ordinal==17)return 0x12346000;return {};}
};
static Address integer(const Bytes& data){Address v=0;for(unsigned i=0;i<data.size();++i)v|=Address(data[i])<<(8*i);return v;}
static void check_fixups(const Image& image, const AddressSpace::Lease& lease){
    for(const auto& fix:image.fixups){
        assert((fix.bits==32||fix.bits==64)&&!fix.pc_relative&&!fix.is_signed&&!fix.kind.empty());
        auto delta=fix.addend;
        Address computed=fix.symbol;
        if(delta>=0){assert(Address(delta)<=UINT64_MAX-computed);computed+=Address(delta);}
        else{auto magnitude=Address(-(delta+1))+1;assert(magnitude<=computed);computed-=magnitude;}
        assert(computed==fix.encoded);
        assert(integer(AddressSpace::read(lease,fix.address,fix.bits/8))==fix.encoded);
    }
}
static Bytes elf(){Bytes b(0x1010);b[0]=0x7f;b[1]='E';b[2]='L';b[3]='F';b[4]=2;b[5]=1;b[6]=1;put(b,16,2,3);put(b,18,2,62);put(b,20,4,1);put(b,32,8,64);put(b,52,2,64);put(b,54,2,56);put(b,56,2,1);put(b,58,2,64);put(b,64,4,1);put(b,68,4,5);put(b,72,8,0x1000);put(b,80,8,0x2000);put(b,96,8,16);put(b,104,8,0x1000);put(b,112,8,0x1000);b[0x1000]=0xc3;return b;}
static Bytes macho(){Bytes b(0x1010);put(b,0,4,0xfeedfacf);put(b,4,4,0x1000007);put(b,12,4,6);put(b,16,4,2);put(b,20,4,104);auto p=32u;put(b,p,4,25);put(b,p+4,4,72);b[p+8]='T';put(b,p+24,8,0x1000);put(b,p+32,8,0x1000);put(b,p+40,8,0x1000);put(b,p+48,8,16);put(b,p+60,4,5);p+=72;put(b,p,4,0xc);put(b,p+4,4,32);put(b,p+8,4,24);b[p+24]='l';b[p+25]='i';b[p+26]='b';b[0x1000]=0xc3;return b;}
int main(int argc,char** argv){assert(argc>=2);auto registry=archbfo::load_catalog(argv[1]);
    auto e=inspect(registry.open(elf(),"elf64le"));assert(e.position_independent&&e.regions.size()==1&&e.regions[0].contents[0]==0xc3);auto p=inspect(registry.open(pe(),"pe64"));assert(p.regions.size()==2&&p.imports==std::vector<std::string>{"A.dll"});
    auto m=inspect(registry.open(macho(),"macho64le"));assert(m.regions.size()==1&&m.regions[0].permissions==5&&m.imports==std::vector<std::string>{"lib"});
    for(bool wide:{false,true}){
        Resolver resolver;auto raw=pe(wide);auto obj=registry.open(raw,wide?"pe64":"pe32");Address base=wide?0x150000000ull:0x500000;auto prepared=prepare_pe(obj,base,resolver);unsigned width=wide?8:4;
        assert(prepared.fixed_base&&prepared.preferred_base==base&&prepared.entry==base+0x1000&&prepared.bindings.size()==2);assert(prepared.bindings[0].symbol=="Foo"&&prepared.bindings[1].ordinal==17);
        AddressSpace guest;guest.commit(guest.plan("prepared",prepared));auto lease=guest.lease("prepared");assert(integer(AddressSpace::read(lease,base+0x1180,width))==base+0x1000);assert(integer(AddressSpace::read(lease,base+0x10d0,width))==0x12345000);assert(integer(AddressSpace::read(lease,base+0x10d0+width,width))==0x12346000);assert(prepared.fixups.size()==3&&prepared.fixups[0].kind==(wide?"PE_DIR64":"PE_HIGHLOW")&&prepared.fixups[1].kind=="PE_IAT");check_fixups(prepared,lease);rejects([&]{guest.plan("rebase",prepared,base+0x100000);});
        auto lower=prepare_pe(obj,wide?0x130000000ull:0x300000,resolver);assert(lower.entry==lower.preferred_base+0x1000&&lower.fixups.front().addend<0);
        AddressSpace low;low.commit(low.plan("lower",lower));check_fixups(lower,low.lease("lower"));
        if(wide)rejects([&]{prepare_pe(obj,0x9000000000000000ull,resolver);});
        resolver.allowed=false;rejects([&]{prepare_pe(obj,base,resolver);});resolver.allowed=true;
        auto bad=raw;put(bad,0x2d0+2*width,width,1);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;put(bad,0x348,2,(1<<12)|0x180);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;put(bad,0x34a,2,((wide?10:3)<<12)|0x180);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;put(bad,0x380,width,wide?UINT64_MAX:UINT32_MAX);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;auto dir=0x98u+(wide?112:96);put(bad,dir+40,4,0);put(bad,dir+44,4,0);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;put(bad,dir+13*8,4,0x1000);put(bad,dir+13*8+4,4,16);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        // Inspection and export enumeration must not silently accept a
        // directory count that extends past the declared optional header.
        bad=raw;put(bad,0x98u+(wide?108:92),4,17);
        auto truncated_dirs=registry.open(bad,wide?"pe64":"pe32");
        rejects([&]{inspect(truncated_dirs);});
        rejects([&]{pe_exports(truncated_dirs);});
        bad=raw;put(bad,0x22c,4,0);
        auto missing_name=registry.open(bad,wide?"pe64":"pe32");
        rejects([&]{inspect(missing_name);});
        bad=raw;bad[0x280]=0;
        auto empty_name=registry.open(bad,wide?"pe64":"pe32");
        rejects([&]{inspect(empty_name);});
        auto no_dirs=raw;put(no_dirs,0x98u+(wide?108:92),4,0);
        auto no_dirs_obj=registry.open(no_dirs,wide?"pe64":"pe32");
        assert(inspect(no_dirs_obj).imports.empty()&&pe_exports(no_dirs_obj).empty());
    }
    for(bool wide:{false,true}){
        auto raw=pe(wide);const unsigned width=wide?8:4,dir=0x98u+(wide?112:96);
        Address preferred=wide?0x140000000ull:0x400000,base=wide?0x150000000ull:0x500000;
        put(raw,0x98u+(wide?240:224)+36,4,0xe0000000); // guest section contains TLS data and callback
        put(raw,0x96,2,0x2000); // DLL initialization metadata
        put(raw,dir+9*8,4,0x1280);put(raw,dir+9*8+4,4,wide?40:24);
        put(raw,0x480,width,preferred+0x12e0);put(raw,0x480+width,width,preferred+0x12e3);
        put(raw,0x480+2*width,width,preferred+0x12f0);put(raw,0x480+3*width,width,preferred+0x12c0);
        put(raw,0x480+4*width,4,5);put(raw,0x480+4*width+4,4,3u<<20);
        put(raw,0x4c0,width,preferred+0x1000);raw[0x4e0]=1;raw[0x4e1]=2;raw[0x4e2]=3;
        put(raw,dir+44,4,20);put(raw,0x344,4,20);
        for(unsigned i=0;i<4;++i)put(raw,0x34a+2*i,2,((wide?10:3)<<12)|(0x280+i*width));
        put(raw,0x352,2,((wide?10:3)<<12)|0x2c0);
        Resolver resolver;auto obj=registry.open(raw,wide?"pe64":"pe32");
        auto image=prepare_pe(obj,base,resolver,7);assert(image.pe_tls&&image.pe_tls->initial==Bytes({1,2,3}));
        assert(image.pe_tls->zero_fill==5&&image.pe_tls->alignment==4&&image.pe_tls->index_address==base+0x12f0&&image.pe_tls->index==7);
        assert(image.pe_tls->callbacks==std::vector<Address>{base+0x1000}&&image.pe_attach.size()==2);
        AddressSpace space;space.commit(space.plan("tls",image));auto l=space.lease("tls");
        assert(integer(AddressSpace::read(l,base+0x12f0,4))==7);assert(image.fixups.size()==9&&image.fixups[6].kind=="PE_TLS_INDEX");check_fixups(image,l);
        auto bad=raw;put(bad,0x480+2*width,width,preferred+0x9000);
        rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver,7);});
        auto timestamped=pe(wide);put(timestamped,0x224,4,0x1234);put(timestamped,0x2d0,width,0x123);
        auto rebound=prepare_pe(registry.open(timestamped,wide?"pe64":"pe32"),base,resolver);assert(rebound.bindings[0].address==0x12345000);
        put(timestamped,0x220,4,0);rejects([&]{prepare_pe(registry.open(timestamped,wide?"pe64":"pe32"),base,resolver);});
        auto delay=pe(wide);put(delay,dir+13*8,4,0x1280);put(delay,dir+13*8+4,4,64);
        put(delay,0x480,4,1);put(delay,0x484,4,0x1080);put(delay,0x48c,4,0x12e0);put(delay,0x490,4,0x12c0);
        put(delay,0x4c0,width,0x1100);put(delay,0x4c0+width,width,(Address(1)<<(width*8-1))|17);
        auto delayed=prepare_pe(registry.open(delay,wide?"pe64":"pe32"),base,resolver);
        assert(delayed.bindings.size()==4&&delayed.bindings[2].delayed&&delayed.bindings[3].ordinal==17);
        assert(delayed.fixups.size()==5&&delayed.fixups[3].kind=="PE_DELAY_IAT");
        AddressSpace ds;ds.commit(ds.plan("delay",delayed));check_fixups(delayed,ds.lease("delay"));
        auto invalid=delay;put(invalid,0x480,4,0);rejects([&]{prepare_pe(registry.open(invalid,wide?"pe64":"pe32"),base,resolver);});
    }
    {
        auto exported=pe(true);auto opt=0x98u,dir=opt+112;
        put(exported,dir,4,0x1200);put(exported,dir+4,4,0x80);
        // Ordinal 4 -> RVA 0x1000, ordinal 5 -> forwarder DLL.Func.
        put(exported,0x410,4,4);put(exported,0x414,4,2);put(exported,0x418,4,1);
        put(exported,0x41c,4,0x1230);put(exported,0x420,4,0x1238);put(exported,0x424,4,0x123c);
        put(exported,0x430,4,0x1000);put(exported,0x434,4,0x1250);put(exported,0x438,4,0x1240);put(exported,0x43c,2,0);
        exported[0x440]='F';exported[0x441]='o';exported[0x442]='o';
        const std::string target="DLL.Func";std::copy(target.begin(),target.end(),exported.begin()+0x450);
        auto ex=pe_exports(registry.open(exported,"pe64"));assert(ex.size()==2&&ex[0].name=="Foo"&&ex[0].ordinal==4&&ex[0].rva==0x1000&&ex[1].forwarder=="DLL.Func");
        auto broken=exported;put(broken,0x43c,2,5);rejects([&]{pe_exports(registry.open(broken,"pe64"));});
        AddressSpace batch;
        std::vector<AddressSpace::Plan> plans{batch.plan("a",e,0x2000),batch.plan("b",e,0x2000)};
        rejects([&]{batch.commit_batch(plans);});assert(batch.version()==0);
        plans[1]=batch.plan("b",e,0x4000);batch.commit_batch(plans);assert(batch.version()==1);
        {auto one=batch.lease("a");auto two=batch.lease("b");assert(one.version()==two.version());}
    }
    {
        auto make_export=[&](std::string alias,std::string forwarding){
            auto raw=pe(true);unsigned dir=0x98+112;
            put(raw,dir+8,4,0);put(raw,dir+12,4,0); // no import descriptors
            put(raw,dir,4,0x1200);put(raw,dir+4,4,0x80);
            put(raw,0x410,4,17);put(raw,0x414,4,1);put(raw,0x418,4,1);
            put(raw,0x41c,4,0x1230);put(raw,0x420,4,0x1238);put(raw,0x424,4,0x123c);
            put(raw,0x430,4,forwarding.empty()?0x1000:0x1250);put(raw,0x438,4,0x1240);
            std::copy(alias.begin(),alias.end(),raw.begin()+0x440);
            std::copy(forwarding.begin(),forwarding.end(),raw.begin()+0x450);
            return registry.open(raw,"pe64");
        };
        auto root=registry.open(pe(true),"pe64"),a=make_export("Foo","B.Func"),b=make_export("Func","");
        PEModuleProvider provider=[&](std::string_view name)->std::optional<PEModule>{
            if(name=="root.dll")return PEModule{root,0x150000000ull,{}};
            if(name=="a.dll")return PEModule{a,0x160000000ull,{}};
            if(name=="b.dll")return PEModule{b,0x170000000ull,{}};
            return {};
        };
        AddressSpace graph;auto plan=prepare_pe_graph(graph,"ROOT.DLL",provider);
        assert((plan.dependency_order==std::vector<std::string>{"b.dll","a.dll","root.dll"}));
        assert(graph.version()==0);graph.commit_batch(plan.plans);assert(graph.version()==1);
        auto l=graph.lease("root.dll");assert(l.image().bindings.size()==2&&l.image().bindings[0].address==0x170001000ull);
        AddressSpace failure;auto cycle=make_export("Func","A.Foo");
        PEModuleProvider cyclic=[&](std::string_view name)->std::optional<PEModule>{if(name=="b.dll")return PEModule{cycle,0x170000000ull,{}};return provider(name);};
        rejects([&]{prepare_pe_graph(failure,"root.dll",cyclic);});assert(failure.version()==0);
        auto ao=make_export("Foo","B.#17");
        PEModuleProvider ordinal=[&](std::string_view name)->std::optional<PEModule>{if(name=="a.dll")return PEModule{ao,0x160000000ull,{}};return provider(name);};
        auto ordinal_plan=prepare_pe_graph(failure,"root.dll",ordinal);assert(ordinal_plan.plans.size()==3);
        PEModuleProvider overlap=[&](std::string_view name)->std::optional<PEModule>{if(name=="b.dll")return PEModule{b,0x160000000ull,{}};return provider(name);};
        rejects([&]{prepare_pe_graph(failure,"root.dll",overlap);});assert(failure.version()==0);
        failure.commit(failure.plan("other",e));rejects([&]{failure.commit_batch(ordinal_plan.plans);});assert(failure.version()==1);
    }
    AddressSpace space,other;auto a=space.plan("elf",e);auto stale=space.plan("pe",p);rejects([&]{other.commit(a);});space.commit(a);assert(space.version()==1);rejects([&]{space.commit(stale);});rejects([&]{space.plan("collision",e);});
    {auto l=space.lease("elf");assert(l.version()==1&&l.base()==0x2000&&AddressSpace::read(l,0x2000,2)==Bytes({0xc3,0}));assert(AddressSpace::read(l,0x2010,32)==Bytes(32,0));rejects([&]{AddressSpace::read(l,0x2fff,2);});auto host=HostMapping::map(l);assert(*host.host_address(0x2000)==std::byte{0xc3});assert(*host.host_address(0x2010)==std::byte{0});rejects([&]{host.host_address(0x3000);});auto rx=HostMapping::map(l,true);assert(*rx.host_address(0x2000)==std::byte{0xc3});rejects([&]{space.unload("elf");});}
    space.unload("elf");space.commit(space.plan("pe",p,0x400000));{auto l=space.lease("pe");assert(AddressSpace::read(l,0x401000,1)==Bytes{42});assert(AddressSpace::read(l,0x401400,8)==Bytes(8,0));std::size_t host_page=4096;
#ifdef _WIN32
 SYSTEM_INFO system_info{};GetSystemInfo(&system_info);host_page=system_info.dwPageSize;
#else
 auto page=sysconf(_SC_PAGESIZE);if(page>0)host_page=static_cast<std::size_t>(page);
#endif
 if(host_page<=4096){auto host=HostMapping::map(l);assert(*host.host_address(0x401000)==std::byte{42});}
 else rejects([&]{(void)HostMapping::map(l);});rejects([&]{HostMapping::map(l,true);});}
    auto wx=e;wx.regions[0].permissions=7;space.commit(space.plan("wx",wx));{auto l=space.lease("wx");rejects([&]{HostMapping::map(l,true);});}space.unload("wx");
    if(argc>2){auto actual=inspect(registry.open(archbfo::load_file(argv[2],64u<<20)));assert(!actual.regions.empty());std::cout<<"actual "<<actual.format<<" regions="<<actual.regions.size()<<" imports="<<actual.imports.size()<<'\n';}
    if(argc>3){SystemLibrary::SymbolLease symbol;{auto lib=SystemLibrary::open(argv[3]);symbol=lib.symbol("strlen");rejects([&]{lib.symbol("archlld_nonexistent_symbol");});}assert(symbol.address());}
    std::cout<<"loader tests passed\n";
}
