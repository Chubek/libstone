#include <shiba30/advanced_repair.hpp>
#include <cassert>
using namespace shiba30::advanced_repair;

int main(){
    const scope site{"test.c","E", "x+0",0,3,7};
    sh_repair_request request{"test.c","E","bad expression","x+0",3,0,3,7,1};
    expression_provider provider;
    provider.site=site;
    provider.task.variables={{"x",fr::ScalarType::Integer}};
    provider.task.examples={{{std::int64_t(2)},std::int64_t(3)},{{std::int64_t(4)},std::int64_t(5)}};
    provider.task.operators={firestone::ir::Opcode::Add};
    provider.task.maximum_nodes=3;
    auto selected=provider.choose(&request,16);
    assert(selected.candidate && selected.candidate->nodes==3);
    std::string replacement;
    auto emit=[](void* data,const sh_repair_proposal* p){
        assert(p->count==1 && p->applicability==SH_REPAIR_MAYBE_INCORRECT);
        auto& text=*static_cast<std::string*>(data);
        text.assign(p->edits[0].replacement,p->edits[0].replacement_size);
        return 1;
    };
    assert(expression_provider::provide(&provider,&request,16,emit,&replacement));
    assert(!replacement.empty());
    request.revision=8;
    replacement.clear();
    assert(expression_provider::provide(&provider,&request,16,emit,&replacement)&&replacement.empty());
    request.revision=7;

    // An existing smallest-cost sample match must not hide a larger edit.
    expression_provider unchanged;
    unchanged.site={"test.c","E","x",0,1,7};
    unchanged.task.variables={{"x",fr::ScalarType::Integer}};
    unchanged.task.examples={{{std::int64_t(2)},std::int64_t(2)},
                             {{std::int64_t(4)},std::int64_t(4)}};
    unchanged.task.operators={firestone::ir::Opcode::Add};
    unchanged.task.maximum_nodes=3;
    sh_repair_request original{"test.c","E","message","x",1,0,1,7,1};
    auto alternative=unchanged.choose(&original,16);
    assert(alternative.candidate && alternative.candidate->text!="x");
    assert(alternative.candidate->nodes==3);
    assert(!unchanged.choose(&original,0).candidate);
    original.has_span=0;
    assert(!unchanged.choose(&original,16).candidate);
    original.has_span=1;
    original.size=0;
    assert(!unchanged.choose(&original,16).candidate);
    original.size=1;
    original.source=nullptr;
    assert(!unchanged.choose(&original,16).candidate);
    assert(!expression_provider::provide(nullptr,&request,16,emit,&replacement));
    assert(!expression_provider::provide(&provider,&request,16,nullptr,&replacement));
    expression_provider invalid=provider;
    invalid.task.examples.clear();
    assert(!expression_provider::provide(&invalid,&request,16,emit,&replacement));

    certificate_validator validator;
    validator.site=site;
    // Example host lowering confined to a recognized literal; the independent
    // goal depends on the preview and is not supplied by the certificate.
    validator.derive=[&](std::string_view preview)->std::optional<certificate_obligation>{
        if(preview!="1")return {};
        proof::Judgment goal{{},proof::equal(proof::Term::number(1),proof::Term::number(1))};
        return certificate_obligation{goal,proof::certificate(validator.theory,
            {{proof::Rule::Refl,{}, {proof::Term::number(1)}}},0,goal)};
    };
    assert(validator.check(&request,"1")==SH_REPAIR_PASS);
    assert(validator.check(&request,"2")==SH_REPAIR_UNKNOWN);
    assert(certificate_validator::validate(&validator,&request,nullptr,0)==SH_REPAIR_UNKNOWN);
    request.revision=8;
    assert(validator.check(&request,"1")==SH_REPAIR_UNKNOWN);
    request.revision=7;
    validator.limits.steps=0;
    assert(validator.check(&request,"1")==SH_REPAIR_UNKNOWN);
    validator.limits={};
    validator.derive=[&](std::string_view)->std::optional<certificate_obligation>{
        proof::Judgment goal{{},proof::Term::truth(false)};
        proof::Judgment unrelated{{},proof::Term::truth(true)};
        return certificate_obligation{goal,proof::certificate(validator.theory,
            {{proof::Rule::Truth}},0,unrelated)};
    };
    assert(validator.check(&request,"1")==SH_REPAIR_UNKNOWN);
    validator.derive=[&](std::string_view)->std::optional<certificate_obligation>{
        proof::Judgment goal{{proof::Term::truth(true)},proof::Term::truth(true)};
        return certificate_obligation{goal,proof::certificate(validator.theory,
            {{proof::Rule::Truth}},0,goal)};
    };
    assert(validator.check(&request,"1")==SH_REPAIR_UNKNOWN);
    validator.derive=[](std::string_view)->std::optional<certificate_obligation>{
        throw std::runtime_error("lowering failed");
    };
    assert(certificate_validator::validate(&validator,&request,"1",1)==SH_REPAIR_UNKNOWN);
}
