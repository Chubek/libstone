#include <archlld/embedding.hpp>
#include <archbfo/core.hpp>
#include <iostream>
using namespace archlld::embed;
struct Provider final:MemoryProvider{
    bool started=false,committed=false,aborted=false;size_t written=0;
    void begin(const archlld_image_info& i)override{if(!i.prepared)throw Error("not prepared");started=true;}
    void reserve(uint64_t,uint64_t)override{if(!started)throw Error("not started");}
    void write(uint64_t,std::span<const uint8_t> bytes)override{written+=bytes.size();}
    void zero(uint64_t,uint64_t)override{}
    void protect(uint64_t,uint64_t,uint32_t)override{throw Error("injected provider failure");}
    void commit()override{committed=true;}
    void abort()noexcept override{aborted=true;}
};
int main(int argc,char** argv){
    if(argc!=2)return 1;
    Engine engine(argv[1]);archbfo::Bytes b(0x1010);
    auto put=[&](uint64_t o,unsigned n,uint64_t v){archbfo::put(b,o,n,v,archbfo::Endian::little);};
    b[0]=0x7f;b[1]='E';b[2]='L';b[3]='F';b[4]=2;b[5]=1;b[6]=1;
    put(16,2,2);put(18,2,62);put(20,4,1);put(24,8,0x2000);put(32,8,64);put(52,2,64);put(54,2,56);put(56,2,1);put(58,2,64);put(64,4,1);put(68,4,5);put(72,8,0x1000);put(80,8,0x2000);put(88,8,0x2000);put(96,8,16);put(104,8,0x1000);put(112,8,0x1000);b[0x1000]=0xc3;
    auto image=engine.prepare({"test",b.data(),b.size()});
    auto ns=engine.address_space();auto plan=ns.plan(image);ns.commit(plan);
    {auto lease=ns.lease("test");auto result=lease.read(0x2000,1);if(result.bytes().size()!=1||result.bytes()[0]!=0xc3)return 2;}
    image.verify();
    b[0x1000]=0x90;auto replacement=engine.prepare({"replacement",b.data(),b.size()});
    auto change=ns.replacement(replacement,"test");
    {auto hold=ns.lease("test");bool rejected=false;try{ns.commit(change);}catch(const Error&){rejected=true;}if(!rejected)return 4;}
    ns.commit(change);
    {auto updated=ns.lease("test");if(updated.read(0x2000,1).bytes()[0]!=0x90)return 5;}
    ns.unload("test");
    Provider provider;bool refused=false;try{image.materialize(provider);}catch(const Error& e){refused=std::string_view(e.what())=="injected provider failure";}
    if(!refused||!provider.aborted||provider.committed||provider.written!=16)return 3;
    std::cout<<"RAII embedding, owning results and provider exception rollback passed\n";
}
