#ifdef NDEBUG
#undef NDEBUG
#endif
#include <archlld/loader.hpp>
#include <cassert>
#include <iostream>
#include <stdexcept>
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
static Bytes elf(){Bytes b(0x1010);b[0]=0x7f;b[1]='E';b[2]='L';b[3]='F';b[4]=2;b[5]=1;b[6]=1;put(b,16,2,3);put(b,18,2,62);put(b,20,4,1);put(b,32,8,64);put(b,52,2,64);put(b,54,2,56);put(b,56,2,1);put(b,58,2,64);put(b,64,4,1);put(b,68,4,5);put(b,72,8,0x1000);put(b,80,8,0x2000);put(b,96,8,16);put(b,104,8,0x1000);put(b,112,8,0x1000);b[0x1000]=0xc3;return b;}
static Bytes macho(){Bytes b(0x1010);put(b,0,4,0xfeedfacf);put(b,4,4,0x1000007);put(b,12,4,6);put(b,16,4,2);put(b,20,4,104);auto p=32u;put(b,p,4,25);put(b,p+4,4,72);b[p+8]='T';put(b,p+24,8,0x1000);put(b,p+32,8,0x1000);put(b,p+40,8,0x1000);put(b,p+48,8,16);put(b,p+60,4,5);p+=72;put(b,p,4,0xc);put(b,p+4,4,32);put(b,p+8,4,24);b[p+24]='l';b[p+25]='i';b[p+26]='b';b[0x1000]=0xc3;return b;}
int main(int argc,char** argv){assert(argc>=2);auto registry=archbfo::load_catalog(argv[1]);
    auto e=inspect(registry.open(elf(),"elf64le"));assert(e.position_independent&&e.regions.size()==1&&e.regions[0].contents[0]==0xc3);auto p=inspect(registry.open(pe(),"pe64"));assert(p.regions.size()==2&&p.imports==std::vector<std::string>{"A.dll"});
    auto m=inspect(registry.open(macho(),"macho64le"));assert(m.regions.size()==1&&m.regions[0].permissions==5&&m.imports==std::vector<std::string>{"lib"});
    for(bool wide:{false,true}){
        Resolver resolver;auto raw=pe(wide);auto obj=registry.open(raw,wide?"pe64":"pe32");Address base=wide?0x150000000ull:0x500000;auto prepared=prepare_pe(obj,base,resolver);unsigned width=wide?8:4;
        assert(prepared.fixed_base&&prepared.preferred_base==base&&prepared.entry==base+0x1000&&prepared.bindings.size()==2);assert(prepared.bindings[0].symbol=="Foo"&&prepared.bindings[1].ordinal==17);
        AddressSpace guest;guest.commit(guest.plan("prepared",prepared));auto lease=guest.lease("prepared");assert(integer(AddressSpace::read(lease,base+0x1180,width))==base+0x1000);assert(integer(AddressSpace::read(lease,base+0x10d0,width))==0x12345000);assert(integer(AddressSpace::read(lease,base+0x10d0+width,width))==0x12346000);rejects([&]{guest.plan("rebase",prepared,base+0x100000);});
        auto lower=prepare_pe(obj,wide?0x130000000ull:0x300000,resolver);assert(lower.entry==lower.preferred_base+0x1000);
        resolver.allowed=false;rejects([&]{prepare_pe(obj,base,resolver);});resolver.allowed=true;
        auto bad=raw;put(bad,0x2d0+2*width,width,1);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;put(bad,0x348,2,(1<<12)|0x180);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;put(bad,0x34a,2,((wide?10:3)<<12)|0x180);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;put(bad,0x380,width,wide?UINT64_MAX:UINT32_MAX);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;auto dir=0x98u+(wide?112:96);put(bad,dir+40,4,0);put(bad,dir+44,4,0);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
        bad=raw;put(bad,dir+13*8,4,0x1000);put(bad,dir+13*8+4,4,16);rejects([&]{prepare_pe(registry.open(bad,wide?"pe64":"pe32"),base,resolver);});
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
    AddressSpace space,other;auto a=space.plan("elf",e);auto stale=space.plan("pe",p);rejects([&]{other.commit(a);});space.commit(a);assert(space.version()==1);rejects([&]{space.commit(stale);});rejects([&]{space.plan("collision",e);});
    {auto l=space.lease("elf");assert(l.version()==1&&l.base()==0x2000&&AddressSpace::read(l,0x2000,2)==Bytes({0xc3,0}));assert(AddressSpace::read(l,0x2010,32)==Bytes(32,0));rejects([&]{AddressSpace::read(l,0x2fff,2);});auto host=HostMapping::map(l);assert(*host.host_address(0x2000)==std::byte{0xc3});assert(*host.host_address(0x2010)==std::byte{0});rejects([&]{host.host_address(0x3000);});auto rx=HostMapping::map(l,true);assert(*rx.host_address(0x2000)==std::byte{0xc3});rejects([&]{space.unload("elf");});}
    space.unload("elf");space.commit(space.plan("pe",p,0x400000));{auto l=space.lease("pe");assert(AddressSpace::read(l,0x401000,1)==Bytes{42});assert(AddressSpace::read(l,0x401400,8)==Bytes(8,0));auto host=HostMapping::map(l);assert(*host.host_address(0x401000)==std::byte{42});rejects([&]{HostMapping::map(l,true);});}
    auto wx=e;wx.regions[0].permissions=7;space.commit(space.plan("wx",wx));{auto l=space.lease("wx");rejects([&]{HostMapping::map(l,true);});}space.unload("wx");
    if(argc>2){auto actual=inspect(registry.open(archbfo::load_file(argv[2],64u<<20)));assert(!actual.regions.empty());std::cout<<"actual "<<actual.format<<" regions="<<actual.regions.size()<<" imports="<<actual.imports.size()<<'\n';}
    if(argc>3){SystemLibrary::SymbolLease symbol;{auto lib=SystemLibrary::open(argv[3]);symbol=lib.symbol("strlen");rejects([&]{lib.symbol("archlld_nonexistent_symbol");});}assert(symbol.address());}
    std::cout<<"loader tests passed\n";
}
