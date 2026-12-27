#include <edir/verify.hpp>
#include <iostream>
#include <stdexcept>
#include <limits>

namespace {
using namespace edir;
constexpr auto UMAX=std::numeric_limits<std::uint64_t>::max();
constexpr auto SMIN=std::uint64_t{1}<<63;
constexpr auto SMAX=SMIN-1;
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
Form instruction(std::string id,Bytes fixed,Bytes mask) {
    Form f;f.id=id;f.mnemonic=id;f.fixed=std::move(fixed);f.mask=std::move(mask);return f;
}
Operand field(std::string name,unsigned width,unsigned bit,bool sign=false,std::uint64_t scale=1) {
    Operand o;o.name=std::move(name);o.width=static_cast<std::uint8_t>(width);o.is_signed=sign;o.scale=scale;
    o.slices={{static_cast<std::uint16_t>(bit),static_cast<std::uint8_t>(width),0}};return o;
}
Profile base_profile() {
    Profile p;p.name="verified-model";p.architecture="toy";p.byte_order=ByteOrder::big;p.max_bytes=32;
    p.modes={"base","alt"};p.default_mode="base";
    p.features={{"X",{}, {"Y"}},{"Y",{},{}},{"Z",{"X"},{}}};
    p.registers={{"r0","GPR",0,64,{}},{"r1","GPR",1,64,{}},
                 {"r2","GPR",2,64,{}},{"r3","GPR",3,64,{}}};
    return p;
}
void roundtrips(){
    auto p=base_profile();
    auto f=instruction("small",{0xa0},{0xf0});
    auto rd=field("rd",2,0);rd.kind=OperandKind::reg;rd.register_bank="GPR";
    auto immediate=field("imm",2,2,true,2);f.operands={rd,immediate};
    auto alias=f;alias.id="small-alias";alias.mnemonic="alias";alias.alias_of=f.id;alias.priority=-1;
    auto signed_leb=instruction("sleb",{0x01},{0xff});
    Operand signed_operand;signed_operand.name="value";signed_operand.width=64;
    signed_operand.is_signed=true;signed_operand.encoding=OperandEncoding::sleb;
    signed_operand.allowed={0,SMIN,SMAX,UMAX};signed_leb.operands={signed_operand};
    auto unsigned_leb=instruction("uleb",{0x02},{0xff});
    Operand unsigned_operand;unsigned_operand.name="value";unsigned_operand.width=64;
    unsigned_operand.encoding=OperandEncoding::uleb;unsigned_operand.allowed={0,UMAX,127,128};unsigned_leb.operands={unsigned_operand};
    auto scaled=instruction("scaled",{0x03,0x0},{0xff,0x00});scaled.operands={field("value",8,8,true,SMIN)};
    auto implicit=instruction("implicit",{0x04},{0xff});Operand constant;constant.name="implicit-value";
    constant.width=8;constant.constant=3;implicit.operands={constant};
    auto wide=instruction("wide",{0x05,0,0,0,0,0,0,0,0},{0xff,0,0,0,0,0,0,0,0});
    wide.operands={field("value",64,8)};
    auto inactive=instruction("inactive",{0x06},{0xff});inactive.modes={"alt"};
    p.forms={f,alias,signed_leb,unsigned_leb,scaled,implicit,wide,inactive};
    auto val=validate(p);if(!val.ok())for(auto& diag:val.diagnostics)std::cerr<<diag.code<<": "<<diag.message<<"\n";
    check(val.ok(),"test profile must validate");
    Codec c(p);
    VerificationBudget budget;budget.max_cases_per_form=64;budget.max_values_per_operand=256;
    for(auto id:{"small","small-alias","sleb","uleb","scaled","implicit"}){
        auto report=verify_form(c,id,budget);
        if(report.verdict!=Verdict::verified)std::cerr<<report.form_id<<": "<<report.reason<<" ("<<verdict_name(report.verdict)<<")\n";
        check(report.verdict==Verdict::verified&&report.exhaustive&&report.cases,"finite domain verification");
    }
    auto wide_report=verify_form(c,"wide",budget);check(wide_report.verdict==Verdict::unknown&&!wide_report.exhaustive&&wide_report.cases==64,"sampled wide form cannot be verified");
    auto wide_repeat=verify_form(c,"wide",budget);check(wide_repeat.cases==wide_report.cases&&wide_repeat.reason==wide_report.reason,"deterministic report");
    auto aggregate=verify_roundtrip(c,budget);check(aggregate.verdict==Verdict::unknown&&aggregate.forms.size()==p.forms.size(),"active wide domain leaves aggregate unknown");
    check(!aggregate.forms.back().active,"inactive form excluded");
    VerificationBudget tiny;tiny.max_total_cases=1;tiny.max_total_operand_checks=4;
    auto bounded=verify_roundtrip(c,tiny);check(bounded.cases<=1&&bounded.operand_checks<=4&&bounded.verdict!=Verdict::verified,"enforced global budgets");
    auto absent=verify_form(c,"absent",budget);check(absent.verdict==Verdict::unknown,"missing form unknown");
    std::vector<GoldenCase> goldens{
        {"wire-fields","small",{2,UMAX-1},{0xae},"small"},
        {"alias","small-alias",{2,UMAX-1},{0xae},"small"},
        {"unsigned max","uleb",{UMAX},{0x02,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x01},""},
        {"signed min","sleb",{SMIN},{0x01,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x7f},""},
        {"signed max","sleb",{SMAX},{0x01,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x00},""},
        {"scaled minimum","scaled",{SMIN},{0x03,0xff},""}
    };
    auto result=verify_goldens(c,goldens);
    if(result.verdict!=Verdict::verified)for(auto& finding:result.cases)if(finding.verdict!=Verdict::verified)std::cerr<<finding.name<<": "<<finding.reason<<"\n";
    check(result.verdict==Verdict::verified,"independent golden corpus");
    goldens.front().expected[0]^=1;
    auto bad=verify_goldens(c,goldens);check(bad.verdict==Verdict::refuted&&bad.cases.front().counterexample,"false golden counterexample");
    auto alias_overlap=verify_overlap(p,f,alias,budget);
    check(alias_overlap.verdict==Verdict::refuted&&alias_overlap.declared_alias&&alias_overlap.distinct_priority,"intentional alias overlap is not disjoint");
}
void overlaps(){
    auto p=base_profile();
    auto a=instruction("a",{0xc0},{0xf0});a.operands={field("value",4,0)};a.operands[0].allowed={1};
    auto b=a;b.id="b";b.mnemonic="b";b.operands[0].allowed={2};
    VerificationBudget budget;budget.max_overlap_candidates_per_pair=16;
    auto disjoint=verify_overlap(p,a,b,budget);
    check(disjoint.verdict==Verdict::verified&&disjoint.exhaustive&&disjoint.candidates==16&&recheck_overlap_proof(p,a,b,disjoint,budget),"disjoint by operand constraints");
    auto small_budget=budget;small_budget.max_overlap_candidates_per_pair=1;
    check(!recheck_overlap_proof(p,a,b,disjoint,small_budget)&&verify_overlap(p,a,b,small_budget).verdict==Verdict::unknown,"compatible masks not proven by a sample");
    b.operands[0].allowed={1};check(!recheck_overlap_proof(p,a,b,disjoint,budget),"changed proof premise rejected");auto collision=verify_overlap(p,a,b,budget);
    check(collision.verdict==Verdict::refuted&&collision.counterexample&&collision.counterexample->bytes==Bytes{0xc1},"concrete legal overlap witness");
    b.fixed={0xd0};auto mask=verify_overlap(p,a,b,budget);
    check(mask.verdict==Verdict::verified&&mask.conflicting_wire_bit==4&&recheck_mask_conflict(a,b,*mask.conflicting_wire_bit),"mask proof certificate bit");
    check(!recheck_mask_conflict(a,b,0)&&!recheck_mask_conflict(a,b,1000),"forged mask conflict rejected");
    b=a;b.id="b";a.modes={"base"};b.modes={"alt"};
    check(verify_overlap(p,a,b,budget).verdict==Verdict::verified,"mode disjointness");
    a.modes={};b.modes={};a.requires_features={"Z"};b.requires_features={"Y"};
    check(verify_overlap(p,a,b,budget).verdict==Verdict::verified,"closure implied conflict");
    auto prefix=instruction("prefix",{0x90},{0xff});auto longer=instruction("longer",{0x90,0xcc},{0xff,0xff});
    auto length_overlap=verify_overlap(p,prefix,longer,budget);
    check(length_overlap.verdict==Verdict::refuted&&length_overlap.counterexample&&length_overlap.counterexample->bytes==Bytes({0x90,0xcc}),"mixed-length compatible prefix");
    auto multi=instruction("multibyte",Bytes(12,0),Bytes(12,0xff));auto multi2=multi;multi2.id="other";multi2.fixed[8]=0x80;
    auto large_mask=verify_overlap(p,multi,multi2,budget);check(large_mask.verdict==Verdict::verified&&large_mask.conflicting_wire_bit==71,"CCINT masks beyond 64 bits");
    auto leb=prefix;leb.id="leb";Operand tail;tail.name="tail";tail.width=8;tail.encoding=OperandEncoding::uleb;leb.operands={tail};
    auto variable=verify_overlap(p,leb,prefix,budget);
    check(variable.verdict==Verdict::refuted&&variable.counterexample&&recheck_overlap_witness(p,leb,prefix,*variable.counterexample),"variable common stream independently replayed");
    auto forged=*variable.counterexample;forged.bytes.back()=0x80;
    check(!recheck_overlap_witness(p,leb,prefix,forged),"truncated LEB evidence rejected");
    auto reserved=longer;reserved.fixed={0x90,0x04};leb.operands[0].allowed={5};
    auto separate=verify_overlap(p,leb,reserved,budget);
    check(separate.verdict==Verdict::verified&&separate.exhaustive&&recheck_overlap_proof(p,leb,reserved,separate,budget),"finite variable wire domains prove disjointness");
    auto padded=longer;padded.fixed={0x90,0x85,0};padded.mask={0xff,0xff,0xff};
    check(verify_overlap(p,leb,padded,budget).verdict==Verdict::verified,"strict LEB rejects padded-only intersection");
    leb.operands[0].leb_policy=LebPolicy::padded;
    auto padding=verify_overlap(p,leb,padded,budget);
    check(padding.verdict==Verdict::refuted&&padding.counterexample&&recheck_overlap_witness(p,leb,padded,*padding.counterexample),"padded LEB common stream found");
    auto edited=*padding.counterexample;edited.operands={6};check(!recheck_overlap_witness(p,leb,padded,edited),"forged operands rejected");
    auto split=instruction("split",{0x10,0x40},{0xfc,0xfc});
    auto split_op=field("split",4,0);split_op.slices={{0,2,2},{8,2,0}};
    split_op.allowed={9};split.operands={split_op};
    auto full=instruction("full",{0x12,0x41},{0xff,0xff});
    auto split_match=verify_overlap(p,split,full,budget);
    check(split_match.verdict==Verdict::refuted&&split_match.counterexample&&split_match.counterexample->operands==std::vector<std::uint64_t>{9},"split slices independently extracted");
    full.fixed[1]=0x42;
    auto split_no=verify_overlap(p,split,full,budget);
    check(split_no.verdict==Verdict::verified&&recheck_overlap_proof(p,split,full,split_no,budget),"split field disjointness replay");
    p.forms={a,b,prefix,longer};budget.max_pairs=1;
    check(verify_overlaps(p,budget).truncated,"pair budget enforced");
}
void profile_coverage(){
    auto p=base_profile();
    auto common=instruction("common",{0x40},{0xff});
    auto shadow=common;shadow.id="shadow";shadow.mnemonic="shadow";shadow.priority=1;shadow.modes={"alt"};shadow.requires_features={"Z"};
    p.forms={common,shadow};
    VerificationBudget b;
    auto all=verify_profile(p,b);
    // Valid resolved feature sets: {}, X, Y, X+Z; two modes.
    check(all.exhaustive&&all.attempts==16&&all.contexts.size()==8,"all resolved contexts checked once");
    check(all.verdict==Verdict::refuted,"feature-gated shadow caught outside default context");
    check(verify_roundtrip(Codec(p),b).verdict==Verdict::verified,"default context alone cannot find gated shadow");
    b.max_context_attempts=1;
    auto short_run=verify_profile(p,b);
    check(!short_run.exhaustive&&short_run.verdict==Verdict::unknown,"bounded context check cannot prove universal coverage");
}
void shadow_and_metadata(){
    auto p=base_profile();auto high=instruction("high",{0x70},{0xff});auto low=high;low.id="low";low.mnemonic="low";low.priority=-1;
    p.forms={high,low};Codec c(p);
    auto low_report=verify_form(c,"low");check(low_report.verdict==Verdict::refuted&&low_report.counterexample,"shadowed form refutes round-trip contract");
    auto absent=instruction("metadata",{},{});absent.availability=Availability::metadata_only;absent.unavailable_reason="text-only";
    p.forms={high,absent};Codec metadata(p);check(verify_roundtrip(metadata).verdict==Verdict::unknown,"active metadata is not proven");
}
}
int main(){try{roundtrips();overlaps();profile_coverage();shadow_and_metadata();std::cout<<"EDIR independent CCINT verification, counterexamples and goldens passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
