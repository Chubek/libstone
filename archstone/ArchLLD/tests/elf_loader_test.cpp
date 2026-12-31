#ifdef NDEBUG
#undef NDEBUG
#endif
#include <archlld/elf_loader.hpp>
#include <archlld/proof.hpp>
#include <cassert>
#include <iostream>
using namespace archlld::loader;
static void put(Bytes&b,std::size_t o,unsigned n,Address v){for(unsigned i=0;i<n;++i)b.at(o+i)=std::uint8_t(v>>(8*i));}
static Address integer(const Bytes& data){Address v=0;for(unsigned i=0;i<data.size();++i)v|=Address(data[i])<<(8*i);return v;}
template<class F>static void rejects(F f){bool caught=false;try{f();}catch(const std::exception&){caught=true;}assert(caught);}
struct Resolver final:GuestResolver {
    bool allowed=true;
    std::optional<Address> resolve(std::string_view module,std::string_view symbol)const override {assert(module.empty());if(allowed&&symbol=="external")return 0x12345000;if(allowed&&symbol=="hook")return 0x12346000;return {};}
};
static void check_fixups(const Image& image,const AddressSpace::Lease& lease){
    for(const auto& f:image.fixups){
        assert(f.kind.starts_with("ELF_")&&!f.pc_relative&&!f.is_signed);
        assert(integer(AddressSpace::read(lease,f.address,f.bits/8))==f.encoded);
        archlld::RelocationClaim claim{f.symbol,f.address,f.addend,f.bits,f.pc_relative,f.is_signed,f.encoded};
        const auto evidence=archlld::prove_relocation(claim);assert(archlld::verify_relocation(claim,evidence));
        claim.encoded^=1;assert(!archlld::verify_relocation(claim,evidence));
    }
}
static Bytes fixture(unsigned machine){
    bool wide=machine!=3;unsigned w=wide?8:4;Bytes b(0x2100);b[0]=0x7f;b[1]='E';b[2]='L';b[3]='F';b[4]=wide?2:1;b[5]=1;b[6]=1;put(b,16,2,3);put(b,18,2,machine);put(b,20,4,1);unsigned eh=wide?64:52,ph=wide?56:32;put(b,wide?32:28,w,eh);put(b,wide?52:40,2,eh);put(b,wide?54:42,2,ph);put(b,wide?56:44,2,4);put(b,wide?58:46,2,wide?64:40);
    auto segment=[&](unsigned idx,unsigned type,unsigned flags,Address off,Address va,Address fs,Address ms,Address alignment){auto p=eh+idx*ph;put(b,p,4,type);put(b,p+(wide?4:24),4,flags);put(b,p+(wide?8:4),w,off);put(b,p+(wide?16:8),w,va);put(b,p+(wide?32:16),w,fs);put(b,p+(wide?40:20),w,ms);put(b,p+(wide?48:28),w,alignment);};
    auto d=0x200u;auto tag=[&](Address k,Address v){put(b,d,w,k);put(b,d+w,w,v);d+=2*w;};
    tag(1,14);tag(4,0x500);tag(5,0x600);tag(10,32);tag(6,0x640);tag(11,wide?24:16);tag(wide?7:17,0x700);tag(wide?8:18,4*w*(wide?3:2));tag(wide?9:19,w*(wide?3:2));tag(23,0x790);tag(2,w*(wide?3:2));tag(20,wide?7:17);tag(12,0x2000);tag(25,0x920);tag(27,w);tag(0,0);
    segment(0,1,6,0,0,0x1000,0x2000,0x1000);segment(1,1,5,0x2000,0x2000,0x100,0x1000,0x1000);segment(2,2,6,0x200,0x200,d-0x200,d-0x200,w);segment(3,7,4,0x880,0x880,4,8,4);
    put(b,0x500,4,1);put(b,0x504,4,3);put(b,0x508,4,1);const std::string names("\0external\0own\0libdep.so\0",24);std::copy(names.begin(),names.end(),b.begin()+0x600);
    unsigned sym=wide?24:16;auto p=0x640u+sym;put(b,p,4,1);put(b,p+(wide?4:12),1,0x11);p+=sym;put(b,p,4,10);put(b,p+(wide?4:12),1,0x12);put(b,p+(wide?6:14),2,1);put(b,p+(wide?8:4),w,0x2000);put(b,p+(wide?16:8),w,1);
    Address relative=machine==183?1027:machine==243?3:8,absolute=machine==183?257:machine==243?2:1,global=machine==183?1025:6,jump=machine==183?1026:machine==243?5:7;
    auto rel=[&](unsigned at,Address link,Address kind,Address index,Address a){put(b,at,w,link);put(b,at+w,w,(index<<(wide?32:8))|kind);if(wide)put(b,at+2*w,w,a);else put(b,link,w,a);};auto stride=w*(wide?3:2);
    rel(0x700,0x900,relative,0,0x2000);rel(0x700+stride,0x908,absolute,1,4);rel(0x700+2*stride,0x910,machine==243?absolute:global,1,0);rel(0x700+3*stride,0x920,relative,0,0x2000);rel(0x790,0x930,jump,1,0);b[0x880]=29;b[0x2000]=0xc3;return b;
}
int main(int argc,char** argv){assert(argc>=2);auto registry=archbfo::load_catalog(argv[1]);Resolver resolver;
    for(unsigned machine:{62u,183u,243u,3u}){bool wide=machine!=3;unsigned w=wide?8:4;auto raw=fixture(machine);auto format=wide?"elf64le":"elf32le";auto object=registry.open(raw,format);auto result=prepare_elf(object,0x400000,resolver);assert(result.image.fixed_base&&result.image.preferred_base==0x400000&&!result.image.position_independent);assert(result.image.bindings.size()==3&&result.image.imports==std::vector<std::string>{"libdep.so"});assert(result.exports.size()==1&&result.exports[0].name=="own"&&result.exports[0].address==0x402000);assert(result.tls&&result.tls->address==0x400880&&result.tls->initial[0]==29&&result.tls->size==8);assert(result.initializers==std::vector<Address>({0x402000,0x402000}));
        AddressSpace space;space.commit(space.plan("guest",result.image));auto lease=space.lease("guest");assert(result.image.fixups.size()==5);check_fixups(result.image,lease);assert(integer(AddressSpace::read(lease,0x400900,w))==0x402000);assert(integer(AddressSpace::read(lease,0x400908,w))==0x12345004);assert(integer(AddressSpace::read(lease,0x400910,w))==0x12345000);assert(integer(AddressSpace::read(lease,0x400930,w))==0x12345000);rejects([&]{space.plan("wrong",result.image,0x500000);});
        resolver.allowed=false;rejects([&]{prepare_elf(object,0x400000,resolver);});
        auto weak=raw;put(weak,0x640+(wide?24:16)+(wide?4:12),1,0x21);auto wr=prepare_elf(registry.open(weak,format),0x400000,resolver);assert(wr.image.bindings.size()==3&&wr.image.bindings[0].address==0);assert(wr.image.fixups[1].symbol==0&&wr.image.fixups[1].encoded==4);resolver.allowed=true;
        auto negative=raw;put(negative,wide?0x700+24+16:0x908,w,Address(0)-4);
        auto nr=prepare_elf(registry.open(negative,format),0x400000,resolver);
        assert(nr.image.fixups[1].addend==-4&&nr.image.fixups[1].encoded==0x12344ffc);
        auto self=raw;auto stride=w*(wide?3:2);auto absolute=machine==183?257u:machine==243?2u:1u;put(self,0x700+stride+w,w,(Address(2)<<(wide?32:8))|absolute);auto sr=prepare_elf(registry.open(self,format),0x400000,resolver);assert(sr.image.bindings.size()==2);
        auto bad=raw;put(bad,0x700+w,w,0xff);rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        bad=raw;put(bad,0x700+w*(wide?3:2),w,0x900);rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        bad=raw;put(bad,0x700,w,0x2000);rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        bad=raw;put(bad,0x200,w,36);rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        bad=raw;put(bad,(wide?64:52)+(wide?48:28),w,3);rejects([&]{prepare_elf(registry.open(bad,format),0,resolver);});
        bad=raw;put(bad,(wide?64:52)+3*(wide?56:32)+(wide?48:28),w,3);rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        auto counted=raw;put(counted,0x200+12*2*w,w,wide?0x6ffffff9:0x6ffffffa);put(counted,0x200+13*2*w-w,w,1);
        auto cr=prepare_elf(registry.open(counted,format),0x400000,resolver);assert(cr.image.fixups.size()==5);
        bad=counted;put(bad,0x200+13*2*w-w,w,2);rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        bad=counted;put(bad,0x200+13*2*w-w,w,5);rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        bad=counted;put(bad,0x700+w,w,0);rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        bad=counted;put(bad,0x700+w,w,(Address(1)<<(wide?32:8))|(machine==183?1027:machine==243?3:8));rejects([&]{prepare_elf(registry.open(bad,format),0x400000,resolver);});
        if(wide){
            bad=raw;put(bad,0x710,w,UINT64_MAX);rejects([&]{prepare_elf(registry.open(bad,format),0,resolver);});
            auto extreme=raw;put(extreme,0x710,w,Address(1)<<63);
            auto ex=prepare_elf(registry.open(extreme,format),0x8000000000400000ull,resolver);
            assert(ex.image.fixups[0].addend==INT64_MIN&&ex.image.fixups[0].encoded==0x400000);
            archlld::RelocationClaim claim{ex.image.fixups[0].symbol,ex.image.fixups[0].address,INT64_MIN,64,false,false,0x400000};
            assert(archlld::verify_relocation(claim,archlld::prove_relocation(claim)));
        }
    }
    {
        auto shifted=fixture(62);constexpr Address preferred=0x500000,base=0x400000;
        auto get=[&](Address o){return archbfo::read(shifted,o,8,archbfo::Endian::little);};
        auto shift=[&](Address o){put(shifted,o,8,get(o)+preferred);};
        for(unsigned i=0;i<4;++i)shift(64+i*56+16);
        for(unsigned i=0x200;get(i);i+=16){auto tag=get(i);if(tag==4||tag==5||tag==6||tag==7||tag==23||tag==12||tag==25)shift(i+8);}
        shift(0x640+2*24+8);
        for(unsigned i=0;i<4;++i){shift(0x700+i*24);if(i==0||i==3)shift(0x700+i*24+16);}
        shift(0x790);
        auto result=prepare_elf(registry.open(shifted,"elf64le"),base,resolver);
        assert(result.image.fixups[0].symbol==base&&result.image.fixups[0].addend==0x2000&&result.image.fixups[0].encoded==base+0x2000);
        AddressSpace space;space.commit(space.plan("negative-bias",result.image));check_fixups(result.image,space.lease("negative-bias"));
    }
    {auto raw=fixture(62);put(raw,16,2,2);put(raw,56,2,2);put(raw,24,8,0x2000);auto obj=registry.open(raw,"elf64le");auto fixed=prepare_elf(obj,0,resolver);assert(fixed.image.fixed_base&&fixed.image.entry==0x2000&&fixed.image.bindings.empty());rejects([&]{prepare_elf(obj,0x400000,resolver);});}
    if(argc>2){auto actual=registry.open(archbfo::load_file(argv[2],64u<<20));auto result=prepare_elf(actual,0x60000000,resolver);assert(!result.exports.empty()&&!result.image.bindings.empty()&&!result.initializers.empty()&&result.tls);AddressSpace space;space.commit(space.plan("actual",result.image));auto lease=space.lease("actual");assert(!result.image.fixups.empty());check_fixups(result.image,lease);unsigned width=actual.format->name=="elf64le"?8:4;for(auto& b:result.image.bindings)assert(integer(AddressSpace::read(lease,b.slot,width))==b.address);assert(integer(result.tls->initial)==41);std::cout<<"actual shared ELF exports="<<result.exports.size()<<" bindings="<<result.image.bindings.size()<<" initializers="<<result.initializers.size()<<'\n';}
    if(argc>3){auto actual=registry.open(archbfo::load_file(argv[3],64u<<20));auto base=inspect(actual).preferred_base;auto result=prepare_elf(actual,base,resolver);assert(result.image.fixed_base&&result.image.entry);rejects([&]{prepare_elf(actual,base+0x100000,resolver);});std::cout<<"actual fixed ET_EXEC entry="<<result.image.entry<<'\n';}
    std::cout<<"ELF loader tests passed\n";
}
