#include <edir/codec.hpp>

#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace edir;
namespace {
void require(bool ok,const char* expression,int line) {
    if(!ok) {
        std::cerr << "EDIR codec regression failed at line "<<line<<": "<<expression<<"\n";
        std::exit(1);
    }
}
#define REQUIRE(expr) require(bool(expr),#expr,__LINE__)

std::uint64_t signed_bits(std::int64_t n) {
    return static_cast<std::uint64_t>(n);
}
Profile basic(std::string name) {
    Profile p;
    p.name=std::move(name);
    p.architecture=p.name;
    p.max_bytes=32;
    p.modes={"base"};
    p.default_mode="base";
    return p;
}
Form fixed(std::string id,Bytes prefix,std::string mnemonic={}) {
    Form f;
    f.id=std::move(id);
    f.mnemonic=mnemonic.empty()?f.id:std::move(mnemonic);
    f.fixed=std::move(prefix);
    f.mask=Bytes(f.fixed.size(),0xff);
    return f;
}
Operand bits(std::string name,unsigned width,bool sign,std::vector<Slice> slices) {
    Operand op;
    op.name=std::move(name);
    op.kind=OperandKind::immediate;
    op.width=static_cast<std::uint8_t>(width);
    op.is_signed=sign;
    op.slices=std::move(slices);
    return op;
}
Operand leb(std::string name,unsigned width,bool sign) {
    auto op=bits(std::move(name),width,sign,{});
    op.encoding=sign?OperandEncoding::sleb:OperandEncoding::uleb;
    return op;
}
void checked_profile(const Profile& p) {
    auto v=validate(p);
    if(!v.ok()) {
        for(const auto& d:v.diagnostics)
            std::cerr<<d.code<<" "<<d.subject<<": "<<d.message<<"\n";
        std::exit(1);
    }
}
void roundtrip(const Codec& c,std::string_view form,std::vector<std::uint64_t> operands,
               Bytes expected={},std::string_view canonical={}) {
    auto e=c.encode(form,operands);
    if(!e)std::cerr<<"encode failed for "<<form<<": "<<e.message<<"\n";
    REQUIRE(e.status==Status::ok);
    REQUIRE(e.form_id==form);
    REQUIRE(e.fixups.empty());
    if(!expected.empty())REQUIRE(e.bytes==expected);
    auto extended=e.bytes;
    extended.insert(extended.end(),{0x80,0xff,0x55});
    auto d=c.decode(extended);
    REQUIRE(d.status==Status::ok);
    REQUIRE(d.form_id==(canonical.empty()?form:canonical));
    REQUIRE(d.consumed==e.bytes.size());
    REQUIRE(d.original==e.bytes);
    REQUIRE(d.operands==operands);
    auto exact=c.encode_exact(d);
    REQUIRE(exact.status==Status::ok);
    REQUIRE(exact.bytes==e.bytes);
}

void fixed_fields() {
    auto p=basic("rv64-demo");
    for(unsigned i=0;i<32;++i) {
        Register r;
        r.name="x"+std::to_string(i);r.bank="GPR";r.encoding=i;r.bits=64;
        p.registers.push_back(std::move(r));
    }
    // addi x1,x2,3 => 0x00310093, little-endian wire bytes.
    auto addi=fixed("addi",{0x13,0x00,0x00,0x00});
    addi.mask={0x7f,0x70,0x00,0x00};
    auto rd=bits("rd",5,false,{{7,5,0}});
    auto rs=bits("rs1",5,false,{{15,5,0}});
    rd.kind=rs.kind=OperandKind::reg;
    rd.register_bank=rs.register_bank="GPR";
    addi.operands={rd,rs,bits("imm",12,true,{{20,12,0}})};
    p.forms.push_back(addi);
    auto alias=addi;
    alias.id="addi-alias";alias.mnemonic="add-imm";alias.alias_of="addi";alias.priority=-1;
    p.forms.push_back(alias);

    // Independent endian metadata: wire coordinates still describe bytes
    // directly. Split source bits permit discontiguous encodings.
    auto split=fixed("split",{0x66,0x00,0x00});
    split.mask={0xff,0x00,0x00};
    auto displacement=bits("target",12,true,{{8,4,8},{16,8,0}});
    displacement.kind=OperandKind::relative;
    displacement.scale=2;
    displacement.relocation=Relocation{"PCREL_SPLIT",true,true,4};
    auto selector=bits("selector",4,false,{{12,4,0}});
    selector.constant=10;
    auto implicit=bits("implicit",2,false,{});
    implicit.constant=3;
    split.operands={displacement,selector,implicit};
    p.forms.push_back(split);

    auto simple=fixed("domain",{0x44,0});
    simple.mask={0xff,0xf0};
    auto domain=bits("restricted",4,false,{{8,4,0}});
    domain.allowed={0,3,7};domain.excluded={3};
    simple.operands.push_back(domain);
    p.forms.push_back(simple);
    auto no_zero=simple;
    no_zero.id=no_zero.mnemonic="nonzero-fixup";
    no_zero.fixed[0]=0x45;
    no_zero.operands[0].allowed={7};
    no_zero.operands[0].excluded.clear();
    no_zero.operands[0].relocation=Relocation{"ABS4",false,false,0};
    p.forms.push_back(no_zero);

    auto big_field=fixed("u64field",{0x6a,0,0,0,0,0,0,0,0});
    big_field.mask={0xff,0,0,0,0,0,0,0,0};
    big_field.operands={bits("value",64,false,{{8,64,0}})};
    p.forms.push_back(big_field);
    auto scaled_field=fixed("scaled63",{0x6b,0,0,0,0,0,0,0,0});
    scaled_field.mask={0xff,0,0,0,0,0,0,0,0x80};
    auto scaled=bits("value",63,true,{{8,63,0}});
    scaled.scale=2;
    scaled_field.operands={scaled};
    p.forms.push_back(scaled_field);

    checked_profile(p);
    Codec c(p);
    roundtrip(c,"addi",{1,2,3},{0x93,0x00,0x31,0x00});
    roundtrip(c,"addi-alias",{1,2,3},{0x93,0x00,0x31,0x00},"addi");
    roundtrip(c,"addi",{31,0,signed_bits(-2048)},{0x93,0x0f,0x00,0x80});
    roundtrip(c,"split",{signed_bits(-2),10,3},{0x66,0xaf,0xff});
    roundtrip(c,"domain",{7},{0x44,7});
    REQUIRE(c.decode(Bytes{0x44,3}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0x44,9}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0x46}).status==Status::invalid);
    REQUIRE(c.decode(Bytes{0x45,0}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0x13}).status==Status::need_more);
    REQUIRE(c.decode(Bytes{0x13}).required>1);
    REQUIRE(c.decode(Bytes{}).status==Status::need_more);
    REQUIRE(c.encode("addi",std::array<std::uint64_t,3>{32,2,3}).status==Status::bad_operands);
    REQUIRE(c.encode("addi",std::array<std::uint64_t,3>{1,2,2048}).status==Status::bad_operands);
    REQUIRE(c.encode("addi",std::array<std::uint64_t,3>{1,2,0xfff}).status==Status::bad_operands);
    REQUIRE(c.encode("split",std::array<std::uint64_t,3>{1,10,3}).status==Status::bad_operands);
    REQUIRE(c.encode("split",std::array<std::uint64_t,3>{2,9,3}).status==Status::bad_operands);
    REQUIRE(c.encode("split",std::array<std::uint64_t,3>{2,10,1}).status==Status::bad_operands);
    REQUIRE(c.encode("split",std::array<std::uint64_t,1>{2}).status==Status::bad_operands);
    REQUIRE(c.encode("unknown",{}).status==Status::not_found);
    roundtrip(c,"u64field",{UINT64_MAX},{0x6a,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff});
    roundtrip(c,"scaled63",{signed_bits(std::numeric_limits<std::int64_t>::min())},
              {0x6b,0,0,0,0,0,0,0,0x40});
    REQUIRE(c.encode("scaled63",std::array<std::uint64_t,1>{1}).status==Status::bad_operands);

    auto d=c.decode(Bytes{0x93,0x00,0x31,0x00});
    REQUIRE(d);
    d.operands[2]=4;
    REQUIRE(c.encode_exact(d).status==Status::bad_operands);
    d=c.decode(Bytes{0x93,0x00,0x31,0x00});
    d.original[2]=0x41;
    REQUIRE(c.encode_exact(d).status==Status::bad_operands);
    d=c.decode(Bytes{0x93,0x00,0x31,0x00});
    d.original.push_back(0);
    REQUIRE(c.encode_exact(d).status==Status::bad_operands);
    d=c.decode(Bytes{0x93,0x00,0x31,0x00});
    d.form_id="addi-alias";
    REQUIRE(c.encode_exact(d).status==Status::bad_operands);

    std::array<Binding,3> bindings={Symbol{"target",17},std::uint64_t{10},std::uint64_t{3}};
    auto e=c.encode_symbolic("split",bindings);
    REQUIRE(e.status==Status::ok);
    REQUIRE(e.bytes==Bytes({0x66,0xa0,0x00}));
    REQUIRE(e.fixups.size()==1);
    auto& fix=e.fixups.front();
    REQUIRE(fix.symbol=="target");
    REQUIRE(fix.addend==17 && fix.pc_bias==4 && fix.pc_relative && fix.use_instruction_end);
    REQUIRE(fix.kind=="PCREL_SPLIT" && fix.operand=="target");
    REQUIRE(fix.width==12 && fix.is_signed && fix.scale==2 && fix.slices==displacement.slices);
    bindings[0]=Symbol{"",0};
    REQUIRE(c.encode_symbolic("split",bindings).status==Status::bad_operands);
    bindings[0]=std::uint64_t{2};bindings[1]=Symbol{"impossible",0};
    REQUIRE(c.encode_symbolic("split",bindings).status==Status::bad_operands);
    auto zero_rejected=c.encode_symbolic("nonzero-fixup",std::array<Binding,1>{Symbol{"foo",0}});
    REQUIRE(zero_rejected.status==Status::bad_operands);
    REQUIRE(zero_rejected.bytes.empty() && zero_rejected.fixups.empty());

    auto big=p;
    big.byte_order=ByteOrder::big;
    Codec c_big(big);
    roundtrip(c_big,"split",{signed_bits(-2),10,3},{0x66,0xaf,0xff});

    auto ppc=basic("powerpc-demo");
    ppc.byte_order=ByteOrder::big;
    auto ppc_addi=fixed("ppc.addi",{0x38,0,0,0},"addi");
    ppc_addi.mask={0xfc,0,0,0};
    ppc_addi.operands={bits("rt",5,false,{{0,2,3},{13,3,0}}),
                       bits("ra",5,false,{{8,5,0}}),
                       bits("imm",16,true,{{16,8,8},{24,8,0}})};
    ppc.forms.push_back(ppc_addi);
    Codec ppc_codec(ppc);
    // Big endian 0x3864ffff, with RT split across the first two bytes.
    roundtrip(ppc_codec,"ppc.addi",{3,4,signed_bits(-1)},{0x38,0x64,0xff,0xff});
}
void tail_fields() {
    auto p=basic("tails");
    for(unsigned i:{1u,7u,8u,16u,32u,63u,64u}) {
        auto u=fixed("u"+std::to_string(i),{0xf0,static_cast<std::uint8_t>(i)});
        u.operands.push_back(leb("uimm",i,false));
        p.forms.push_back(u);
        auto s=fixed("s"+std::to_string(i),{0xf1,static_cast<std::uint8_t>(i)});
        s.operands.push_back(leb("simm",i,true));
        p.forms.push_back(s);
    }
    auto pair=fixed("pair",{0xf2,0x00});
    pair.mask={0xff,0xf0};
    pair.operands={leb("first",64,false),bits("small",4,false,{{8,4,0}}),leb("last",64,true)};
    pair.operands[1].allowed={3};
    p.forms.push_back(pair);
    checked_profile(p);
    Codec c(p);
    roundtrip(c,"u64",{std::numeric_limits<std::uint64_t>::max()},
              {0xf0,64,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x01});
    roundtrip(c,"s64",{signed_bits(std::numeric_limits<std::int64_t>::min())},
              {0xf1,64,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x7f});
    roundtrip(c,"s64",{signed_bits(std::numeric_limits<std::int64_t>::max())},
              {0xf1,64,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x00});
    roundtrip(c,"s1",{signed_bits(-1)},{0xf1,1,0x7f});
    roundtrip(c,"s1",{0},{0xf1,1,0});
    roundtrip(c,"s8",{signed_bits(-128)},{0xf1,8,0x80,0x7f});
    roundtrip(c,"s8",{127},{0xf1,8,0xff,0});
    roundtrip(c,"u8",{255},{0xf0,8,0xff,1});
    roundtrip(c,"pair",{128,3,signed_bits(-129)},{0xf2,3,0x80,1,0xff,0x7e});
    REQUIRE(c.decode(Bytes{0xf2,4}).status==Status::reserved); // reject fixed field before missing tail
    REQUIRE(c.decode(Bytes{0xf0,8,0x80}).status==Status::need_more);
    REQUIRE(c.decode(Bytes{0xf0,8,0x80}).required==4);
    REQUIRE(c.decode(Bytes{0xf0,8,0x80,0}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0xf0,8,0xff,0x02}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0xf0,8,0x80,0x80}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0xf1,8,0xff,0x7f}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0xf1,8,0x80,0x01}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0xf1,1,0x01}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0xf0,1,0x02}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0xf0,64,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x02}).status==Status::reserved);
    REQUIRE(c.decode(Bytes{0xf1,64,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x01}).status==Status::reserved);
    std::mt19937_64 random(0xbadc0ffeeULL);
    for(unsigned width:{1u,7u,8u,16u,32u,63u,64u}) {
        const auto mask=width==64 ? UINT64_MAX : (std::uint64_t{1}<<width)-1;
        for(unsigned n=0;n<1000;++n) {
            auto raw=random()&mask;
            roundtrip(c,"u"+std::to_string(width),{raw});
            auto signed_value=raw;
            if(width<64 && ((raw>>(width-1))&1))signed_value|=~mask;
            roundtrip(c,"s"+std::to_string(width),{signed_value});
        }
    }
}

