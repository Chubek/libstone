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
    lp::require(providers->contains(provider,Henpeck::sdk::Role::Prover),"unknown prover extension");
    lp::check_name(tactic);
    Lexer lexer(tactic);
    const auto token=lexer.next();
    lp::require(token.kind==TokenKind::Name&&token.text==tactic,"extension tactic must be a source identifier");
    // Script dispatch handles these commands before consulting the session.
    constexpr std::string_view script_commands[]={
        "intro","induction","split","cases","left","right","witness","exact","apply",
        "axiom","reflexivity","assumption"
    };
    lp::require(std::find(std::begin(script_commands),std::end(script_commands),tactic)==std::end(script_commands),
                "extension tactic conflicts with a proof command");
    session.register_tactic(tactic,[providers=std::move(providers),provider](const lp::Theory& t,const lp::Judgment& j,const lp::Policy& p,lp::Limits l){
        auto reply=providers->prove(provider,t,j,p,l);
        const auto& diagnostic=reply.check.diagnostic;
        if(!reply&&diagnostic.status!=lp::Status::Unknown)
            throw lp::Error("extension "+provider+": "+diagnostic.message,diagnostic.status);
        return std::move(reply.certificate);
    });
}
}
