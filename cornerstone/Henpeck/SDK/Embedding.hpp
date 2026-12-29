#pragma once
#include "../Frontend/Frontend.hpp"
#include "Plugin.hpp"
namespace henpeck {
// Bind a named provider into source proof scripts. Registry and native
// module lifetime are shared by the callback; only the checked candidate
// enters the proof script and whole-theorem replay remains mandatory.
inline void bind_extension(Session& session,std::shared_ptr<const Henpeck::sdk::Registry> providers,
                           const std::string& provider,const std::string& tactic){
    lp::require(bool(providers),"missing extension registry");
    const auto names=providers->names(Henpeck::sdk::Role::Prover);
    lp::require(std::find(names.begin(),names.end(),provider)!=names.end(),"unknown prover extension");
    session.register_tactic(tactic,[providers=std::move(providers),provider](const lp::Theory& t,const lp::Judgment& j,const lp::Policy& p,lp::Limits l){
        return providers->prove(provider,t,j,p,l).certificate;
    });
}
}
