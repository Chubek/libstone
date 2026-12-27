#include <edir/serialization.hpp>
#include <edir/profile.hpp>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
using namespace edir;
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
template<class F> void rejects(F run,const char* why) {
    try{run();}catch(const std::invalid_argument&){return;}catch(const std::out_of_range&){return;}
    throw std::runtime_error(std::string("expected rejection: ")+why);
}
Form opcode(std::string id,std::uint8_t b) {
    Form f;f.id=id;f.mnemonic=id;f.fixed={b};f.mask={0xff};return f;
}
Profile fixture() {
    Profile p;p.name="base";p.architecture="test";p.max_bytes=32;
    p.modes={"default","special"};p.default_mode="default";
    p.features={{"base",{},{}},{"ext",{"base"},{}}};
    p.default_features={"base","ext"};
    p.registers={{"r1","gpr",1,64,{"one"}},{"r2","gpr",2,64,{}}};
    auto a=opcode("nibble",0xa0);a.mask={0xf0};
    Operand small;small.name="n";small.width=4;small.slices={{0,4,0}};
    small.allowed={0,1,2,15};small.excluded={1};a.operands={small};
    a.syntax="nibble {n}";a.effects={"write"};a.provenance="test vector";
    auto w=opcode("wide",0xb0);w.fixed.resize(9,0);w.mask.resize(9,0);
    Operand wide;wide.name="u";wide.width=64;wide.slices={{8,64,0}};
    wide.allowed={0,0x8000000000000000ULL,UINT64_MAX};w.operands={wide};
    w.requires_features={"ext"};
    auto r=opcode("reg",0xc0);r.mask={0xf0};
    Operand reg;reg.name="r";reg.kind=OperandKind::reg;reg.width=4;reg.slices={{0,4,0}};
    reg.register_bank="gpr";r.operands={reg};
    auto s=opcode("scaled",0xd0);s.mask={0xf0};
    Operand scaled;scaled.name="delta";scaled.kind=OperandKind::relative;scaled.width=4;scaled.is_signed=true;
    scaled.scale=2;scaled.slices={{0,4,0}};
    scaled.allowed={0,2,UINT64_MAX-1};scaled.relocation=Relocation{"relative",true,true,-4};s.operands={scaled};
    auto l=opcode("leb",0xe0);Operand leb;leb.name="u";leb.width=64;leb.encoding=OperandEncoding::uleb;
    l.operands={leb};l.provenance="LEB fixture";
    auto m=opcode("metadata",0xf0);m.fixed.clear();m.mask.clear();
    m.availability=Availability::metadata_only;m.unavailable_reason="text-only";
    p.forms={a,w,r,s,l,m};
    return p;
}
void verify_model(const Profile& p) {
    auto result=validate(p);
    for(const auto& d:result.diagnostics)if(d.severity==Diagnostic::Severity::error)
        std::cerr<<d.code<<" "<<d.subject<<": "<<d.message<<"\n";
    require(result.ok(),"test profile invalid");
}
void mutate(std::string& str,std::string_view from,std::string_view to) {
    auto n=str.find(from);require(n!=std::string::npos,"test replacement marker absent");
    str.replace(n,from.size(),to);
}
std::uint32_t crc32c(std::string_view s) {
    std::uint32_t crc=0xffffffff;
    for(unsigned char c:s){crc^=c;for(int i=0;i<8;i++)crc=(crc>>1)^(crc&1?0x82f63b78u:0);}
    return ~crc;
}
void put(Bytes& b,std::size_t offset,std::uint64_t n,unsigned count) {
    for(unsigned i=0;i<count;++i)b[offset+i]=std::uint8_t(n>>(8*i));
}
std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};
}
}
int main() try {
    auto p=fixture();
    verify_model(p);
    auto json=to_json(p,false), pretty=to_json(p,true);
    require(json.find("leb_policy")==std::string::npos && json.find("length_rules")==std::string::npos,
            "legacy defaults preserve compact interchange");
    auto padded=p; padded.forms[4].operands[0].leb_policy=LebPolicy::padded;
    const auto padded_json=to_json(padded);
    require(from_json(padded_json)==padded && from_binary(to_binary(padded))==padded,
            "padded LEB policy JSON/binary roundtrip");
    auto unknown=padded_json; mutate(unknown,"\"padded\"","\"unknown\"");
    rejects([&]{(void)from_json(unknown);},"unknown LEB policy");
    auto classified=p;
    classified.forms.erase(classified.forms.begin()+4); // no variable tails
    classified.length_rules={{{0xa0},{0xf0},1},{{0xb0},{0xff},9},
        {{0xc0},{0xf0},1},{{0xd0},{0xf0},1},{{0xe0},{0xff},0}};
    require(from_json(to_json(classified))==classified &&
            from_binary(to_binary(classified))==classified,"length rules JSON/binary roundtrip");
    ProfileOverlay length_overlay; length_overlay.name="classified";
    length_overlay.length_rules=classified.length_rules;
    require(overlay_from_json(overlay_to_json(length_overlay))==length_overlay,
            "length rule override JSON roundtrip");
    auto inherited=derive_profile(classified,length_overlay);
    require(inherited.length_rules==classified.length_rules,"classifier inheritance/override");
    length_overlay.length_rules=std::vector<LengthRule>{};
    require(derive_profile(classified,length_overlay).length_rules.empty(),"explicit empty length override");

    require(from_json(json)==p,"compact JSON roundtrip");
    require(from_json(pretty)==p,"formatted JSON roundtrip");
    require(to_json(from_json(pretty))==json,"canonical deterministic profile JSON");
    require(json.find("\"18446744073709551615\"")!=json.npos,"u64 max must be quoted exactly");
    auto numeric=json;
    mutate(numeric,"\"18446744073709551615\"","18446744073709551615");
    require(from_json(numeric)==p,"exact unquoted u64 support");
    auto malformed=numeric;
    mutate(malformed,"18446744073709551615","18446744073709551616");
    rejects([&]{(void)from_json(malformed);},"overflowing numeric u64");
    malformed=json;mutate(malformed,"\"18446744073709551615\"","\"18446744073709551616\"");
    rejects([&]{(void)from_json(malformed);},"overflowing quoted u64");
    malformed=json;mutate(malformed,"\"18446744073709551615\"","-1");
    rejects([&]{(void)from_json(malformed);},"negative unsigned number");
    malformed=json;mutate(malformed,"\"encoding\":\"1\"","\"encoding\":-0");
    rejects([&]{(void)from_json(malformed);},"negative zero in unsigned field");
    mutate(malformed,"\"encoding\":-0","\"encoding\":0");
    require(from_json(malformed).registers.front().encoding==0,"unquoted unsigned zero");
    malformed=json;mutate(malformed,"\"18446744073709551615\"","1.0");
    rejects([&]{(void)from_json(malformed);},"floating integer");
    malformed=json;mutate(malformed,"\"18446744073709551615\"","\"01\"");
    rejects([&]{(void)from_json(malformed);},"noncanonical decimal string");
    malformed=json;mutate(malformed,"\"width\":4","\"width\":256");
    rejects([&]{(void)from_json(malformed);},"width outside field integer range");
    malformed=json;mutate(malformed,"\"width\":4","\"width\":4,\"width\":4");
    rejects([&]{(void)from_json(malformed);},"duplicate nested key");
    malformed=json;mutate(malformed,"\"width\":4","\"width\":4,\"unknown\":0");
    rejects([&]{(void)from_json(malformed);},"unknown nested key");
    rejects([&]{(void)from_json("{\"version\":1,\"version\":1}");},"duplicate root key");
    malformed=json;mutate(malformed,"\"test vector\"","\"test\\u0000vector\"");
    rejects([&]{(void)from_json(malformed);},"NUL in string");
    malformed=json;malformed.push_back('\0');malformed+="{}";
    rejects([&]{(void)from_json(malformed);},"raw NUL before trailing JSON");
    malformed=json+" {}";
    rejects([&]{(void)from_json(malformed);},"trailing document");
    malformed=json;mutate(malformed,"\"version\":1","\"version\":2");
    rejects([&]{(void)from_json(malformed);},"unknown schema version");
    malformed=json;mutate(malformed,"\"fixed\":\"a0\"","\"fixed\":\"a\"");
    rejects([&]{(void)from_json(malformed);},"odd hex length");
    malformed=json;mutate(malformed,"\"fixed\":\"a0\"","\"fixed\":\"gg\"");
    rejects([&]{(void)from_json(malformed);},"invalid hex digit");
    SerializationLimits small;small.max_bytes=json.size()-1;
    rejects([&]{(void)from_json(json,small);},"total byte ceiling");
    small={};small.max_depth=1;
    rejects([&]{(void)from_json(json,small);},"nesting ceiling");
    small={};small.max_nodes=1;
    rejects([&]{(void)from_json(json,small);},"node ceiling");
    small={};small.max_depth=std::numeric_limits<std::size_t>::max();
    rejects([&]{(void)from_json(json,small);},"hard limit");

    auto binary=to_binary(p);
    require(from_binary(binary)==p,"binary roundtrip");
    require(to_binary(from_binary(binary))==binary,"canonical binary");
    require(crc32c("123456789")==0xe3069283u,"CRC-32C golden");
    require(binary.size()==24+json.size(),"binary fixed header");
    require(std::equal(json.begin(),json.end(),binary.begin()+24),"binary canonical payload");
    for(std::size_t i=0;i<24;i++)
        rejects([&]{(void)from_binary(std::span<const std::uint8_t>(binary).first(i));},"truncated binary header");
    auto broken=binary;broken.back()^=1;
    rejects([&]{(void)from_binary(broken);},"corrupt CRC payload");
    broken=binary;broken[8]=2;
    rejects([&]{(void)from_binary(broken);},"unsupported binary version");
    broken=binary;broken[12]^=1;
    rejects([&]{(void)from_binary(broken);},"corrupt binary length");
    broken=binary;broken.push_back(0);
    rejects([&]{(void)from_binary(broken);},"trailing binary data");
    broken=binary;broken.resize(24);broken.insert(broken.end(),pretty.begin(),pretty.end());
    put(broken,12,pretty.size(),8);put(broken,20,crc32c(pretty),4);
    rejects([&]{(void)from_binary(broken);},"valid CRC but noncanonical binary payload");

    ProfileOverlay patch;
    patch.name="derived";
    patch.max_bytes=64;
    patch.add_modes={"third"};
    patch.default_mode="third";
    patch.add_features={{"third_feature",{"base"},{}}};
    patch.default_features=std::vector<std::string>{"third_feature"};
    patch.replace_features={{"ext",{"base","third_feature"},{}}};
    patch.replace_registers={p.registers[0]};patch.replace_registers[0].aliases.push_back("first");
    patch.add_registers={{"r3","gpr",3,64,{}}};
    patch.remove_forms={"nibble"};
    patch.replace_forms={p.forms[1]};patch.replace_forms[0].provenance="derived";
    patch.add_forms={opcode("nop",0xf1)};
    auto overlay_json=overlay_to_json(patch);
    require(overlay_from_json(overlay_json)==patch,"overlay JSON roundtrip");
    require(overlay_to_json(overlay_from_json(overlay_json))==overlay_json,"canonical overlay JSON");
    auto d=derive_profile(p,patch);verify_model(d);
    require(d.name=="derived"&&d.architecture==p.architecture&&d.byte_order==p.byte_order,"inherit architecture");
    require(d.default_mode=="third"&&d.max_bytes==64,"replace profile settings");
    require(!find_form(d,"nibble")&&find_form(d,"nop")&&find_form(d,"wide")->provenance=="derived","explicit form edits");
    require(d.forms.front().id=="wide"&&d.forms.back().id=="nop","stable record order");
    require(find_register(d,"gpr","first")!=nullptr,"register replacement");
    auto ctx=resolve_context(d,{"third",{"ext"},true});
    require(ctx&&std::find(ctx->features.begin(),ctx->features.end(),"base")!=ctx->features.end(),"inherited feature closure");
    require(find_form(p,"nibble")&&!find_form(p,"nop"),"base unchanged");
    ProfileRegistry registry;registry.add(p);registry.add_derived("base",patch);
    require(registry.names()==std::vector<std::string>{"base","derived"},"registry order");
    require(registry.at("derived")==d,"registry materialization");
    auto bad=patch;bad.name="bad";bad.remove_features={"base"};
    rejects([&]{registry.add_derived("base",bad);},"broken feature dependency transaction");
    require(!registry.contains("bad")&&registry.at("base")==p,"failed registry transaction leaves profiles unchanged");
    rejects([&]{registry.add(p);},"duplicate registration");
    rejects([&]{registry.add_derived("missing",patch);},"missing base");
    bad=patch;bad.remove_forms={"missing"};rejects([&]{(void)derive_profile(p,bad);},"unknown remove");
    bad=patch;bad.add_forms={p.forms[0]};rejects([&]{(void)derive_profile(p,bad);},"remove/add collision");
    bad=patch;bad.replace_forms[0].id="missing";rejects([&]{(void)derive_profile(p,bad);},"unknown replace");
    rejects([&]{(void)overlay_from_json("{\"version\":1,\"name\":\"new\",\"architecture\":\"other\"}");},"overlay cannot change architecture");

    namespace fs=std::filesystem;
    auto dir=fs::temp_directory_path()/("edir-serialization-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    require(fs::create_directory(dir),"temporary test directory creation");
    struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{dir};
    save_profile(dir/"plain.json",p);
    save_profile(dir/"binary.edir",p,true);
    require(load_profile(dir/"plain.json")==p&&load_profile(dir/"binary.edir")==p,"file load autodetection");
    auto old=read_file(dir/"plain.json");
    auto wrong=p;wrong.version=0;
    rejects([&]{save_profile(dir/"plain.json",wrong);},"validate before opening destination");
    require(read_file(dir/"plain.json")==old,"invalid model did not truncate destination");
    std::cout<<"EDIR canonical JSON/binary, strict rejection, overlays and registry passed\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
