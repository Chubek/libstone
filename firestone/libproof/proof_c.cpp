#include "proof_c.h"
#include "LibProof.hpp"
#include <cstring>

using namespace Firestone::proof;
struct fsproof_result {
    fsproof_status status=FSPROOF_ERROR;
    std::string message,judgment;
    std::vector<std::string> axioms;
    std::optional<Theorem> theorem;
    std::optional<dtt::CheckedTerm> dependent;
};
static fsproof_status status(Status s) {
    switch(s){
    case Status::Checked:return FSPROOF_CHECKED;case Status::AxiomDependent:return FSPROOF_AXIOM_DEPENDENT;
    case Status::Counterexample:return FSPROOF_COUNTEREXAMPLE;case Status::Unknown:return FSPROOF_UNKNOWN;
    case Status::Incomplete:return FSPROOF_INCOMPLETE;case Status::ResourceLimit:return FSPROOF_RESOURCE_LIMIT;case Status::Error:return FSPROOF_ERROR;
    }
    return FSPROOF_ERROR;
}
static Limits convert(const fsproof_limits* l){return l?Limits{l->steps,l->nodes,l->bytes,l->depth,l->bits,l->assignments}:Limits{};}
extern "C" fsproof_limits fsproof_default_limits(void){
    Limits l;return {l.steps,l.nodes,l.bytes,l.depth,l.bits,l.assignments};
}
static fsproof_result* failure(fsproof_status s,const char* msg)noexcept{
    try{auto r=std::make_unique<fsproof_result>();r->status=s;r->message=msg;return r.release();}
    catch(...){return nullptr;}
}
extern "C" fsproof_result* fsproof_check(const char* theory,size_t theory_size,const char* cert,size_t cert_size,
                                         const char* const* axioms,size_t count,int classic,const fsproof_limits* lim){
    try{
        require(theory&&cert&&(!count||axioms),"null proof input");auto limits=convert(lim);
        bounded(count<=limits.nodes,"axiom policy limit");Policy p;p.allow_classical=classic!=0;
        for(size_t i=0;i<count;++i){
            require(axioms[i]!=nullptr,"null axiom name");
            size_t len=0;while(len<=256&&axioms[i][len])++len;
            require(len<=256,"axiom name too long");std::string name(axioms[i],len);check_name(name);p.allowed_axioms.insert(std::move(name));
        }
        auto t=deserialize_theory(std::string_view(theory,theory_size),limits);
        auto checked=check_serialized(t,std::string_view(cert,cert_size),p,limits);
        auto r=std::make_unique<fsproof_result>();r->status=status(checked.diagnostic.status);r->message=checked.diagnostic.message;
        r->theorem=std::move(checked.theorem);
        if(r->theorem){r->judgment=print(r->theorem->judgment());r->axioms.assign(r->theorem->dependencies().begin(),r->theorem->dependencies().end());}
        return r.release();
    }catch(const Error& e){return failure(status(e.status()),e.what());}
    catch(const std::bad_alloc&){return failure(FSPROOF_RESOURCE_LIMIT,"allocation failure");}
    catch(...){return failure(FSPROOF_ERROR,"native error");}
}
extern "C" fsproof_result* fsproof_check_dtt(const char* cert,size_t size,const fsproof_limits* lim){
    try{
        require(cert!=nullptr,"null dependent proof input");auto result=dtt::check_serialized(std::string_view(cert,size),convert(lim));
        auto r=std::make_unique<fsproof_result>();r->status=status(result.diagnostic.status);r->message=result.diagnostic.message;
        r->dependent=std::move(result.checked);if(r->dependent)r->judgment=r->dependent->type().key();return r.release();
    }catch(const Error& e){return failure(status(e.status()),e.what());}
    catch(const std::bad_alloc&){return failure(FSPROOF_RESOURCE_LIMIT,"allocation failure");}
    catch(...){return failure(FSPROOF_ERROR,"native error");}
}
extern "C" fsproof_status fsproof_result_status(const fsproof_result* r){return r?r->status:FSPROOF_RESOURCE_LIMIT;}
extern "C" int fsproof_result_admitted(const fsproof_result* r){return r&&(r->theorem.has_value()||r->dependent.has_value());}
extern "C" const char* fsproof_message(const fsproof_result* r){return r?r->message.c_str():"allocation failure";}
extern "C" const char* fsproof_judgment(const fsproof_result* r){return fsproof_result_admitted(r)?r->judgment.c_str():nullptr;}
extern "C" size_t fsproof_axiom_count(const fsproof_result* r){return r?r->axioms.size():0;}
extern "C" const char* fsproof_axiom(const fsproof_result* r,size_t index){return r&&index<r->axioms.size()?r->axioms[index].c_str():nullptr;}
extern "C" void fsproof_free(fsproof_result* r){delete r;}