void padded_tail_fields() {
    auto p=basic("padded");
    for(unsigned width=1;width<=64;++width) {
        for(bool sign:{false,true}) {
            auto f=fixed(std::string(sign?"s":"u")+std::to_string(width),
                         {static_cast<std::uint8_t>(width),static_cast<std::uint8_t>(sign)});
            auto op=leb("value",width,sign);
            op.leb_policy=LebPolicy::padded; f.operands={op};
            p.forms.push_back(f);
        }
    }
    Codec codec(p);
    std::mt19937_64 random(0xfabc1245);
    for(const auto& f:p.forms) {
        auto width=f.operands[0].width;
        auto sign=f.operands[0].is_signed;
        auto mask=width==64 ? UINT64_MAX : (std::uint64_t{1}<<width)-1;
        for(unsigned n=0;n<128;++n) {
            auto raw=(n<4?std::array<std::uint64_t,4>{0,1,mask,mask>>1}[n]:random())&mask;
            auto logical=sign && (raw>>(width-1)) ? raw|~mask : raw;
            auto canonical=codec.encode(f.id,std::array{logical});
            REQUIRE(canonical);
            auto wire=canonical.bytes;
            auto padding=sign && (logical>>63) ? 0x7f : 0;
            while(wire.size()<=2+(width+6u)/7u) {
                auto source=wire;
                source.insert(source.end(),{0xff,0xff});
                auto d=codec.decode(source);
                REQUIRE(d && d.operands==std::vector<std::uint64_t>{logical});
                REQUIRE(d.original==wire && d.consumed==wire.size() && d.lookahead.empty());
                REQUIRE(codec.encode_exact(d).bytes==wire);
                REQUIRE(codec.encode(f.id,d.operands).bytes==canonical.bytes);
                auto truncated=wire; truncated.pop_back();
                REQUIRE(codec.decode(truncated).status==Status::need_more);
                wire.back()|=0x80;
                wire.push_back(static_cast<std::uint8_t>(padding));
            }
            auto d=codec.decode(wire);
            REQUIRE(d.status==Status::reserved && d.consumed==0 && d.original.empty());
        }
    }
    // Every two-byte u8/s8 terminal payload: only valid extension bits
    // are accepted, independently of whether the value is shortest.
    for(unsigned terminal=0;terminal<256;++terminal) {
        for(unsigned first=128;first<256;++first) {
            Bytes u{8,0,static_cast<std::uint8_t>(first),static_cast<std::uint8_t>(terminal)};
            Bytes s=u;s[1]=1;
            const auto ud=codec.decode(u),sd=codec.decode(s);
            REQUIRE(ud.status==(terminal<=1?Status::ok:Status::reserved));
            REQUIRE(sd.status==((terminal==0 || terminal==127)?Status::ok:Status::reserved));
            if(ud)REQUIRE(ud.operands.front()==((first&127)|(terminal<<7)));
            if(sd)REQUIRE(sd.operands.front()==(terminal?((std::uint64_t(first&127)|128)|~std::uint64_t(255)):first&127));
        }
    }
}

