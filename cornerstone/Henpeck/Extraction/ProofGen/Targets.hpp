#pragma once
#include "Target.hpp"
#include "Targets/Functional.hpp"
#include "Targets/Imperative.hpp"
#include "Targets/MLVM.hpp"
#include "Targets/CheckedWord.hpp"
#include "Targets/NativeMemory.hpp"
#include "Targets/CheckedPython.hpp"
#include "Interop.hpp"
namespace Henpeck::proofgen {
inline Target source_target(std::string name,std::string /*filename*/,std::string contract,Render render){
    auto validator=[render](const Program& p,const Files& files,Limits l){
        try{return render(p,l)==files;}catch(const std::exception&){return false;}
    };
    return {std::move(name),std::move(contract),std::move(render),std::move(validator),Assurance::CanonicalSource};
}
inline TargetRegistry standard_targets_with_profile(const Profile& presentation){
    std::vector<Target> targets;
    for(auto spec:std::vector<std::pair<std::string,std::string>>{{"ocaml","program.ml"},{"sml","program.sml"},{"scheme","program.scm"},{"haskell","Program.hs"}}){
        auto name=spec.first,file=spec.second;
        std::string contract="Exact computational profile for source-typed inputs; canonical source replay, not mechanized validation of the target compiler/runtime. ";
        contract+=name=="ocaml"?"OCaml Zarith arbitrary integers; ":"Exact target integers; ";
        contract+="Nat is nonnegative, erased FHI indices restrict the source domain; exported proofgen_entry.";
        targets.push_back(source_target(name,file,contract,[name,file](const Program& p,Limits l){return Files{{file,emit_functional(p,name,l)}};}));
    }
    for(auto spec:std::vector<std::pair<std::string,std::string>>{{"python","program.py"},{"c","program.c"},{"cpp","program.cpp"},{"rust","program.rs"}}){
        auto name=spec.first,file=spec.second;
        auto contract=imperative_contract(name)+std::string("; source-typed inputs and source proof assumptions only; canonical emitted-byte replay does not prove the downstream compiler/runtime. Export hp_entry.");
        targets.push_back(source_target(name,file,contract,[name,file](const Program& p,Limits l){return Files{{file,emit_imperative(p,name,l)}};}));
    }
    targets.push_back({"mlvm","Verified IR BV64 scalar profile emitted as MLVM ILKERN JSON; optional linked ILKERN structural verification. Canonical source replay, not a proof of arbitrary MLVM execution.",
      [](const Program& p,Limits l){return Files{{"program.mlvm.json",emit_mlvm(p,l)}};},
      [](const Program& p,const Files& f,Limits l){auto it=f.find("program.mlvm.json");return f.size()==1&&it!=f.end()&&replay_mlvm(p,it->second,l);},
      Assurance::CanonicalSource});
    targets.push_back({"x86-64","System V AMD64 supported straight-line BV64 profile. Independent symbolic decoding of actual machine bytes and replay of the exact source equality in Firestone LibProof. Assumes declared ABI and unobserved volatile register/flag clobbers.",
      [](const Program& p,Limits l){auto a=emit_native(p,l);return Files{{"machine.bin",std::move(a.code)},{"machine.hxm",std::move(a.evidence)}};},
      [](const Program& p,const Files& f,Limits l){auto b=f.find("machine.bin"),e=f.find("machine.hxm");return f.size()==2&&b!=f.end()&&e!=f.end()&&replay_native(p,{b->second,e->second},l);},
      Assurance::CheckedMachine});
    for(bool cpp:{false,true}){
        auto name=cpp?std::string("cpp-bv64"):std::string("c-bv64");auto file=cpp?std::string("program.cpp"):std::string("program.c");
        targets.push_back({name,"C11/C++17 uint64_t straight-line profile, literal shifts 0..63. Actual source expressions independently parsed and mapped to BV64 HOL; exact unconditional function-body equality replayed. Assumes declared fixed-width ABI and downstream compiler correctness.",
          [cpp,file](const Program& x,Limits l){auto a=checked_word::emit(x,cpp,l);return Files{{file,std::move(a.code)},{"source.hpcw",std::move(a.evidence)}};},
          [cpp,file](const Program& x,const Files& f,Limits l){auto c=f.find(file),e=f.find("source.hpcw");return f.size()==2&&c!=f.end()&&e!=f.end()&&checked_word::replay(x,{c->second,e->second},cpp,l);},
          Assurance::CheckedSource});
    }
    targets.push_back({"python-bv64","Independent restricted Python source decoder with per-operation 64-bit wrapping and exact unconditional HOL equality. Assumes ordinary Python integer semantics and the declared ABI.",
        [](const Program& x,Limits l){auto a=checked_python::emit(x,l);return Files{{"program.py",std::move(a.code)},{"source.hppy",std::move(a.evidence)}};},
        [](const Program& x,const Files& f,Limits l){auto c=f.find("program.py"),e=f.find("source.hppy");return f.size()==2&&c!=f.end()&&e!=f.end()&&checked_python::replay(x,{c->second,e->second},l);},Assurance::CheckedSource});
    targets.push_back({"c-bv64-interop",
        "Checked BV64 C11 program plus canonical C header, Amalgam8 API wrapper source and Tourchstone XBind Rust binding spec. "
        "The HOL equality applies to program.c; wrapper, binding generation, ABI linkage and downstream execution are not proved.",
        interop_detail::emit,interop_detail::replay,Assurance::CanonicalSource});
    TargetRegistry registry;
    for(auto& t:targets)registry.insert(std::move(t));
    registry.add_declarative(presentation);
    if(presentation.name!="prefix")registry.add_declarative(Profile{});
    return registry;
}
inline TargetRegistry standard_targets(){return standard_targets_with_profile(Profile{});}
}
