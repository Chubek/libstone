#include <edir/adapters.hpp>
#include <edir/codec.hpp>
#include <ArchML.hpp>
#include <simple_isa.hpp>
#include <DSymspec.h>
#ifdef EDIR_TEST_REAL_DSYMSPEC
#include "riscv64.i"
#endif
#include <cassert>
#include <bit>
#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <algorithm>
#include <filesystem>
#include <set>

using namespace edir;
namespace a=edir::adapters;
namespace si=qarch::simple_isa;
namespace ar=sandstone::archml;
namespace fs=std::filesystem;
static std::uint64_t sample(const Profile& p,const Operand& o){
    auto valid=[&](std::uint64_t v){std::uint64_t raw{};return pack_operand(p,o,v,raw);};
    if(o.constant&&valid(*o.constant))return *o.constant;
    for(auto n:o.allowed)if(valid(n))return n;
    for(auto n:{std::uint64_t{0},o.scale,0-o.scale,std::uint64_t{1}})if(valid(n))return n;
    for(unsigned n=2;n<300;n++)if(n<=UINT64_MAX/o.scale&&valid(n*o.scale))return n*o.scale;
    throw std::invalid_argument("could not choose sample for "+o.name);
}
static Context all_context(const Profile& p){
    Context c;c.use_defaults=false;
    if(!p.modes.empty())c.mode=p.modes.front();
    for(const auto& f:p.features)c.features.push_back(f.name);
    return c;
}
static std::vector<std::uint64_t> sample_values(const Profile& p,const Form& f){
    std::vector<std::uint64_t> values;for(const auto& o:f.operands)values.push_back(sample(p,o));return values;
}
static bool compare(const Codec& codec,const Form& f,const EncodeResult& encoded){
    if(!encoded){
        // The core can reject a shorter/alias/shadowed form when the bytes
        // cannot decode uniquely. The import must never claim a false match.
        if(encoded.status!=Status::ambiguous&&encoded.status!=Status::reserved&&encoded.status!=Status::unsupported&&encoded.status!=Status::need_more){
            std::cerr<<f.id<<": encode status "<<status_name(encoded.status)<<" "<<encoded.message<<"\n";
            return false;
        }
        return true;
    }
    auto d=codec.decode(encoded.bytes);
    return d&&d.form_id==(f.alias_of.empty()?f.id:f.alias_of)&&d.original==encoded.bytes&&
        codec.encode_exact(d)&&codec.encode_exact(d).bytes==encoded.bytes;
}
static std::string source_id(const a::ImportResult& result,const Form& f){
    for(const auto& v:result.variants)if(v.form_id==f.id)return v.source_id;
    return f.id;
}
static std::string reg_name(const Profile& p,const Operand& o,std::uint64_t value){
    auto r=std::find_if(p.registers.begin(),p.registers.end(),[&](const Register& r){
        return r.bank==o.register_bank&&r.encoding==value;
    });
    assert(r!=p.registers.end());return r->name;
}
static si::Operands native_args(const Profile& p,const Form& f,const std::vector<std::uint64_t>& vals,
                                const si::Operation& source){
    si::Operands args;
    for(const auto& [name,kind]:source.operands){
        if(kind=="mem"){
            std::string addr="[";
            bool index=false,base=false;
            std::uint64_t scale=0;
            std::string idx_name;
            std::int64_t disp=0;
            for(std::size_t i=0;i<f.operands.size();++i){
                const auto& o=f.operands[i];
                if(o.name==name+".base"){addr+=reg_name(p,o,vals[i]);base=true;}
                if(o.name==name+".index"){idx_name=reg_name(p,o,vals[i]);index=true;}
                if(o.name==name+".scale_log2")scale=vals[i];
                if(o.name==name+".disp")disp=std::bit_cast<std::int64_t>(vals[i]);
            }
            if(index){
                if(base)addr+="+";
                addr+=idx_name;
                addr+="*"+std::to_string(1u<<scale);
            }
            if(!base&&!index)addr+="rip";
            if(disp>=0)addr+="+";
            addr+=std::to_string(disp)+"]";
            args.emplace(name,addr);
        }else{
            auto it=std::find_if(f.operands.begin(),f.operands.end(),[&](const auto& o){return o.name==name;});
            assert(it!=f.operands.end());
            auto n=vals[static_cast<std::size_t>(it-f.operands.begin())];
            if(it->kind==OperandKind::reg)args.emplace(name,reg_name(p,*it,n));
            else if(it->is_signed)args.emplace(name,std::bit_cast<std::int64_t>(n));
            else args.emplace(name,n);
        }
    }
    return args;
}
static void check_x86_boundary(const a::ImportResult& result,const si::ISA& native){
    Codec codec(result.profile);
    auto check=[&](std::string form,std::vector<std::uint64_t> vals,Bytes golden){
        const auto* f=find_form(result.profile,form);assert(f&&f->availability==Availability::codec);
        const auto bytes=codec.encode(form,vals);
        assert(bytes&&bytes.bytes==golden);
        auto d=codec.decode(golden);assert(d&&d.operands==vals&&d.form_id==form);
        assert(native.encode(source_id(result,*f),native_args(result.profile,*f,vals,native.operation(source_id(result,*f))))==golden);
    };
    check("push.norex",{7},{0x57});
    check("push.rex0",{15},{0x41,0x57});
    check("mov_load.base.d0",{15,9,0},{0x4d,0x8b,0x39});
    check("mov_load.base.d8.bp",{0,13,0},{0x49,0x8b,0x45,0x00});
    check("mov_load.sib.d0",{0,12,0},{0x49,0x8b,0x04,0x24});
    check("mov_load.indexed.d8",{8,0,9,3,std::uint64_t{0}-128},{0x4e,0x8b,0x44,0xc8,0x80});
    check("mov_load.indexed.d0",{0,0,12,0,0},{0x4a,0x8b,0x04,0x20});
    check("mov_load.index.d32",{0,9,2,128},{0x4a,0x8b,0x04,0x8d,0x80,0,0,0});
    check("mov_load.rip.d32",{0,std::uint64_t{0}-4},{0x48,0x8b,0x05,0xfc,0xff,0xff,0xff});
    check("movss_mem.base.d32.rex1",{0,8,128},{0xf3,0x41,0x0f,0x10,0x80,0x80,0,0,0});
    assert(!codec.encode("mov_load.base.d0",std::array<std::uint64_t,3>{0,4,0}));
    assert(!codec.encode("mov_load.base.d32",std::array<std::uint64_t,3>{0,0,127}));
    assert(!codec.encode("mov_load.base.d8",std::array<std::uint64_t,3>{0,0,0}));
    // Unnecessary REX, nonminimal displacement, and invalid index contracts
    // are not canonical SimpleISA encoder outputs.
    assert(!codec.decode(Bytes{0x40,0x50}));
    assert(!codec.decode(Bytes{0x48,0x8b,0x40,0}));
    assert(!codec.encode("mov_load.indexed.d0",std::array<std::uint64_t,5>{0,0,4,1,0}));
    check("mov_load.indexed.d0",{0,0,12,1,0},{0x4a,0x8b,0x04,0x60});
    check("mov_load.indexed.d0",{0,0,12,2,0},{0x4a,0x8b,0x04,0xa0});
    check("mov_load.indexed.d0",{0,0,12,3,0},{0x4a,0x8b,0x04,0xe0});
    check("mov_load.indexed.d0",{0,1,0,1,0},{0x48,0x8b,0x04,0x41});
    for(auto invalid:{"[rax+rsp]","[rax+rsp*2]","[rip+rax]","[rip+rip]","[rax-rbx]"}){
        try {
            (void)native.encode("mov_load",{{"rd","rax"},{"mem",invalid}});
            assert(false && "invalid memory source accepted");
        }catch(const si::ISAError&){}
    }
}
static void check_custom_sources(){
    const auto suffix=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir=fs::current_path()/("edir-adapter-test-"+std::to_string(suffix));
    assert(fs::create_directory(dir));
    struct FixtureDirectory {
        fs::path dir;
        ~FixtureDirectory(){std::error_code ec;fs::remove_all(dir,ec);}
        fs::path write(const char* name,const std::string& text){
            auto path=dir/name;
            std::ofstream out(path);
            out<<text;
            out.close();
            assert(out);
            return path;
        }
    } fixture{dir};
    auto arch_path=fixture.write("exclusions.am",R"(
(archml 1 test
 (target test (bits 8) (endian little))
 (pcode-op nop (arity 0 0))
 (instruction example
  (assembly "example {arg}")
  (operands (arg (kind immediate) (bits 2) (signed false)
                 (scale 2) (access read) (exclude 2 2 3 8)))
  (pcode (nop))
  (encoding (base "a0") (field arg 0 2 0))))
)");
    auto arch=a::import_archml(arch_path);
    auto native=ar::Document::load(arch_path.string());
    Codec arch_codec(arch.profile);
    assert(arch.codec_count()==1);
    assert(arch.profile.forms[0].operands[0].excluded==std::vector<std::uint64_t>{2});
    const std::array<std::uint64_t,1> admitted{4};
    const auto encoded=arch_codec.encode("example",admitted);
    assert(encoded&&encoded.bytes==native.encode("example",admitted));
    assert(arch_codec.decode(Bytes{0xa1}).status==Status::reserved);

    std::string sequence="byte(1)", operands, syntax="long_stream";
    for(unsigned i=0;i<26;++i){
        const auto name="arg"+std::to_string(i);
        sequence+=",uleb("+name+")";
        if(i)operands+=", ";
        operands+=name+": imm";
        syntax+=" {"+name+"}";
    }
    auto isa_path=fixture.write("edge.isa",R"(
arch amd64 { word_size = 64; addr_size = 64; endian = little; align = 1; }
encoding SHORT { width = stream; sequence = byte(2); }
op short_stream { class = test; encoding = SHORT; operands = ; syntax = "short_stream"; }
encoding OPREG { width = variable; opcode = 0xb8; rex_w = 1; opreg = arg; }
op numeric_opreg { class = test; encoding = OPREG; operands = arg: imm; syntax = "numeric_opreg {arg}"; }
encoding LONG { width = stream; sequence = )"+sequence+R"(; }
op long_stream { class = test; encoding = LONG; operands = )"+operands+
        "; syntax = \""+syntax+"\"; }\n");
    auto imported=a::import_simple_isa(isa_path);
    assert(imported.codec_count()==1&&imported.external_count()==2&&imported.profile.max_bytes==1);
    assert(find_form(imported.profile,"long_stream")->operands.size()==26);
    assert(find_form(imported.profile,"numeric_opreg")->availability==Availability::external);
    Codec isa_codec(imported.profile);
    const auto short_encoding=isa_codec.encode("short_stream",{});
    assert(short_encoding&&short_encoding.bytes==Bytes{2});

    const auto invalid_field=fixture.write("invalid-field.isa",
        "arch test { word_size = 16; addr_size = 16; endian = little; align = 1; }\n"
        "encoding bad { width = 16; base = 0; arg = "
        +std::to_string(std::numeric_limits<unsigned>::max())+":2; }\n");
    try {
        (void)a::import_simple_isa(invalid_field);
        assert(false && "out-of-range field offset was accepted");
    } catch (const si::ISAError& error) {
        assert(std::string_view(error.what())=="bad: field exceeds width");
    }

    // Disjoint fixed patterns need no expensive overlap analysis, even
    // when the number of possible pairs exceeds its budget.
    constexpr unsigned form_count=1415;
    std::string disjoint="arch large { word_size = 16; addr_size = 16; endian = little; align = 1; }\n";
    for(unsigned i=0;i<form_count;++i){
        const auto id="item"+std::to_string(i);
        disjoint+="encoding "+id+" { width = 16; base = "+std::to_string(i)+"; }\n";
        disjoint+="op "+id+" { class = test; encoding = "+id+"; operands = ; syntax = \""+id+"\"; }\n";
    }
    const auto large=a::import_simple_isa(fixture.write("disjoint.isa",disjoint));
    assert(large.codec_count()==form_count&&large.notes.empty());
}
int main(int argc,char** argv){
    if(argc!=3)return 2;
    check_custom_sources();
    std::size_t arch_profiles=0,arch_codec=0,arch_external=0,arch_meta=0,arch_reference=0;
    std::size_t strict_codec=0, strict_external=0;
    int failures=0;
    for(const auto& ent:fs::directory_iterator(argv[1])){
        if(ent.path().extension()!=".am"||ent.path().stem()=="banks")continue;
        try{
            const auto native=ar::Document::load(ent.path().string());
            auto strict=a::import_archml(ent.path());
            auto compatibility=a::import_archml(ent.path(),{a::OverlapPolicy::preserve_source_order});
            assert(strict.profile.forms.size()==native.instructions().size()+strict.variants.size());
            assert(compatibility.profile.forms.size()==native.instructions().size());
            assert(validate(strict.profile).ok()&&validate(compatibility.profile).ok());
            strict_codec+=strict.codec_count();strict_external+=strict.external_count();
            arch_codec+=compatibility.codec_count();arch_external+=compatibility.external_count();arch_meta+=compatibility.metadata_count();
            const auto ctx=all_context(compatibility.profile);
            Codec codec(compatibility.profile,ctx);
            for(const auto& f:codec.profile().forms){
                if(f.availability!=Availability::codec||!active(f,codec.context()))continue;
                auto vals=sample_values(codec.profile(),f);
                auto encoded=codec.encode(f.id,vals);
                if(!compare(codec,f,encoded)){std::cerr<<"inconsistent ArchML "<<codec.profile().name<<" "<<f.id<<"\n";++failures;continue;}
                if(encoded){
                    if(native.encode(f.id,vals)!=encoded.bytes){std::cerr<<"ArchML bytes differ: "<<f.id<<"\n";++failures;}
                    ++arch_reference;
                }
            }
            Codec strict_codec_instance(strict.profile,all_context(strict.profile));
            for(const auto& f:strict.profile.forms){
                if(f.availability!=Availability::codec||!active(f,strict_codec_instance.context()))continue;
                auto vals=sample_values(strict.profile,f);
                auto encoded=strict_codec_instance.encode(f.id,vals);
                if(!encoded||!compare(strict_codec_instance,f,encoded)||
                    native.encode(source_id(strict,f),vals)!=encoded.bytes){
                    std::cerr<<"strict ArchML mismatch "<<strict.profile.name<<" "<<f.id<<"\n";++failures;
                }
            }
            ++arch_profiles;
        }catch(const std::exception& e){std::cerr<<"ArchML "<<ent.path().filename()<<": "<<e.what()<<"\n";++failures;}
    }
    std::cout<<"ArchML profiles="<<arch_profiles<<" strict_codec="<<strict_codec<<" strict_external="<<strict_external
             <<" compatibility_codec="<<arch_codec<<" compatibility_external="<<arch_external<<" metadata="<<arch_meta
             <<" reference_encodings="<<arch_reference<<"\n";
    std::size_t isa_profiles=0,isa_codec=0,isa_external=0,isa_meta=0,isa_reference=0,isa_sources=0,isa_codec_sources=0;
    for(const auto& [unused,path]:si::available(argv[2])){
        try{
            const auto native=si::load_file(path);
            auto result=a::import_simple_isa(path);
            std::set<std::string> represented;
            for(const auto& f:result.profile.forms)represented.insert(source_id(result,f));
            assert(represented.size()==native.operations.size());
            isa_sources+=represented.size();
            represented.clear();
            for(const auto& f:result.profile.forms)if(f.availability==Availability::codec)
                represented.insert(source_id(result,f));
            isa_codec_sources+=represented.size();
            assert(validate(result.profile).ok());
            isa_codec+=result.codec_count();isa_external+=result.external_count();isa_meta+=result.metadata_count();
            Codec codec(result.profile);
            for(const auto& f:codec.profile().forms){
                if(f.availability!=Availability::codec)continue;
                auto vals=sample_values(codec.profile(),f);
                const auto sid=source_id(result,f);
                auto args=native_args(codec.profile(),f,vals,native.operation(sid));
                auto encoded=codec.encode(f.id,vals);
                if(!compare(codec,f,encoded)||(encoded&&codec.decode(encoded.bytes).operands!=vals)){std::cerr<<"inconsistent SimpleISA "<<codec.profile().name<<" "<<f.id<<"\n";++failures;continue;}
                if(encoded){
                    if(native.encode(sid,args)!=encoded.bytes){std::cerr<<"SimpleISA bytes differ: "<<f.id<<"\n";++failures;}
                    ++isa_reference;
                }
            }
            if(native.name=="amd64")check_x86_boundary(result,native);
            ++isa_profiles;
        }catch(const std::exception& e){std::cerr<<"SimpleISA "<<path.filename()<<": "<<e.what()<<"\n";++failures;}
    }
    std::cout<<"SimpleISA profiles="<<isa_profiles<<" codec="<<isa_codec<<" external="<<isa_external
             <<" metadata="<<isa_meta<<" reference_encodings="<<isa_reference
             <<" source_forms="<<isa_sources<<" codec_sources="<<isa_codec_sources<<"\n";
    // Independent golden signed LEB128 from the real SimpleISA Wasm profile.
    auto wasm=a::import_simple_isa(fs::path(argv[2])/"wasm.isa");
    Codec w(wasm.profile);
    auto bytes=w.encode("i32_const",std::array<std::uint64_t,1>{std::uint64_t{0}-2});
    assert(bytes&&bytes.bytes==Bytes({0x41,0x7e}));
    auto d=w.decode(bytes.bytes);
    assert(d&&d.operands==std::vector<std::uint64_t>{std::uint64_t{0}-2});
    const Bytes padded{0x41,0xfe,0x7f};
    const auto pd=w.decode(padded);
    assert(pd&&pd.operands==d.operands&&w.encode_exact(pd).bytes==padded);
    assert(w.encode(pd.form_id,pd.operands).bytes==bytes.bytes);
#ifdef EDIR_TEST_REAL_DSYMSPEC
    auto ds=a::import_dsymspec(dsymspec_riscv64);
    assert(validate(ds.profile).ok()&&ds.codec_count()==0&&ds.external_count()+ds.metadata_count()>0);
    std::cout<<"DSymspec generated riscv64 catalog: external="<<ds.external_count()
             <<" metadata="<<ds.metadata_count()<<"\n";
#else
    dsymspec_decl decl{DSYMSPEC_DECL_FORM,"example",nullptr,nullptr};
    dsymspec_target ds{"test",1,&decl};auto imported=a::import_dsymspec(ds);
    assert(imported.metadata_count()==1&&imported.codec_count()==0);
#endif
    if(arch_profiles!=23||isa_profiles!=23||arch_reference<400||isa_reference<500)++failures;
    if(failures){std::cerr<<failures<<" adapter regression failures\n";return 1;}
}
