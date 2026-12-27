#include <edir/serialization.hpp>
#include <edir/verify.hpp>
#include <charconv>
#include <iostream>
#include <stdexcept>
namespace {
std::size_t positive(std::string_view text) {
    std::size_t n{};
    auto [end,ec]=std::from_chars(text.data(),text.data()+text.size(),n);
    if(ec!=std::errc{}||end!=text.data()+text.size()||!n)
        throw std::invalid_argument("expected positive integer budget");
    return n;
}
int code(edir::Verdict verdict) {
    switch(verdict){case edir::Verdict::verified:return 0;case edir::Verdict::refuted:return 1;default:return 2;}
}
void witness(const std::optional<edir::Counterexample>& e) {
    if(!e)return;
    std::cout<<"  witness: "<<e->reason<<" ["<<edir::status_name(e->observed)<<"]";
    for(auto operand:e->operands)std::cout<<" "<<operand;
    if(!e->bytes.empty()){
        static constexpr char hex[]="0123456789abcdef";
        std::cout<<" bytes=";
        for(auto byte:e->bytes)std::cout<<hex[byte>>4]<<hex[byte&15];
    }
    std::cout<<'\n';
}
void finding(const edir::FormFinding& f) {
    std::cout<<f.form_id<<": "<<edir::verdict_name(f.verdict)<<" ("<<f.cases
             <<" cases, "<<f.operand_checks<<" operand checks; "
             <<(f.exhaustive?"exhaustive":"bounded")<<") "<<f.reason<<'\n';
    witness(f.counterexample);
}
}
int main(int argc,char** argv){
    try{
        if(argc<2||std::string_view(argv[1])=="--help"){
            std::cout<<"usage: edir-verify PROFILE [--form ID|--overlap|--all-contexts] [--cases N] [--pairs N] [--contexts N] [--context-attempts N]\n"
                     <<"       [--mode NAME] [--feature NAME] [--no-default-features]\n"
                     <<"exit: 0=verified, 1=refuted, 2=unknown, 3=error\n";
            return argc<2?3:0;
        }
        auto p=edir::load_profile(argv[1]);edir::Context context;edir::VerificationBudget budget;
        bool overlap=false,all_contexts=false;std::string form;
        for(int i=2;i<argc;++i){
            std::string_view arg=argv[i];
            auto next=[&](){if(++i>=argc)throw std::invalid_argument("missing option argument");return std::string(argv[i]);};
            if(arg=="--form")form=next();
            else if(arg=="--overlap")overlap=true;
            else if(arg=="--all-contexts")all_contexts=true;
            else if(arg=="--contexts")budget.max_contexts=positive(next());
            else if(arg=="--context-attempts")budget.max_context_attempts=positive(next());
            else if(arg=="--cases"){budget.max_cases_per_form=positive(next());budget.max_total_cases=budget.max_cases_per_form;}
            else if(arg=="--pairs")budget.max_pairs=positive(next());
            else if(arg=="--mode")context.mode=next();
            else if(arg=="--feature")context.features.push_back(next());
            else if(arg=="--no-default-features")context.use_defaults=false;
            else throw std::invalid_argument("unknown option: "+std::string(arg));
        }
        if(all_contexts){
            if(overlap||!form.empty()||!context.mode.empty()||!context.features.empty()||!context.use_defaults)
                throw std::invalid_argument("all-contexts does not take form, overlap or context filters");
            auto report=edir::verify_profile(p,budget);
            for(const auto& r:report.contexts){
                std::cout<<"context mode="<<r.context.mode<<" features=";
                for(const auto& feature:r.context.features)std::cout<<feature<<',';
                std::cout<<" "<<edir::verdict_name(r.verdict)<<'\n';
                for(const auto& f:r.forms)if(f.active)finding(f);
            }
            std::cout<<"all-context roundtrip: "<<edir::verdict_name(report.verdict)<<" ("<<report.contexts.size()
                     <<" contexts, "<<report.attempts<<" subset/mode attempts, "<<report.cases<<" cases; "
                     <<(report.exhaustive?"exhaustive context coverage":"bounded context coverage")<<")\n";
            return code(report.verdict);
        }
        if(overlap){
            if(!form.empty()||!context.mode.empty()||!context.features.empty()||!context.use_defaults)
                throw std::invalid_argument("profile-wide overlap checks do not take form or context filters");
            auto report=edir::verify_overlaps(p,budget);
            for(const auto& f:report.pairs){
                std::cout<<f.form_id<<" <> "<<f.other_form_id<<": "<<edir::verdict_name(f.verdict)
                         <<": "<<f.reason<<'\n';witness(f.counterexample);
            }
            std::cout<<"disjointness: "<<edir::verdict_name(report.verdict)<<" ("
                     <<report.pairs.size()<<" pairs, "<<report.candidates<<" candidate checks)\n";
            return code(report.verdict);
        }
        edir::Codec codec(std::move(p),std::move(context));
        if(!form.empty()){auto result=edir::verify_form(codec,form,budget);finding(result);return code(result.verdict);}
        auto report=edir::verify_roundtrip(codec,budget);
        for(const auto& result:report.forms)finding(result);
        std::cout<<"roundtrip: "<<edir::verdict_name(report.verdict)<<" ("<<report.cases<<" cases)\n";
        return code(report.verdict);
    }catch(const std::exception& e){std::cerr<<"edir-verify: "<<e.what()<<'\n';return 3;}
}