void classified_lengths() {
    auto p=basic("lengths");
    p.max_bytes=4;
    p.features={{"compressed",{},{}}};
    p.length_rules={{{0,0},{3,0},2},{{1,0},{3,0},2},{{2,0},{3,0},2},
                    {{3,0},{31,0},4},{{31,0},{127,0},6},{{127,0},{127,0},0}};
    auto short_form=fixed("short",{1,0});
    short_form.requires_features={"compressed"};
    auto long_form=fixed("long",{3,0,0,0});
    p.forms={short_form,long_form};
    Codec base(p);
    REQUIRE(base.decode(Bytes{}).required==2);
    REQUIRE(base.decode(Bytes{3}).required==2);
    auto incomplete=base.decode(Bytes{3,5});
    REQUIRE(incomplete.status==Status::need_more && incomplete.required==4 && !incomplete.consumed);
    REQUIRE(base.decode(Bytes{3,0,0}).required==4);
    REQUIRE(base.decode(Bytes{3,5,0,0}).status==Status::unsupported);
    REQUIRE(base.decode(Bytes{31,0}).status==Status::unsupported);
    REQUIRE(base.decode(Bytes{127,0}).status==Status::unsupported);
    REQUIRE(base.decode(Bytes{7,0}).status==Status::invalid);
    REQUIRE(base.decode(Bytes{1}).status==Status::need_more);
    REQUIRE(base.decode(Bytes{1,0,3,0,0,0}).status==Status::unsupported);
    roundtrip(base,"long",{},{3,0,0,0});
    Context cfg; cfg.features={"compressed"};
    Codec active(p,cfg);
    roundtrip(active,"short",{},{1,0});
    auto bad=p; bad.length_rules.push_back(bad.length_rules.front());
    REQUIRE(!validate(bad).ok());
    bad=p;bad.length_rules[0].mask.pop_back(); REQUIRE(!validate(bad).ok());
    bad=p;bad.length_rules[1].length=3; REQUIRE(!validate(bad).ok());
    bad=p;bad.forms[0].operands={leb("tail",8,false)}; REQUIRE(!validate(bad).ok());
    bad=p;bad.forms[0].fixed[0]=7; REQUIRE(!validate(bad).ok());
}

