#pragma once
#include <shiba30/sdk.hpp>
#include <shiba30_repair.h>

namespace shiba30 {
struct repair_edit { size_t begin, end; string replacement; };
struct repair_evidence { string name, explanation; sh_repair_verdict verdict; };
struct repair_candidate {
    string id, provider, explanation;
    sh_repair_state state;
    sh_repair_applicability applicability;
    size_t cost;
    std::vector<repair_edit> edits;
    std::vector<repair_evidence> evidence;
};
struct repair_result {
    std::vector<repair_candidate> candidates;
    std::vector<std::pair<string,string>> provider_issues;
    sh_repair_summary summary{};
};
// Non-owning facade. The session owns callbacks and report lifetimes; all
// returned records are copied. C callback user pointers remain borrowed.
class repair_engine {
    sh_context *context_;
public:
    explicit repair_engine(session &owner):context_(owner.native()){}
    explicit repair_engine(sh_context *context):context_(context){
        if(!context_)throw error("missing repair context");
    }
    void provider(const string &name,sh_repair_provider fn,void *user=nullptr) {
        detail::check(context_,sh_repair_add_provider(context_,name.c_str(),fn,user),"repair provider registration failed");
    }
    void validator(const string &name,sh_repair_validator fn,void *user=nullptr) {
        detail::check(context_,sh_repair_add_validator(context_,name.c_str(),fn,user),"repair validator registration failed");
    }
    repair_result generate(size_t diagnostic,const sh_repair_limits *limits=nullptr) {
        repair_result report;
        detail::check(context_,sh_repair_generate(context_,diagnostic,limits,&report.summary),"repair generation failed");
        for(size_t i=0;i<report.summary.candidates;++i){
            sh_repair_view raw{};
            detail::check(context_,sh_repair_get(context_,i,&raw));
            repair_candidate candidate{raw.id,raw.provider,raw.explanation,
                raw.state,raw.applicability,raw.cost,{},{}};
            for(size_t j=0;j<raw.edit_count;++j){
                sh_repair_edit edit{};detail::check(context_,sh_repair_edit_at(context_,i,j,&edit));
                candidate.edits.push_back({edit.begin,edit.end,string(edit.replacement,edit.replacement_size)});
            }
            for(size_t j=0;j<raw.validation_count;++j){
                sh_repair_evidence evidence{};detail::check(context_,sh_repair_evidence_at(context_,i,j,&evidence));
                candidate.evidence.push_back({evidence.name,evidence.explanation,evidence.verdict});
            }
            report.candidates.push_back(std::move(candidate));
        }
        for(size_t i=0;i<report.summary.provider_issues;++i){
            const char *name=nullptr,*message=nullptr;
            detail::check(context_,sh_repair_issue_at(context_,i,&name,&message));
            report.provider_issues.emplace_back(name,message);
        }
        return report;
    }
    string preview(size_t index){
        size_t size=0;const char *bytes=sh_repair_preview(context_,index,&size);
        if(!bytes)throw error("repair preview unavailable or stale");
        return string(bytes,size);
    }
};
}
