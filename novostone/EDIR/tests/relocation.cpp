#include <edir/relocation.hpp>
#include <edir/reference.hpp>
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace edir;
namespace {
void require(bool ok,const char* expr,int line) {
    if(!ok) {
        std::cerr<<"relocation test line "<<line<<": "<<expr<<"\n";
        std::exit(1);
    }
}
#define REQUIRE(expr) require(bool(expr),#expr,__LINE__)
void rejected(const EncodeResult& result,Status status) {
    REQUIRE(result.status==status);
    REQUIRE(result.bytes.empty());
    REQUIRE(result.fixups.empty());
}
constexpr auto u64max=std::numeric_limits<std::uint64_t>::max();
constexpr auto i64min=std::numeric_limits<std::int64_t>::min();
constexpr auto i64max=std::numeric_limits<std::int64_t>::max();

Form wide_form(std::string id,std::uint8_t opcode,bool signed_value,Relocation r) {
    Form f;
    f.id=f.mnemonic=std::move(id);
    f.fixed={opcode,0,0,0,0,0,0,0,0};
    f.mask={255,0,0,0,0,0,0,0,0};
    Operand value;
    value.name="value";value.width=64;value.is_signed=signed_value;
    value.slices={{8,64,0}};value.relocation=std::move(r);
    f.operands={value};
    return f;
}
Profile fixture() {
    Profile p;
    p.name=p.architecture="relocation-fixture";p.max_bytes=32;
    Form f;
    f.id=f.mnemonic="two";
    f.fixed={0xa1,0,0};f.mask={255,0,0};
    Operand abs;
    abs.name="abs";abs.width=4;abs.slices={{8,4,0}};
    abs.relocation=Relocation{"ABS4",false,false,0};
    abs.excluded={7};
    Operand rel;
    rel.name="rel";rel.width=12;rel.is_signed=true;rel.scale=2;
    rel.kind=OperandKind::relative;
    rel.slices={{12,4,8},{16,8,0}};
    rel.relocation=Relocation{"PCREL_SPLIT",true,true,4};
    Operand tail;
    tail.name="tail";tail.width=32;tail.encoding=OperandEncoding::uleb;
    f.operands={abs,rel,tail};
    p.forms.push_back(f);
    f.id="two-alias";f.mnemonic="alias";f.alias_of="two";f.priority=-1;
    p.forms.push_back(f);
    p.forms.push_back(wide_form("absolute",0xa2,false,{"ABS64",false,false,0}));
    p.forms.push_back(wide_form("signed",0xa3,true,{"ABS64S",false,false,0}));
    p.forms.push_back(wide_form("pcrel",0xa4,true,{"PCREL64",true,true,-3}));
    p.forms.push_back(wide_form("bias-min",0xa5,true,{"BIAS_MIN",true,false,i64min}));
    p.forms.push_back(wide_form("bias-max",0xa6,true,{"BIAS_MAX",true,false,i64max}));
    Form generic;
    generic.id=generic.mnemonic="generic";
    generic.fixed={0xa7,0};generic.mask={255,0};
    Operand encoded;
    encoded.name="addr";encoded.width=8;encoded.slices={{8,8,0}};
    encoded.relocation=Relocation{"ABS8",false,false,0};
    generic.operands={encoded};
    p.forms.push_back(generic);
    Form shadow;
    shadow.id=shadow.mnemonic="shadow";
    shadow.fixed={0xa7,0x45};shadow.mask={255,255};shadow.priority=10;
    p.forms.push_back(shadow);
    return p;
}
void reference_cases() {
    Codec x86(reference_profile("x86-64-mini"));
    auto branch=x86.encode_symbolic("x64.jmp.rel8",std::array<Binding,1>{Symbol{"dst",0}});
    REQUIRE(branch);
    REQUIRE(resolve_fixups(x86,branch,100,SymbolTable{{"dst",229}}).bytes==Bytes({0xeb,0x7f}));
    REQUIRE(resolve_fixups(x86,branch,100,SymbolTable{{"dst",0}}).bytes==Bytes({0xeb,0x9a}));
    rejected(resolve_fixups(x86,branch,100,SymbolTable{{"dst",230}}),Status::bad_operands);
    rejected(resolve_fixups(x86,branch,1000,SymbolTable{{"dst",873}}),Status::bad_operands);
    // Exclusive end is exactly 2^64, offset -1 is representable.
    REQUIRE(resolve_fixups(x86,branch,u64max-1,SymbolTable{{"dst",u64max}}).bytes==Bytes({0xeb,0xff}));
    rejected(resolve_fixups(x86,branch,u64max,SymbolTable{{"dst",u64max}}),Status::bad_operands);
    Codec rv(reference_profile("rv64-mini"));
    const std::array<Binding,3> bindings{std::uint64_t{3},std::uint64_t{5},Symbol{"loop",0}};
    auto symbolic=rv.encode_symbolic("rv64.beq",bindings);
    REQUIRE(symbolic);
    auto resolved=resolve_fixups(rv,symbolic,bindings,4096,SymbolTable{{"loop",4080}});
    REQUIRE(resolved);
    REQUIRE(resolved.bytes==rv.encode("rv64.beq",std::array<std::uint64_t,3>{3,5,static_cast<std::uint64_t>(-16)}).bytes);
    rejected(resolve_fixups(rv,symbolic,4096,SymbolTable{{"loop",4081}}),Status::bad_operands);
    Codec arm(reference_profile("aarch64-mini"));
    auto jump=arm.encode_symbolic("a64.b",std::array<Binding,1>{Symbol{"target",0}});
    REQUIRE(resolve_fixups(arm,jump,256,SymbolTable{{"target",264}}).bytes==Bytes({2,0,0,0x14}));
}
void metadata_cases(const Codec& c) {
    const std::array<Binding,3> bindings{Symbol{"x",0},Symbol{"x",98},std::uint64_t{128}};
    auto artifact=c.encode_symbolic("two-alias",bindings);
    REQUIRE(artifact);
    REQUIRE(artifact.bytes==Bytes({0xa1,0,0,0x80,1}));
    unsigned calls=0;
    auto resolver=[&](std::string_view name)->std::optional<std::uint64_t>{
        REQUIRE(name=="x");++calls;return 5;
    };
    auto resolved=resolve_fixups(c,artifact,bindings,100,resolver);
    REQUIRE(resolved);
    REQUIRE(calls==1);
    REQUIRE(resolved.form_id=="two-alias");
    REQUIRE(resolved.bytes==Bytes({0xa1,0xf5,0xfd,0x80,1})); // (5+98)-(100+5+4)=-6 -> -3 split
    REQUIRE(artifact.bytes==Bytes({0xa1,0,0,0x80,1}));
    REQUIRE(artifact.fixups.size()==2);
    REQUIRE(resolve_fixups(c,artifact,100,SymbolTable{{"x",5}}).bytes==resolved.bytes);
    rejected(resolve_fixups(c,artifact,100,SymbolTable{}),Status::not_found);
    rejected(resolve_fixups(c,artifact,100,SymbolTable{{"x",7}}),Status::bad_operands);
    rejected(resolve_fixups(c,artifact,100,SymbolResolver{[](std::string_view)->std::optional<std::uint64_t>{
        throw std::runtime_error("failure");
    }}),Status::invalid);

    // Every structural fixup field is checked before invoking the resolver.
    for(unsigned which=0;which<14;++which) {
        auto forged=artifact;
        auto& f=forged.fixups[1];
        switch(which) {
        case 0:f.operand="wrong";break;
        case 1:f.kind="forged";break;
        case 2:f.pc_bias++;break;
        case 3:f.pc_relative=false;break;
        case 4:f.use_instruction_end=false;break;
        case 5:f.is_signed=false;break;
        case 6:f.width=1;break;
        case 7:f.scale=1;break;
        case 8:f.slices[0].wire_bit=0;break;
        case 9:forged.fixups.push_back(f);break;
        case 10:std::swap(forged.fixups[0],forged.fixups[1]);break;
        case 11:forged.bytes[0]=0;break;
        case 12:forged.bytes[2]=1;break;
        case 13:forged.bytes.push_back(0);break;
        }
        calls=0;
        rejected(resolve_fixups(c,forged,100,resolver),Status::invalid);
        REQUIRE(calls==0);
    }
    auto forged=artifact;
    forged.fixups[0].symbol="y";
    rejected(resolve_fixups(c,forged,bindings,100,SymbolTable{{"x",5},{"y",5}}),Status::invalid);
    forged=artifact;forged.fixups[1].addend+=2;
    rejected(resolve_fixups(c,forged,bindings,100,SymbolTable{{"x",5}}),Status::invalid);
    forged=artifact;forged.fixups.clear();
    rejected(resolve_fixups(c,forged,bindings,100,SymbolTable{{"x",5}}),Status::invalid);
    forged=artifact;forged.bytes[3]=0x82;
    rejected(resolve_fixups(c,forged,bindings,100,SymbolTable{{"x",5}}),Status::invalid);

    auto two=c.encode_symbolic("two",std::array<Binding,3>{Symbol{"ok",0},Symbol{"missing",0},std::uint64_t{0}});
    rejected(resolve_fixups(c,two,100,SymbolTable{{"ok",1}}),Status::not_found);
    REQUIRE(two.fixups.size()==2); // first success never commits partial bytes
    auto shadow=c.encode_symbolic("generic",std::array<Binding,1>{Symbol{"dst",0}});
    REQUIRE(shadow);
    rejected(resolve_fixups(c,shadow,0,SymbolTable{{"dst",0x45}}),Status::ambiguous);
    REQUIRE(resolve_fixups(c,shadow,0,SymbolTable{{"dst",0x46}}).bytes==Bytes({0xa7,0x46}));
    auto numeric=c.encode("two",std::array<std::uint64_t,3>{0,0,0});
    REQUIRE(resolve_fixups(c,numeric,0,SymbolResolver{}).bytes==numeric.bytes);
    rejected(resolve_fixups(c,numeric,u64max,SymbolResolver{}),Status::bad_operands);
}
void arithmetic_cases(const Codec& c) {
    auto try_value=[&](std::string_view form,std::uint64_t at,std::uint64_t target,std::int64_t add) {
        auto e=c.encode_symbolic(form,std::array<Binding,1>{Symbol{"x",add}});
        REQUIRE(e);
        return resolve_fixups(c,e,at,SymbolTable{{"x",target}});
    };
    REQUIRE(try_value("absolute",0,u64max,0).bytes==Bytes({0xa2,255,255,255,255,255,255,255,255}));
    rejected(try_value("absolute",0,u64max,1),Status::bad_operands);
    rejected(try_value("absolute",0,0,-1),Status::bad_operands);
    REQUIRE(try_value("absolute",0,std::uint64_t{1}<<63,i64min).bytes==Bytes({0xa2,0,0,0,0,0,0,0,0}));
    REQUIRE(try_value("signed",0,0,i64min).bytes==Bytes({0xa3,0,0,0,0,0,0,0,128}));
    rejected(try_value("signed",0,u64max,0),Status::bad_operands);
    rejected(try_value("signed",0,1ULL<<63,0),Status::bad_operands);
    // An overflowing intermediate S+A cancels against PC; no wrap.
    auto cancellation=try_value("pcrel",u64max-8,u64max,20);
    REQUIRE(cancellation);
    REQUIRE(c.decode(cancellation.bytes).operands==std::vector<std::uint64_t>{22});
    auto min_bias=try_value("bias-min",1,0,0);
    REQUIRE(min_bias);
    REQUIRE(c.decode(min_bias.bytes).operands==std::vector<std::uint64_t>{static_cast<std::uint64_t>(i64max)});
    rejected(try_value("bias-min",0,0,0),Status::bad_operands);
    auto max_bias=try_value("bias-max",1,0,0);
    REQUIRE(max_bias);
    REQUIRE(c.decode(max_bias.bytes).operands==std::vector<std::uint64_t>{static_cast<std::uint64_t>(i64min)});
    rejected(try_value("bias-max",2,0,0),Status::bad_operands);
}
}
int main() {
    reference_cases();
    Codec c(fixture());
    metadata_cases(c);
    arithmetic_cases(c);
}