void contexts_and_priorities() {
    auto p=basic("priority");
    p.features={{"long",{},{}},{"optional",{},{}},{"feature",{"optional"},{}}};
    auto short_form=fixed("short",{0x77});
    p.forms.push_back(short_form);
    auto long_form=fixed("long",{0x77,0x01});
    long_form.priority=1;
    long_form.requires_features={"long"};
    p.forms.push_back(long_form);
    auto opaque=fixed("opaque",{0x77,0x02});
    opaque.priority=2;
    opaque.requires_features={"optional"};
    opaque.availability=Availability::external;
    opaque.external_codec="vendor";
    opaque.unavailable_reason="provider required";
    p.forms.push_back(opaque);
    auto unavailable=fixed("unavailable",{0x78});
    unavailable.availability=Availability::metadata_only;
    unavailable.unavailable_reason="not implemented";
    p.forms.push_back(unavailable);
    auto gated=fixed("gated",{0x79});
    gated.requires_features={"optional"};
    p.forms.push_back(gated);

    auto rank0=fixed("rank0",{0x71},"ranked");
    rank0.canonical_rank=0;
    auto rank1=fixed("rank1",{0x72},"ranked");
    rank1.canonical_rank=1;
    p.forms.push_back(rank1); // deliberately reversed source order
    p.forms.push_back(rank0);
    auto tie0=fixed("tie0",{0x73},"tied");
    auto tie1=fixed("tie1",{0x74},"tied");
    p.forms.push_back(tie0);p.forms.push_back(tie1);

    checked_profile(p);
    Codec base(p);
    roundtrip(base,"short",{},Bytes{0x77});
    REQUIRE(base.decode(Bytes{0x77,1}).form_id=="short");
    REQUIRE(base.decode(Bytes{0x78}).status==Status::unsupported);
    REQUIRE(base.decode(Bytes{0x79}).status==Status::unsupported);
    REQUIRE(base.encode("gated",{}).status==Status::unsupported);
    REQUIRE(base.encode_mnemonic("ranked",{}).form_id=="rank0");
    REQUIRE(base.encode_mnemonic("tied",{}).status==Status::ambiguous);
    REQUIRE(base.encode_mnemonic("absent",{}).status==Status::not_found);

    Context cfg;cfg.features={"long","feature"};
    Codec active(p,cfg);
    REQUIRE(active.decode(Bytes{0x77}).status==Status::need_more);
    REQUIRE(active.decode(Bytes{0x77,1}).form_id=="long");
    REQUIRE(active.decode(Bytes{0x77,2}).status==Status::unsupported);
    auto short_decoded=active.decode(Bytes{0x77,3,4});
    REQUIRE(short_decoded.form_id=="short");
    REQUIRE(short_decoded.consumed==1 && short_decoded.original==Bytes({0x77}));
    REQUIRE(short_decoded.lookahead==Bytes({3})); // byte 4 was not inspected
    REQUIRE(active.encode_exact(short_decoded).bytes==Bytes({0x77}));
    auto no_lookahead=short_decoded;
    no_lookahead.lookahead.clear();
    REQUIRE(active.encode_exact(no_lookahead).status==Status::bad_operands);
    auto tampered=short_decoded;
    tampered.lookahead[0]=1; // now selects the higher-priority long form
    REQUIRE(active.encode_exact(tampered).status==Status::bad_operands);
    tampered=short_decoded;
    tampered.lookahead.push_back(4); // extraneous, unexamined evidence
    REQUIRE(active.encode_exact(tampered).status==Status::bad_operands);
    tampered=short_decoded;
    tampered.lookahead.resize(p.max_bytes,0);
    REQUIRE(active.encode_exact(tampered).status==Status::bad_operands);
    REQUIRE(base.decode(Bytes{0x77,3,4}).lookahead.empty());
    REQUIRE(active.encode("short",{}).status==Status::ambiguous);
    roundtrip(active,"long",{},Bytes{0x77,1});
    roundtrip(active,"gated",{},Bytes{0x79});
    REQUIRE(active.encode("opaque",{}).status==Status::unsupported);

    // Validate overlap and context restrictions at construction, not
    // after untrusted malformed data has reached the codec.
    auto bad=p;
    bad.forms.push_back(fixed("collision",{0x71}));
    bool threw=false;
    try{Codec reject(bad);(void)reject;}catch(const std::invalid_argument&){threw=true;}
    REQUIRE(threw);
    threw=false;
    try{Context invalid;invalid.features={"unlisted"};Codec reject(p,invalid);(void)reject;}
    catch(const std::invalid_argument&){threw=true;}
    REQUIRE(threw);
}

