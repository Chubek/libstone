#pragma once
#include "QuoinTeX.hpp"
#include "../../Inductives/Inductive.hpp"

namespace henpeck::plugins {
namespace dt = Firestone::proof::dtt;
namespace ind = Henpeck::inductive;

inline std::string dependent_text(const dt::Expr& t,const ind::Signature* sig=nullptr){
    std::string op;
    switch(t.kind()){
    case dt::Kind::Universe:return "Type("+std::to_string(t.index())+")";
    case dt::Kind::Var:return "#"+std::to_string(t.index());
    case dt::Kind::Nat:return "Nat";
    case dt::Kind::Zero:return "zero";
    case dt::Kind::Pi:op="Pi";break;
    case dt::Kind::Lambda:op="lambda";break;
    case dt::Kind::Apply:op="apply";break;
    case dt::Kind::Let:op="let";break;
    case dt::Kind::Sigma:op="Sigma";break;
    case dt::Kind::Pair:op="pair";break;
    case dt::Kind::First:op="first";break;
    case dt::Kind::Second:op="second";break;
    case dt::Kind::Succ:op="succ";break;
    case dt::Kind::NatRec:op="NatRec";break;
    case dt::Kind::Id:op="Id";break;
    case dt::Kind::Refl:op="refl";break;
    case dt::Kind::J:op="J";break;
    case dt::Kind::Family:
        p::require(sig&&t.index()<sig->families().size(),"dependent document family index");
        op=sig->families()[t.index()].name;break;
    case dt::Kind::Construct:
        p::require(sig&&t.index()<sig->constructors().size(),"dependent document constructor index");
        op=sig->constructors()[t.index()].name;break;
    case dt::Kind::Eliminate:
        p::require(sig&&t.index()<sig->families().size(),"dependent document eliminator index");
        op="elim."+sig->families()[t.index()].name;break;
    }
    std::string out=op+"(";
    bool first=true;
    for(const auto& child:t.args()){if(!first)out+=", ";first=false;out+=dependent_text(child,sig);}
    return out+")";
}
class ConstructiveExporter {
    static Files files(std::string name,std::string foundation,std::string suffix,std::string proof,
                                const dt::Expr& term,const dt::Expr& type,const ind::Signature* sig,p::Limits limits){
    p::require(proof_name(name),"invalid dependent theorem name");
    std::string claim=tex_safe(dependent_text(term,sig)+" : "+dependent_text(type,sig));
    std::string heading=tex_safe(name+" ("+foundation+")");
    auto filename=name+suffix;
    Files files{{filename,std::move(proof)},
        {"proof.tex","\\henpeckheading{Checked constructive proof}\n\\henpecktheorem{"+heading+"}\n\\henpeckclaim{"+claim+"}\\par\n"},
        {"proof-portable.tex","\\documentclass{article}\n\\begin{document}\n\\section{Checked constructive proof}\n\\subsection{"+heading+"}\n\\texttt{"+claim+"}\\par\n\\end{document}\n"},
        {"proof-index.json","{\"version\":1,\"display_only\":true,\"foundation\":"+q(foundation)+",\"certificate\":"+q(filename)+",\"status\":\"CHECKED\"}\n"}};
    bound_bundle(files,limits);
    return files;
}
public:
    static Files generate(std::string name,const dt::CheckedTerm& t,p::Limits limits={}){
    auto bytes=dt::serialize(t.term(),t.type(),limits);
    auto replay=dt::check_serialized(bytes,limits);
    if(!replay)throw p::Error(replay.diagnostic.message,replay.diagnostic.status);
    return files(std::move(name),"FSD1",".fsd",std::move(bytes),
                              replay.checked->term(),replay.checked->type(),nullptr,limits);
}
    static Files generate(std::string name,const ind::CheckedTerm& t,p::Limits limits={}){
    auto bytes=ind::serialize(t,limits);
    auto replay=ind::check_serialized_for(t.signature(),bytes,limits);
    if(!replay)throw p::Error(replay.diagnostic.message,replay.diagnostic.status);
    return files(std::move(name),"FHI1",".fhi",std::move(bytes),
                              replay.checked->term(),replay.checked->type(),&replay.checked->signature(),limits);
}
};
inline Files constructive_document(std::string name,const dt::CheckedTerm& t,p::Limits limits={}){
    return ConstructiveExporter::generate(std::move(name),t,limits);
}
inline Files constructive_document(std::string name,const ind::CheckedTerm& t,p::Limits limits={}){
    return ConstructiveExporter::generate(std::move(name),t,limits);
}
} // namespace henpeck::plugins
