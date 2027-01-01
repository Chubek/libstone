#include <archbfo/archbfo.hpp>
#include <archbfo/qbfd_compat.hpp>
#include <random>
#include <iostream>
using namespace archbfo;
static unsigned checks=0;
void check(bool value){++checks;require(value,"test failed at check "+std::to_string(checks));}
template<class F> void reject(F f){bool failed=false;try{f();}catch(const Error&){failed=true;}check(failed);}
void compare(const Object& a,const Object& b){
    check(a.metadata==b.metadata&&a.entities.size()==b.entities.size());
    for(std::size_t i=0;i<a.entities.size();++i){auto& x=a.entities[i];auto& y=b.entities[i];check(x.integers==y.integers&&x.strings==y.strings&&x.role==y.role);}
}
int main(int argc,char** argv){
    require(argc==3,"fixture dir and object required");auto registry=load_catalog("formats");
    check(registry.formats().size()>=28);
    std::mt19937 rng(777);
    check(align(UINT64_MAX-7,8)==UINT64_MAX-7);
    reject([]{(void)align(UINT64_MAX,8);});
    {
        Bytes decimal_bytes(100,'0');decimal_bytes[1]=0;
        std::map<std::string,U,std::less<>> env;U gas=100;
        Eval eval{decimal_bytes,Endian::little,env,gas};
        check(eval({"decimalz",0,{constant(0),constant(100)}})==0);
        decimal_bytes[1]='0';
        reject([&]{(void)eval({"decimalz",0,{constant(0),constant(100)}});});
    }
    unsigned tested_fixtures=0;
    for(auto& name:registry.formats()){
        auto d=registry.get(name);auto binary=encode_bfoir(*d);auto compiled=decode_bfoir(binary);check(encode_bfoir(compiled)==binary);
        auto fixture=std::filesystem::path(argv[1])/name;
        if(!std::filesystem::exists(fixture))continue;
        ++tested_fixtures;
        auto input=load_file(fixture);
        auto a=registry.open(input,name);auto b=decode(compiled,input,Limits{},false);
        compare(a,b);check(emit_exact(a)==input);
        if(name!="raw")check(registry.open(input).format->name==name);
        if(name=="ihex"||name=="srec")check(a.decoded_contents(a.entities.front())==Bytes({'A','B','C','D'}));
        if(name.starts_with("elf")||name.starts_with("coff")||name.starts_with("pe")||name.starts_with("xcoff")||name.starts_with("ecoff")||name=="uefi_te")check(a.contents(a.section(".text")).size()==4);
        for(unsigned j=0;j<20;++j){auto truncated=binary;truncated.resize(rng()%binary.size());reject([&]{(void)decode_bfoir(truncated);});}
        for(unsigned j=0;j<60;++j){auto mutant=input;if(mutant.empty())continue;mutant[rng()%mutant.size()]^=uint8_t(1u<<(rng()%8));
            try{auto c=decode(*d,mutant);check(emit_exact(c)==mutant);}catch(const Error&){}
        }
    }
    check(tested_fixtures>=28);
    for(unsigned n=0;n<8192;++n){
        Bytes v(n%513,255);if(!v.empty()&&n%3)v[rng()%v.size()]=0;
        check(nul_index(v,true)==nul_index(v,false));
    }
    auto d=registry.get("elf64le");auto o=registry.open(load_file(argv[2]));
    check(o.format->name=="elf64le");check(o.section(".text").get("size")>0);
    check(!o.select(Role::symbol).empty()&&!o.select(Role::relocation).empty());
    auto data=o.contents(o.section(".text"));auto edited=Bytes(data.begin(),data.end());edited[0]^=1;Editor editor(o);editor.replace(o.section(".text"),edited);auto changed=editor.finish();check(changed.contents(changed.section(".text"))[0]==edited[0]);check(o.contents(o.section(".text"))[0]!=edited[0]);
    reject([&]{editor.replace(o.section(".text"),{});});
    check(relocation_value(relocation(*d,62,2),100,-4,102)==0xfffffffa);
    for(I i=-200;i<=200;++i)for(I j=-32;j<=32;++j){
        auto x=relocation_value(relocation(*d,62,2),1000,i,U(1000+j));check(signed_value(x,32)==i-j);
    }
    reject([&]{(void)relocation_value(relocation(*d,62,2),UINT64_MAX,0,0);});
    reject([&]{(void)relocation_value(relocation(*d,62,1),0,-1,0);});
    auto patched=apply_relocation(*d,Bytes(8),0,62,1,0x123456,2,0);check(read(patched,0,8,Endian::little)==0x123458);
    check(encode_bfoir(*d).at(5)==2);
    check(decode_bfoir(encode_bfoir(*d)).relocations.size()==d->relocations.size());
    auto legacy=compile("format v1 { endian little; address_width 64; fallback; reloc abs machine 62 id 1 encoding unsigned u64 expression S + A; }");
    check(encode_bfoir(legacy).at(5)==1&&decode_bfoir(encode_bfoir(legacy)).relocations[0].field==RelocField::plain);
    auto a64=Bytes{0,0,0,0x94};
    check(apply_relocation(*d,a64,0,183,283,0x100c,0,0x1000)==Bytes({3,0,0,0x94}));
    check(apply_relocation(*d,a64,0,183,283,0x0ffc,0,0x1000)==Bytes({255,255,255,0x97}));
    reject([&]{(void)apply_relocation(*d,a64,0,183,283,0x1001,0,0x1000);});
    reject([&]{(void)apply_relocation(*d,Bytes(4),0,183,283,0x1004,0,0x1000);});
    auto high=relocation(*d,243,23),low=relocation(*d,243,24);
    check(relocation_value(high,0x2800,0,0x1000)==0x2000);
    check(paired_relocation_value(low,high,0x2800,0,0x1000)==0x80000000);
    reject([&]{(void)relocation_value(low,0x2800,0,0x1000);});
    auto coff=registry.get("coff64");check(relocation_value(relocation(*coff,0x8664,4),0x1008,2,0x1000)==6);
    reject([&]{(void)compile("format malformed { address_width 64; fallback; reloc bad machine 183 id 1 encoding signed u64 expression S+A-P field a64_branch26; }");});
    std::map<std::string,Bytes,std::less<>> blobs{{"text",Bytes{1,2,3,4}},{"names",Bytes{0,'.','t','e','x','t',0,'.','s','h','s','t','r','t','a','b',0}}};
    for(auto& name:registry.formats())if(name.starts_with("elf")){
        auto generated=build(registry.get(name),"relocatable_text",blobs,{{"machine",62}});
        check(generated.contents(generated.section(".text")).size()==4);
    }
    auto derived=derive("format inherited extends elf64le { clear probe; probe {u8(0)==127;} }",[&](auto n){return *registry.get(n);});
    check(derived.records.size()==d->records.size()&&derived.name=="inherited");
    reject([&]{(void)compile("format x { address_width 64; probe { 1; } record X 1 { a:u64@0; } }");});
    reject([&]{(void)compile("format x { address_width 64; probe { nofunc(0); } }");});
    auto small=Limits{};small.rows=1;reject([&]{(void)decode(*d,*o.native,small);});
    auto compatibility=compat::File::open(registry,argv[2]);check(compatibility.section_bytes(".text").size()==data.size());
    reject([&]{(void)convert(o,*registry.get("elf32le"));});
    reject([&]{(void)registry.open(Bytes{0,1,2,3});});
    std::cout<<checks<<" checks passed\n";
}
