#include <edir/model.hpp>
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

using namespace edir;
namespace {
void require(bool condition,const char* expr,int line) {
    if(!condition) {
        std::cerr<<"model test line "<<line<<": "<<expr<<'\n';
        std::exit(1);
    }
}
#define CHECK(x) require(bool(x),#x,__LINE__)

Operand field(std::string name,unsigned width,unsigned wire_bit,bool sign=false,
              std::uint64_t scale=1) {
    Operand op;
    op.name=std::move(name);
    op.width=static_cast<std::uint8_t>(width);
    op.is_signed=sign;
    op.scale=scale;
    op.slices.push_back({static_cast<std::uint16_t>(wire_bit),
                         static_cast<std::uint8_t>(width),0});
    return op;
}
Form fixed(std::string id,Bytes bytes) {
    Form f;
    f.id=id; f.mnemonic=std::move(id);
    f.fixed=std::move(bytes); f.mask.assign(f.fixed.size(),0xff);
    return f;
}
Profile basic() {
    Profile p;
    p.name="tiny-v1";p.architecture="tiny";p.max_bytes=16;
    p.modes={"m16","m32"};p.default_mode="m32";
    p.features={{"base",{},{}},{"ext",{"base"},{"incompatible"}},{"incompatible",{}, {}}};
    p.default_features={"ext"};
    p.registers={{"r0","gpr",0,16,{"zero"}},{"r1","gpr",1,16,{}},
                 {"r2","gpr",2,16,{}},{"r3","gpr",3,16,{}}};
    auto f=fixed("op",{0x80});
    f.mask={0xf0};
    auto reg=field("reg",2,0);
    reg.kind=OperandKind::reg; reg.register_bank="gpr";
    f.operands.push_back(reg);
    f.operands.push_back(field("imm",2,2,true,2));
    p.forms.push_back(f);
    return p;
}
void arithmetic() {
    Profile p;
    // Exhaust all values for small raw widths and multiple scales.
    for(unsigned width=1;width<=12;++width) {
        const auto n=std::uint64_t{1}<<width;
        for(bool sign : {false,true}) for(std::uint64_t scale : {1U,2U,3U,17U}) {
            auto op=field("n",width,0,sign,scale);
            for(std::uint64_t raw=0;raw<n;++raw) {
                std::int64_t signed_raw=static_cast<std::int64_t>(raw);
                if(sign && raw>=n/2U) signed_raw-=static_cast<std::int64_t>(n);
                auto expected=static_cast<std::uint64_t>(signed_raw*static_cast<std::int64_t>(scale));
                std::uint64_t logical=0,back=0;
                CHECK(unpack_operand(p,op,raw,logical)&&logical==expected);
                CHECK(pack_operand(p,op,logical,back)&&back==raw);
            }
            std::uint64_t untouched=99;
            CHECK(!unpack_operand(p,op,n,untouched)&&untouched==99);
            if(scale!=1) CHECK(!pack_operand(p,op,1,untouched)&&untouched==99);
        }
    }
    const auto umax=std::numeric_limits<std::uint64_t>::max();
    const auto neg_mag=std::uint64_t{1}<<63U;
    auto u=field("u",64,0);
    auto s=field("s",64,0,true);
    std::uint64_t raw=0,value=0;
    CHECK(pack_operand(p,u,umax,raw)&&raw==umax);
    CHECK(unpack_operand(p,u,umax,value)&&value==umax);
    CHECK(pack_operand(p,s,neg_mag,raw)&&raw==neg_mag);
    CHECK(unpack_operand(p,s,neg_mag,value)&&value==neg_mag);
    CHECK(pack_operand(p,s,umax,raw)&&raw==umax);
    CHECK(unpack_operand(p,s,umax,value)&&value==umax);
    s.scale=2;
    CHECK(pack_operand(p,s,neg_mag,raw)&&raw==(neg_mag+(neg_mag/2U)));
    CHECK(unpack_operand(p,s,raw,value)&&value==neg_mag);
    CHECK(!unpack_operand(p,s,neg_mag,value)); // negative scale overflow
    CHECK(!unpack_operand(p,s,neg_mag-1U,value)); // positive scale overflow
    u.scale=umax;
    CHECK(pack_operand(p,u,umax,raw)&&raw==1);
    CHECK(!unpack_operand(p,u,2,value));
    CHECK(unpack_operand(p,u,1,value)&&value==umax);
    s.scale=umax;
    CHECK(!unpack_operand(p,s,umax,value));
    CHECK(!pack_operand(p,s,neg_mag,raw));
    CHECK(pack_operand(p,s,0,raw)&&raw==0);
    auto implicit=field("implicit",2,0);
    implicit.slices.clear();implicit.constant=2;
    CHECK(pack_operand(p,implicit,2,raw)&&raw==2);
    CHECK(!pack_operand(p,implicit,1,raw));
    CHECK(!unpack_operand(p,implicit,3,value));
    auto reg=basic().forms.front().operands.front();
    reg.allowed={0,1,2};
    reg.excluded={1};
    const auto b=basic();
    CHECK(pack_operand(b,reg,0,raw)&&raw==0);
    CHECK(!pack_operand(b,reg,1,raw));
    CHECK(!pack_operand(b,reg,3,raw));
    CHECK(!pack_operand(b,reg,4,raw));
    CHECK(unpack_operand(b,reg,2,value)&&value==2);
}
void validation() {
    CHECK(validate(basic()).ok());
    auto bad=[](auto mutate) {
        auto p=basic();mutate(p);auto check=validate(p);
        CHECK(!check.ok()&&!check.diagnostics.empty());
    };
    bad([](Profile& p){p.version=0;});
    bad([](Profile& p){p.max_bytes=0;});
    bad([](Profile& p){p.max_bytes=257;});
    bad([](Profile& p){p.modes.push_back("m32");});
    bad([](Profile& p){p.default_mode="missing";});
    bad([](Profile& p){p.features[0].implies={"ext"};});
    bad([](Profile& p){p.features[0].conflicts={"ext"};});
    bad([](Profile& p){p.features[0].implies={"missing"};});
    bad([](Profile& p){p.features[0].conflicts={"missing"};});
    bad([](Profile& p){p.default_features.push_back("incompatible");});
    bad([](Profile& p){p.registers[1].encoding=0;});
    bad([](Profile& p){p.registers[1].aliases={"zero"};});
    bad([](Profile& p){p.registers[1].bits=0;});
    bad([](Profile& p){p.forms[0].fixed[0]|=1;});
    bad([](Profile& p){p.forms[0].mask.clear();});
    bad([](Profile& p){p.forms[0].operands[0].slices[0].wire_bit=4;});
    bad([](Profile& p){p.forms[0].operands[0].slices[0].wire_bit=2;});
    bad([](Profile& p){p.forms[0].operands[0].slices[0].width=1;});
    bad([](Profile& p){p.forms[0].operands[0].slices[0].wire_bit=8;});
    bad([](Profile& p){p.forms[0].operands[0].slices.push_back({0,1,0});});
    bad([](Profile& p){p.forms[0].operands[0].width=0;});
    bad([](Profile& p){p.forms[0].operands[0].width=65;});
    bad([](Profile& p){p.forms[0].operands[0].scale=0;});
    bad([](Profile& p){p.forms[0].operands[0].register_bank.clear();});
    bad([](Profile& p){p.forms[0].operands[0].register_bank="missing";});
    bad([](Profile& p){p.forms[0].operands[0].allowed={0,1};p.forms[0].operands[0].excluded={0,1};});
    bad([](Profile& p){p.forms[0].operands[0].constant=4;});
    bad([](Profile& p){p.forms[0].operands[1].constant=1;});
    bad([](Profile& p){p.forms[0].operands[0].name=p.forms[0].operands[1].name;});
    bad([](Profile& p){p.forms[0].requires_features={"ext"};p.forms[0].excludes_features={"base"};});
    bad([](Profile& p){p.forms[0].modes={"missing"};});
    bad([](Profile& p){p.forms[0].operands[0].relocation=Relocation{"abs",false,true,0};});
    bad([](Profile& p){p.forms.push_back(p.forms[0]);});
    bad([](Profile& p){p.forms[0].availability=Availability::metadata_only;});
    bad([](Profile& p){p.forms[0].availability=Availability::external;p.forms[0].unavailable_reason="provider required";});

    auto p=basic();
    p.forms[0].operands[0].allowed={0,1,2};
    p.forms[0].operands[0].excluded={1};
    CHECK(validate(p).ok());
    p.forms[0].operands[0].constant=0;
    CHECK(validate(p).ok());
    CHECK(find_register(p,"gpr","zero")==&p.registers.front());
    CHECK(find_register(p,"missing","zero")==nullptr);
    CHECK(find_form(p,"op")==&p.forms.front());
    CHECK(find_form(p,"missing")==nullptr);
    Form opaque;
    opaque.id="text";opaque.mnemonic="pseudo";opaque.availability=Availability::metadata_only;
    opaque.unavailable_reason="text-only instruction";
    p.forms.push_back(opaque);
    CHECK(validate(p).ok());

    // Noncanonical LEB encodings are rejected by the codec. The model
    // insists that raw domain, sign and configured maximum length agree.
    auto leb=fixed("leb",{0x15});
    Operand i;
    i.name="imm";i.width=64;i.is_signed=true;i.encoding=OperandEncoding::sleb;
    leb.operands.push_back(i);
    CHECK(maximum_length(leb)==11);
    p.forms={leb};
    CHECK(validate(p).ok());
    p.max_bytes=10;
    CHECK(!validate(p).ok());
    p.max_bytes=16;
    p.forms[0].operands[0].is_signed=false;
    CHECK(!validate(p).ok());
}
void predicates_and_overlap() {
    auto p=basic();
    auto ctx=resolve_context(p,{});
    CHECK(ctx && ctx->mode=="m32" && !ctx->use_defaults &&
          ctx->features==std::vector<std::string>({"base","ext"}));
    std::string err;
    Context input;
    input.features={"incompatible"};
    CHECK(!resolve_context(p,input,&err) && !err.empty());
    input.use_defaults=false;
    ctx=resolve_context(p,input);
    CHECK(ctx && ctx->features==std::vector<std::string>({"incompatible"}));
    input.mode="bad";
    CHECK(!resolve_context(p,input));
    p.forms[0].requires_features={"ext"};
    p.forms[0].modes={"m32"};
    CHECK(active(p.forms.front(),*resolve_context(p,{})));
    CHECK(!active(p.forms.front(),*ctx));

    auto a=p.forms[0];
    auto b=a;
    b.id="other";b.mnemonic="other";
    CHECK(may_overlap(p,a,b));
    p.forms={a,b}; CHECK(!validate(p).ok());
    b.priority=1; p.forms={a,b};CHECK(validate(p).ok());
    b.priority=0;b.modes={"m16"};
    CHECK(!may_overlap(p,a,b));p.forms={a,b};CHECK(validate(p).ok());
    b.modes={"m32"};b.requires_features={"incompatible"};
    CHECK(!may_overlap(p,a,b));p.forms={a,b};CHECK(validate(p).ok());
    b.requires_features={"ext"};
    // Register constraints with identical slice layouts may prove disjoint.
    a.operands[0].allowed={0,1};b.operands[0].allowed={2,3};
    CHECK(!may_overlap(p,a,b));p.forms={a,b};CHECK(validate(p).ok());
    b.operands[0].allowed={1};
    CHECK(may_overlap(p,a,b));p.forms={a,b};CHECK(!validate(p).ok());

    // Prefix-length ambiguity is not resolved by source order.
    a=fixed("short",{0x80});
    b=fixed("long",{0x80,0x66});
    CHECK(may_overlap(p,a,b));p.forms={a,b};CHECK(!validate(p).ok());
    b.priority=2;p.forms={a,b};CHECK(validate(p).ok());
    b.fixed[0]=0x81;CHECK(!may_overlap(p,a,b));

    a=basic().forms[0];
    b=a;b.id="alias";b.mnemonic="alias";b.alias_of=a.id;b.priority=-1;
    p.forms={a,b};CHECK(validate(p).ok());
    p.forms[1].priority=0;CHECK(!validate(p).ok());
    p.forms[1].priority=-1;
    p.forms[1].operands[0].excluded={0};
    CHECK(!validate(p).ok());
    p.forms[1]=b;p.forms[1].alias_of="missing";CHECK(!validate(p).ok());

    // A profile may have no machine modes or feature declarations.
    Profile no_modes;
    no_modes.name="none";no_modes.architecture="none";
    no_modes.forms={fixed("nop",{0})};
    CHECK(validate(no_modes).ok());
    CHECK(resolve_context(no_modes,{}) && resolve_context(no_modes,{})->mode.empty());
}

void large_operand_domains() {
    auto p=basic();
    auto f=fixed("large",{0xaa,0,0});
    f.mask={0xff,0,0};
    auto op=field("value",16,8);
    for(std::uint64_t value=0;value<65536;++value)
        op.allowed.push_back(value);
    op.excluded=op.allowed;
    op.excluded.erase(op.excluded.begin());
    f.operands={std::move(op)};
    p.forms={std::move(f)};
    CHECK(validate(p).ok()); // zero is the sole admissible value
    auto& excluded=p.forms[0].operands[0].excluded;
    excluded.push_back(0);
    CHECK(!validate(p).ok());
    excluded.pop_back();
    std::swap(excluded.front(),excluded.back());
    CHECK(validate(p).ok()); // membership does not depend on order
}
}
int main() {
    arithmetic();
    validation();
    predicates_and_overlap();
    large_operand_domains();
    std::cout<<"EDIR model validation and field-domain tests passed\n";
}
