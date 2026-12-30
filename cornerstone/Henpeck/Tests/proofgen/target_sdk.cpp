#include "../../Extraction/ProofGen/Targets.hpp"
#include <iostream>
using namespace Henpeck::proofgen;
static void check(bool b,const char* message){if(!b)throw Error(message);}
int main(){
    auto p=Program{{},{{"entry",{{"a",nat_type()}},nat_type(),primitive("succ",nat_type(),{variable("a",nat_type())})}},"entry"};
    auto profile=parse_profile("name calc\ndelimiters []\nkeyword E-Prim apply-op\nkeyword T-Nat Natural\nkeyword E-Var identifier\n");
    auto text=emit_profile(p,profile);
    check(text.find("apply-op")!=text.npos&&text.find("Natural")!=text.npos,"custom vocabulary missing");
    check(parse_profile_program(text,profile)==p,"independent parse-back failed");
    check(evaluate_profile(text,profile,{numeric_value(Integer(40))}).number==Integer(41),"target semantics");
    auto tamper=text;auto at=tamper.find("\"succ\"");tamper.replace(at,6,"\"neg\"");
    check(!replay_profile(p,tamper,profile),"tampered custom program accepted");
    auto registry=standard_targets();check(registry.names().size()==15,"target count");
    registry.add_declarative(profile);
    auto artifact=registry.emit(p,"calc");check(artifact.assurance==Assurance::ParsedModel,"wrong parsed assurance");
    check(registry.replay(p,deserialize_target(serialize_target(artifact))),"target wire replay");
    auto a=artifact;a.files["program.hp"]+=" ";check(!registry.replay(p,a),"edited source accepted");
    a=artifact;a.assurance=Assurance::CheckedMachine;check(!registry.replay(p,a),"false assurance accepted");
    a=artifact;a.files.emplace("../escape","bad");check(!registry.replay(p,a),"unsafe path accepted");
    a=artifact;a.files.emplace("program.hp/child","bad");
    bool conflict=false;
    try{(void)serialize_target(a);}catch(const Error&){conflict=true;}
    check(conflict,"file/directory path collision accepted");
    registry.add({"external","host-specified",
      [](const Program& x,Limits l){return Files{{"out",serialize(x,l)}};},
      [](const Program& x,const Files& f,Limits l){return f.size()==1&&Henpeck::proofgen::deserialize(f.at("out"),l)==x;},
      Assurance::CheckedMachine});
    auto external=registry.emit(p,"external");
    check(external.assurance==Assurance::HostValidator,"external trust escalation");
    for(auto invalid:{"name foo\nkeyword E-Prim E-Var\n","delimiters ><\n","keyword Unknown new\n"}){
        bool failed=false;try{(void)parse_profile(invalid);}catch(const Error&){failed=true;}check(failed,"invalid target profile accepted");
    }
    for(auto target:{"ocaml","sml","scheme","haskell","python","cpp","c","rust"}){
        auto source=registry.emit(p,target);check(registry.replay(p,source),"standard source target replay failed");
        check(source.assurance==Assurance::CanonicalSource,"text backend falsely advertised theorem");
    }
    const auto word=bv64_type();
    const Program identity{{},{{"word",{{"w",word}},word,variable("w",word)}},"word"};
    auto bridge=registry.emit(identity,"c-bv64-interop");
    check(bridge.assurance==Assurance::CanonicalSource&&registry.replay(identity,bridge),"interop C target replay");
    for(const auto* name:{"proofgen_entry.h","ProofGenBridge.am8","proofgen.xbind","program.c","source.hpcw"}){
        auto modified=bridge;
        modified.files.at(name).clear();
        check(!registry.replay(identity,modified),"interop file tamper passed replay");
    }
    std::cout<<"declarative target, eight source emitters and external target SDK replay passed\n";
}
