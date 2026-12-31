#include <archlld/macho_loader.hpp>
#include <archbfo/archbfo.hpp>
#include <iostream>

using namespace archlld::loader;
using archbfo::require;
using archbfo::U;
using archbfo::Endian;
namespace {
constexpr U preferred=0x100000000ULL;
struct Fixture {
    Bytes bytes;
    U rebase=0x2100,bind=0x2140,lazy=0x2180,exports=0x21c0,dyld=0,extra=0;
    Fixture():bytes(0x2300) {
        auto w=[&](U o,unsigned n,U v){archbfo::put(bytes,o,n,v,Endian::little);};
        auto text=[&](U o,std::string_view s){std::copy(s.begin(),s.end(),bytes.begin()+o);};
        auto stream=[&](U o,std::initializer_list<unsigned> s){for(auto x:s)bytes[o++]=static_cast<std::uint8_t>(x);};
        w(0,4,0xfeedfacf);w(4,4,0x1000007);w(8,4,3);w(12,4,6);
        U p=32;unsigned count=0;
        auto segment=[&](const char* name,U vm,U mem,U off,U size,unsigned max,unsigned init){
            w(p,4,0x19);w(p+4,4,72);text(p+8,name);w(p+24,8,vm);w(p+32,8,mem);
            w(p+40,8,off);w(p+48,8,size);w(p+56,4,max);w(p+60,4,init);p+=72;++count;
        };
        segment("__PAGEZERO",0,preferred,0,0,0,0);
        segment("__TEXT",preferred,0x1000,0,0x1000,5,5);
        segment("__DATA",preferred+0x1000,0x1000,0x1000,0x1000,3,3);
        segment("__LINKEDIT",preferred+0x2000,0x1000,0x2000,0x300,1,1);
        w(p,4,0xc);w(p+4,4,48);w(p+8,4,24);text(p+24,"libexample.dylib");p+=48;++count;
        dyld=p;w(p,4,0x80000022);w(p+4,4,48);w(p+8,4,rebase);w(p+12,4,7);
        w(p+16,4,bind);w(p+20,4,14);w(p+32,4,lazy);w(p+36,4,21);
        w(p+40,4,exports);w(p+44,4,13);p+=48;++count;
        extra=p;w(16,4,count);w(20,4,p-32);
        // rebase data pointers at offsets 0,8. The second is then eagerly lazy-bound.
        w(0x1000,8,preferred+0x300);w(0x1008,8,preferred+0x310);
        stream(rebase,{0x11,0x22,0x00,0x52,0x00,0,0});
        // normal: dylib ordinal 1, _foo, addend -2, segment 2 offset 16.
        stream(bind,{0x11,0x40,'_','f','o','o',0,0x60,0x7e,0x72,0x10,0x90,0,0});
        // lazy: same slot as rebased helper; then missing weak import into offset 24.
        stream(lazy,{0x11,0x40,'_','f','o','o',0,0x72,0x08,0x90,0,
                     0x11,0x41,'_','w',0,0x72,0x18,0x90,0,0});
        // Root with one edge "_x" -> offset 6, terminal regular RVA 0x300.
        stream(exports,{0,1,'_','x',0,6,3,0,0x80,0x06,0,0,0});
    }
    void modern(unsigned format,unsigned imports_format){
        // Reuse the dylib command and the export-only LC_DYLD_INFO, with
        // LC_DYLD_CHAINED_FIXUPS in the previously unused command space.
        for(unsigned o=8;o<40;o+=4)w(dyld+o,4,0);
        auto count=archbfo::read(bytes,16,4,Endian::little),len=archbfo::read(bytes,20,4,Endian::little);
        w(extra,4,0x80000034);w(extra+4,4,16);w(extra+8,4,0x2100);w(extra+12,4,0xa0);
        w(16,4,count+1);w(20,4,len+16);
        std::fill(bytes.begin()+0x2100,bytes.begin()+0x21a0,0);
        U p=0x2100;
        w(p+4,4,28);w(p+8,4,72);w(p+12,4,112);w(p+16,4,2);w(p+20,4,imports_format);
        w(p+28,4,4);w(p+40,4,20); // segment 2's metadata at payload offset 48
        w(p+48,4,24);w(p+52,2,4096);w(p+54,2,format);w(p+56,8,0x1000);
        w(p+68,2,1);w(p+70,2,4); // 4-byte aligned pointer
        unsigned width=imports_format==1?4:imports_format==2?8:16;
        if(imports_format==3){
            w(p+72,8,1);w(p+80,8,U(-6));w(p+88,8,(5ULL<<32)|0x10001);
        }else{
            w(p+72,4,1);w(p+72+width,4,(5ULL<<9)|0x101);
            if(imports_format==2)w(p+76,4,0xfffffffau);
        }
        const char names[]="_foo\0_w";std::copy(std::begin(names),std::end(names),bytes.begin()+p+112);
        w(0x1004,8,(format==2?preferred+0x300:0x300)|(2ULL<<51));
        w(0x100c,8,(1ULL<<63)|(2ULL<<51)|(4ULL<<24));
        w(0x1014,8,(1ULL<<63)|1);
    }
    void w(U o,unsigned width,U value){archbfo::put(bytes,o,width,value,Endian::little);}
};
struct Resolver:GuestResolver {
    bool found=true;
    std::optional<Address> resolve(std::string_view module,std::string_view symbol)const override {
        require(module=="libexample.dylib","unexpected resolver module");
        if(found&&symbol=="_foo")return 0x75000000ULL;
        return {};
    }
};
}
int main(int argc,char** argv){
    try{
        require(argc==2,"pass ArchBFO formats");
        auto registry=archbfo::load_catalog(argv[1]);
        auto read_object=[&](Fixture f){return registry.open(std::move(f.bytes),"macho64le");};
        Fixture f;auto obj=read_object(f);Resolver resolver;
        auto syms=macho_exports(obj);require(syms.size()==1&&syms[0].name=="_x"&&syms[0].address==preferred+0x300&&syms[0].rva==0x300,"export trie");
        Fixture reexport;
        reexport.w(reexport.dyld+44,4,15);
        const unsigned rterminal[]={7,8,1,'_','f','o','o',0,0};
        for(size_t i=0;i<sizeof(rterminal)/sizeof(*rterminal);++i)reexport.bytes[reexport.exports+6+i]=rterminal[i];
        auto forward=macho_exports(read_object(reexport));
        require(forward.size()==1&&forward[0].reexport_module=="libexample.dylib"&&forward[0].reexport_name=="_foo","reexport metadata");
        Fixture absolute;absolute.bytes[absolute.exports+7]=2;
        auto abs=macho_exports(read_object(absolute));
        require(abs.size()==1&&abs[0].absolute&&abs[0].address==0x300,"absolute export metadata");
        auto base=preferred+0x9000;auto prepared=prepare_macho(obj,base,resolver);
        require(prepared.fixed_base&&!prepared.position_independent&&prepared.preferred_base==base,"fixed guest image");
        AddressSpace space;auto plan=space.plan("fixture",prepared);space.commit(plan);auto lease=space.lease("fixture");
        auto pointer=[&](U off){return archbfo::read(AddressSpace::read(lease,base+0x1000+off,8),0,8,Endian::little);};
        require(pointer(0)==base+0x300,"rebase pointer");
        require(pointer(8)==0x75000000ULL&&pointer(16)==0x74fffffeULL&&pointer(24)==0,"normal/lazy/weak bind");
        require(prepared.bindings.size()==3&&prepared.bindings[0].slot==base+0x1010,"binding report");
        auto verify_fixup_words=[](const Image& image,unsigned count){
            require(image.fixups.size()==count,"fixup evidence count");
            for(const auto& f:image.fixups){
                require(f.bits==64&&!f.pc_relative&&!f.is_signed&&!f.kind.empty(),"fixup evidence profile");
                bool found=false;for(const auto& r:image.regions)if(f.address>=r.address&&f.address-r.address<=r.contents.size()&&r.contents.size()-(f.address-r.address)>=8){
                    require(archbfo::read(r.contents,f.address-r.address,8,Endian::little)==f.encoded,"fixup evidence final bytes");
                    found=true;
                }
                require(found&&f.symbol+static_cast<U>(f.addend)==f.encoded,"fixup evidence arithmetic");
            }
        };
        verify_fixup_words(prepared,4);
        auto down=prepare_macho(obj,preferred-0x2000,resolver);
        require(archbfo::read(down.regions[1].contents,0,8,Endian::little)==preferred-0x2000+0x300,"negative slide");
        auto bad=[&](Fixture input,Address b=preferred+0x9000,bool resolve=true){
            bool rejected=false;try{Resolver r;r.found=resolve;(void)prepare_macho(read_object(input),b,r);}catch(const std::exception&){rejected=true;}
            require(rejected,"expected Mach-O rejection");
        };
        bad(f,base,false);
        Fixture range;range.bytes[range.rebase+1]=0x21;bad(range); // text fixup
        Fixture threaded;threaded.bytes[threaded.bind]=0xd0;bad(threaded);
        Fixture chained;chained.w(chained.extra,4,0x80000034);chained.w(chained.extra+4,4,16);
        auto count=archbfo::read(chained.bytes,16,4,Endian::little);auto len=archbfo::read(chained.bytes,20,4,Endian::little);
        chained.w(16,4,count+1);chained.w(20,4,len+16);bad(chained);
        for(unsigned format:{2u,6u})for(unsigned imfmt:{1u,2u,3u}){
            Fixture modern;modern.modern(format,imfmt);
            auto img=prepare_macho(read_object(modern),base,resolver);
            auto& data=img.regions[1].contents;
            require(archbfo::read(data,4,8,Endian::little)==base+0x300,"chained rebase");
            require(archbfo::read(data,12,8,Endian::little)==(imfmt==1?0x75000004ULL:0x74fffffeULL),"chained bind addends");
            require(!archbfo::read(data,20,8,Endian::little)&&img.bindings.size()==2,"chained weak import");
            verify_fixup_words(img,3);
            bad(modern,base,false);
        }
        Fixture chain_invalid;chain_invalid.modern(6,3);chain_invalid.w(0x2136,2,9);bad(chain_invalid); // ARM64e
        chain_invalid.modern(6,3);chain_invalid.w(0x1004,8,0x300|(1ULL<<51));bad(chain_invalid); // overlapping pointer
        chain_invalid.modern(6,3);chain_invalid.w(0x1004,8,0x300|(1023ULL<<51));bad(chain_invalid); // crossing page
        chain_invalid.modern(6,3);chain_invalid.w(0x100c,8,1ULL<<63|55);bad(chain_invalid); // bad ordinal
        chain_invalid.modern(6,3);chain_invalid.w(0x2138,8,0x2000);bad(chain_invalid); // bad segment offset
        chain_invalid.modern(6,3);chain_invalid.w(0x2118,4,1);bad(chain_invalid); // compressed symbols
        chain_invalid.modern(6,3);chain_invalid.w(0x2146,2,0x8001);bad(chain_invalid); // multi-start
        chain_invalid.modern(6,3);chain_invalid.w(0x1004,8,0x300|(1ULL<<36));bad(chain_invalid); // tagged target
        Fixture cycle;cycle.bytes[cycle.exports+5]=0;bad(cycle);
        Fixture duplicate;duplicate.bytes[duplicate.bind+10]=0;bad(duplicate); // non-lazy overlap with rebase
        Fixture truncated;truncated.bytes[truncated.rebase+4]=0x60;truncated.bytes[truncated.rebase+5]=0x80;truncated.bytes[truncated.rebase+6]=0x80;bad(truncated);
        Fixture invalid_ord;invalid_ord.bytes[invalid_ord.bind]=0x12;bad(invalid_ord);
        Fixture exec;exec.w(12,4,2);exec.w(exec.extra,4,0x80000028);exec.w(exec.extra+4,4,24);
        exec.w(exec.extra+8,8,0x300);exec.w(16,4,archbfo::read(exec.bytes,16,4,Endian::little)+1);
        exec.w(20,4,archbfo::read(exec.bytes,20,4,Endian::little)+24);
        require(prepare_macho(read_object(exec),base,resolver).entry==base+0x300,"LC_MAIN guest entry");
        exec.w(exec.extra+8,8,0x1200);bad(exec);
        std::cout<<"Mach-O classic and chained dyld guest loader checks passed\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
