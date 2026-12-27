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
    for(unsigned n=2;n<100;n++)if(n<=UINT64_MAX/o.scale&&valid(n*o.scale))return n*o.scale;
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
    return d&&d.form_id==f.id&&d.original==encoded.bytes&&
        codec.encode_exact(d)&&codec.encode_exact(d).bytes==encoded.bytes;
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
            assert(strict.profile.forms.size()==native.instructions().size());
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
            ++arch_profiles;
        }catch(const std::exception& e){std::cerr<<"ArchML "<<ent.path().filename()<<": "<<e.what()<<"\n";++failures;}
    }
    std::cout<<"ArchML profiles="<<arch_profiles<<" strict_codec="<<strict_codec<<" strict_external="<<strict_external
             <<" compatibility_codec="<<arch_codec<<" compatibility_external="<<arch_external<<" metadata="<<arch_meta
             <<" reference_encodings="<<arch_reference<<"\n";
    std::size_t isa_profiles=0,isa_codec=0,isa_external=0,isa_meta=0,isa_reference=0;
    for(const auto& [unused,path]:si::available(argv[2])){
        try{
            const auto native=si::load_file(path);
            auto result=a::import_simple_isa(path);
            assert(result.profile.forms.size()==native.operations.size());
            assert(validate(result.profile).ok());
            isa_codec+=result.codec_count();isa_external+=result.external_count();isa_meta+=result.metadata_count();
            Codec codec(result.profile);
            for(const auto& f:codec.profile().forms){
                if(f.availability!=Availability::codec)continue;
                auto vals=sample_values(codec.profile(),f);
                si::Operands args;
                for(std::size_t i=0;i<f.operands.size();++i){
                    const auto& o=f.operands[i];
                    if(o.kind==OperandKind::reg){
                        auto reg=std::find_if(codec.profile().registers.begin(),codec.profile().registers.end(),
                            [&](const Register& r){return r.bank==o.register_bank&&r.encoding==vals[i];});
                        assert(reg!=codec.profile().registers.end());
                        args.emplace(o.name,reg->name);
                    }else if(o.is_signed)args.emplace(o.name,std::bit_cast<std::int64_t>(vals[i]));
                    else args.emplace(o.name,vals[i]);
                }
                auto encoded=codec.encode(f.id,vals);
                if(!compare(codec,f,encoded)){std::cerr<<"inconsistent SimpleISA "<<codec.profile().name<<" "<<f.id<<"\n";++failures;continue;}
                if(encoded){
                    if(native.encode(f.id,args)!=encoded.bytes){std::cerr<<"SimpleISA bytes differ: "<<f.id<<"\n";++failures;}
                    ++isa_reference;
                }
            }
            ++isa_profiles;
        }catch(const std::exception& e){std::cerr<<"SimpleISA "<<path.filename()<<": "<<e.what()<<"\n";++failures;}
    }
    std::cout<<"SimpleISA profiles="<<isa_profiles<<" codec="<<isa_codec<<" external="<<isa_external
             <<" metadata="<<isa_meta<<" reference_encodings="<<isa_reference<<"\n";
    // Independent golden signed LEB128 from the real SimpleISA Wasm profile.
    auto wasm=a::import_simple_isa(fs::path(argv[2])/"wasm.isa");
    Codec w(wasm.profile);
    auto bytes=w.encode("i32_const",std::array<std::uint64_t,1>{std::uint64_t{0}-2});
    assert(bytes&&bytes.bytes==Bytes({0x41,0x7e}));
    auto d=w.decode(bytes.bytes);
    assert(d&&d.operands==std::vector<std::uint64_t>{std::uint64_t{0}-2});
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
