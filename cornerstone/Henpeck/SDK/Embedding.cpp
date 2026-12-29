#include "Henpeck.h"
#include "Embedding.hpp"
#include "../Algorithms/Tactics.hpp"

static henpeck::Session embedding_session(bool classical){
    henpeck::Session session(classical?henpeck::lp::Logic::ClassicalHOL:henpeck::lp::Logic::IntuitionisticHOL,
                             henpeck::lp::Policy{{},classical});
    henpeck::algorithms::register_tactics(session);
    return session;
}
struct henpeck_workspace {
    henpeck::Workspace workspace;
    std::string error;
    explicit henpeck_workspace(bool classical)
        : workspace(embedding_session(classical)){}
};
namespace {
henpeck_result report(henpeck_workspace* w,const char* text,
                      henpeck_result result=HENPECK_FAILURE) noexcept {
    try { if(w)w->error=text; } catch(...) {}
    return result;
}
}
extern "C" {
uint32_t henpeck_embedding_version(void){return HENPECK_EMBEDDING_ABI;}
henpeck_workspace *henpeck_workspace_create(int classical){
    if(classical!=0&&classical!=1)return nullptr;
    try{return new henpeck_workspace(classical!=0);}catch(...){return nullptr;}
}
void henpeck_workspace_destroy(henpeck_workspace *w){delete w;}
henpeck_result henpeck_workspace_load(henpeck_workspace *w,const char *source,size_t bytes){
    if(!w||(!source&&bytes))return report(w,"invalid source arguments",HENPECK_INVALID_ARGUMENT);
    try{
        w->error.clear();
        w->workspace.load(std::string_view(source?source:"",bytes));
        return HENPECK_SUCCESS;
    }catch(const std::exception& e){return report(w,e.what());}catch(...){return report(w,"unknown failure");}
}
const char *henpeck_workspace_error(const henpeck_workspace *w){return w?w->error.c_str():"invalid workspace";}
size_t henpeck_workspace_theorem_count(const henpeck_workspace *w){return w?w->workspace.session().proofs().size():0;}
const char *henpeck_workspace_theorem_name(const henpeck_workspace *w,size_t i){
    if(!w||i>=henpeck_workspace_theorem_count(w))return nullptr;
    const auto& proofs=w->workspace.session().proofs();
    auto found=proofs.begin();std::advance(found,static_cast<std::ptrdiff_t>(i));return found->first.c_str();
}
henpeck_result henpeck_workspace_export(henpeck_workspace *w,const char *name,henpeck_proof_sink sink,void *context){
    if(!w||!name||!sink)return report(w,"invalid export arguments",HENPECK_INVALID_ARGUMENT);
    try{
        w->error.clear();
        const auto& session=w->workspace.session();
        auto i=session.proofs().find(name);
        if(i==session.proofs().end())return report(w,"unknown theorem");
        const auto& checked=i->second;
        auto theory=henpeck::lp::serialize_theory(checked.theory,session.limits());
        auto proof=henpeck::lp::serialize(checked.certificate,session.limits());
        if(sink(context,theory.data(),theory.size(),proof.data(),proof.size(),
                !checked.theorem.dependencies().empty()))return report(w,"sink rejected theorem export");
        return HENPECK_SUCCESS;
    }catch(const std::exception& e){return report(w,e.what());}catch(...){return report(w,"unknown failure");}
}
henpeck_result henpeck_workspace_replay(henpeck_workspace *w,
                                       const char *theory,size_t theory_bytes,
                                       const char *proof,size_t proof_bytes){
    if(!w||!theory||!proof)return report(w,"invalid replay arguments",HENPECK_INVALID_ARGUMENT);
    try{
        w->error.clear();
        const auto& session=w->workspace.session();
        const auto limits=session.limits();
        henpeck::lp::bounded(theory_bytes<=limits.bytes&&proof_bytes<=limits.bytes,"replay byte limit");
        const auto snapshot=henpeck::lp::deserialize_theory(std::string_view(theory,theory_bytes),limits);
        henpeck::lp::require(snapshot.logic()==session.theory().logic(),"replay foundation mismatch");
        const auto checked=henpeck::lp::check_serialized(snapshot,std::string_view(proof,proof_bytes),
                                                         session.policy(),limits);
        if(!checked)return report(w,checked.diagnostic.message.c_str());
        return HENPECK_SUCCESS;
    }catch(const std::exception& e){return report(w,e.what());}catch(...){return report(w,"unknown failure");}
}
}