void disjoint_streaming_forms() {
    auto p=basic("disjoint-streaming");
    auto short_form=fixed("short",{0x70});
    short_form.mask={0xf0};
    auto selector=bits("selector",4,false,{{0,4,0}});
    selector.allowed={1};
    short_form.operands={selector};

    auto long_form=fixed("long",{0x70,0xfc,0x55});
    long_form.mask={0xf0,0xff,0xff};
    selector.allowed={2};
    long_form.operands={selector};
    p.forms={short_form,long_form};
    Codec disjoint(p);
    roundtrip(disjoint,"short",{1},{0x71});
    REQUIRE(disjoint.decode(Bytes{0x72}).status==Status::need_more);
    REQUIRE(disjoint.decode(Bytes{0x72,0xfc}).status==Status::need_more);
    roundtrip(disjoint,"long",{2},{0x72,0xfc,0x55});
    REQUIRE(disjoint.decode(Bytes{0x73,0xfc,0x55}).status==Status::reserved);

    // The higher-priority selector spans multiple bytes. Its final bit
    // rules it out before the last byte of the longer form is available.
    p.forms[1].priority=1;
    p.forms[1].mask[1]=0xfe;
    auto& longer_selector=p.forms[1].operands[0];
    longer_selector.width=5;
    longer_selector.slices.push_back({8,1,4});
    longer_selector.allowed={17};
    Codec prioritized(p);
    REQUIRE(prioritized.decode(Bytes{0x71}).status==Status::need_more);
    auto shorter=prioritized.decode(Bytes{0x71,0xfc});
    REQUIRE(shorter.status==Status::ok && shorter.form_id=="short");
    REQUIRE(shorter.lookahead==Bytes({0xfc}));
    REQUIRE(prioritized.encode_exact(shorter).bytes==Bytes({0x71}));
    REQUIRE(prioritized.decode(Bytes{0x71,0xfd}).status==Status::need_more);
    roundtrip(prioritized,"long",{17},{0x71,0xfd,0x55});
}
} // namespace

int main() {
    fixed_fields();
    tail_fields();
    padded_tail_fields();
    classified_lengths();
    contexts_and_priorities();
    disjoint_streaming_forms();
    std::cout << "EDIR codec regression: fixed/mixed fields, canonical and padded 64-bit LEB, length classifiers, aliases, priority, opaque forms, and symbolic fixups passed\n";
}
