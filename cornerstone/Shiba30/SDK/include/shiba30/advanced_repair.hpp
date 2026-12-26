#pragma once
// Optional C++20 SDK; add the Firestone tree and its dependencies to include paths.
#include <shiba30/repair_engine.hpp>
#include <librepair/ExpressionRepair.hpp>
#include <libsynth/ProgramRepair.hpp>
#include <libproof/CertificateChecker.hpp>
#include <cstring>

namespace shiba30::advanced_repair {
namespace fr = ::firestone::repair;
namespace synth = ::libstone::firestone::synth;
namespace proof = ::Firestone::proof;

// Exact snapshot and diagnostic identity; no inference of human intent or
// permission to apply a repair is made from the diagnostic itself.
struct scope {
    string file, code, source;
    size_t begin=0, end=0;
    uint64_t revision=0;
    bool matches(const sh_repair_request* r) const {
        return r && r->has_span && r->file && r->code && r->source &&
            file==r->file && code==r->code && revision==r->revision &&
            begin==r->begin && end==r->end && begin<=end && end<=source.size() &&
            source==string_view(r->source,r->size);
    }
};

// The caller declares the exact typed pure expression task and independent
// examples. Firestone search models checked signed i64, not full ISO C.
struct expression_provider {
    scope site;
    fr::ExpressionTask task;
    fr::SearchLimits limits{};
    synth::Budget selection_budget=synth::Budget::bounded(64,64,100,10000,0);
    using outcome_type=synth::Outcome<fr::Expression>;
    outcome_type choose(const sh_repair_request* r,size_t remaining) const {
        if(!site.matches(r)||!remaining) return {};
        auto old=string_view(site.source).substr(site.begin,site.end-site.begin);
        // Exclude the original during enumeration, not only during selection:
        // the search stops at the first cost level containing a match.
        auto report=fr::detail::search_expressions(task,fr::provider_limits(limits,remaining),old);
        std::vector<fr::Scalar> expected;
        for(const auto& sample:task.examples) expected.push_back(sample.expected);
        auto result=synth::repair::first(fr::Expression{},std::span<const fr::Expression>(report.results),
            [&](const fr::Expression&,const fr::Expression& e)->std::optional<fr::Expression>{if(e.text==old)return {};return e;},
            [&](const fr::Expression& e){return e.observations==expected ?
                synth::Verification::Accepted:synth::Verification::Refuted;},
            [](const fr::Expression& e){return e.nodes;},selection_budget,
            [](const fr::Expression& e){return std::hash<string>{}(e.text);},
            [](const fr::Expression& a,const fr::Expression& b){return a.text==b.text;});
        if(report.status==fr::SearchStatus::Limit &&
           (result.status==synth::SearchStatus::Found ||
            result.status==synth::SearchStatus::Exhausted ||
            result.status==synth::SearchStatus::Limit)) {
            result.status=synth::SearchStatus::Limit;
            result.diagnostic="expression enumeration bound reached; no global minimum claimed";
        }
        return result;
    }
    static int provide(void* user,const sh_repair_request* request,size_t remaining,
                       sh_repair_emit emit,void* emitter) noexcept {
        try {
            if(!user||!emit)return 0;
            auto& self=*static_cast<expression_provider*>(user);
            auto result=self.choose(request,remaining);
            if(!result.candidate)return 1;
            const auto& e=*result.candidate;
            const string why="Finite example-directed expression candidate; checked i64/Boolean sample semantics only";
            sh_repair_edit edit{self.site.begin,self.site.end,e.text.data(),e.text.size()};
            sh_repair_proposal proposal{"firestone-expression",why.c_str(),&edit,1,e.nodes,SH_REPAIR_MAYBE_INCORRECT};
            return emit(emitter,&proposal);
        } catch(...) {return 0;}
    }
    void install(repair_engine& engine) {engine.provider("firestone-expression",&provide,this);}
};

// The trusted frontend adapter must independently lower the *actual* edited
// snapshot and derive its expected judgment under the designated theory.
// A certificate for a different judgment or an open assumption cannot pass.
struct certificate_obligation {
    proof::Judgment expected;
    proof::Certificate certificate;
};
struct certificate_validator {
    scope site;
    proof::Theory theory;
    proof::Limits limits{};
    using lowering=std::function<std::optional<certificate_obligation>(string_view)>;
    lowering derive;
    sh_repair_verdict check(const sh_repair_request* r,string_view preview) const {
        if(!site.matches(r)||!derive)return SH_REPAIR_UNKNOWN;
        auto obligation=derive(preview);
        if(!obligation||!obligation->expected.assumptions.empty()||
           obligation->certificate.claim!=obligation->expected) return SH_REPAIR_UNKNOWN;
        proof::Policy policy; // axiom-free
        auto result=proof::CertificateChecker{}.check(theory,obligation->certificate,policy,limits);
        if(!result||result.diagnostic.status!=proof::Status::Checked||
           result.theorem->judgment()!=obligation->expected) return SH_REPAIR_UNKNOWN;
        return SH_REPAIR_PASS;
    }
    static sh_repair_verdict validate(void* user,const sh_repair_request* request,
                                  const char* preview,size_t size) noexcept {
        try {
            if(!user||!preview)return SH_REPAIR_UNKNOWN;
            return static_cast<certificate_validator*>(user)->check(request,string_view(preview,size));
        } catch(...) {return SH_REPAIR_UNKNOWN;}
    }
    void install(repair_engine& engine) {engine.validator("firestone-certificate",&validate,this);}
};
}
