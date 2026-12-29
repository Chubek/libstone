#include "Henpeck.h"
#include "Embedding.hpp"
#include <cstring>

struct henpeck_workspace {
    henpeck::Workspace workspace;
    std::string error;
    explicit henpeck_workspace(bool classical)
        :workspace(henpeck::Session(classical?henpeck::lp::Logic::ClassicalHOL:henpeck::lp::Logic::IntuitionisticHOL,
                                    henpeck::lp::Policy{{},classical})){}
};
namespace {
henpeck_result report(henpeck_workspace* w,const char* text) noexcept {
    try { if(w)w->error=text; } catch(...) {}
    return HENPECK_FAILURE;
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
    if(!w||(!source&&bytes))return HENPECK_INVALID_ARGUMENT;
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
    if(!w||!name||!sink)return HENPECK_INVALID_ARGUMENT;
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
}
