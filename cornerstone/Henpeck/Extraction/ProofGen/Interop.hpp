#pragma once
#include "Target.hpp"
#include "Targets/CheckedWord.hpp"

namespace Henpeck::proofgen::interop_detail {
// Wrap the fixed C ABI without interpolating user-controlled identifiers,
// paths, code or signatures into either generator's input.
inline Files bindings(const Program& program,Limits limits){
    const auto& function=entry(program);
    std::string header="#ifndef PROOFGEN_ENTRY_H\n#define PROOFGEN_ENTRY_H\n"
                       "#include <stdint.h>\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n"
                       "uint64_t proofgen_entry(";
    std::string parameters,arguments;
    std::string xbind="local xbind = require(\"lxbind\")\n"
                      "return xbind.library {\n"
                      " name = \"proofgen\", headers = { \"proofgen_entry.h\" },\n"
                      " targets = { xbind.target(\"Rust\", { crate = \"proofgen_sys\" }) },\n"
                      " typedefs = { xbind.typedef(\"uint64_t\", \"u64\") },\n"
                      " functions = { xbind.func(\"proofgen_entry\", {\n"
                      "  returns = \"uint64_t\", params = {\n";
    Budget budget(limits);
    for(std::size_t i=0;i<function.params.size();++i){
        budget.tick();
        const auto name="a"+std::to_string(i);
        if(i)header+=", ";
        header+="uint64_t "+name;
        if(i)parameters+=" ";
        parameters+="(uint64_t "+name+")";
        arguments+=" "+name;
        xbind+="   xbind.param(\""+name+"\", \"uint64_t\"),\n";
    }
    if(function.params.empty())header+="void";
    header+=");\n#ifdef __cplusplus\n}\n#endif\n#endif\n";
    xbind+="  },\n }) },\n}\n";
    std::string amalgam="(library ProofGenBridge\n"
                        "  (extern uint64_t proofgen_entry ("+parameters+"))\n"
                        "  (fn uint64_t proofgen_forward ("+parameters+")\n"
                        "    (return (call proofgen_entry"+arguments+"))))\n";
    return {{"proofgen_entry.h",std::move(header)},{"ProofGenBridge.am8",std::move(amalgam)},{"proofgen.xbind",std::move(xbind)}};
}

inline Files emit(const Program& program,Limits limits){
    auto word=checked_word::emit(program,false,limits);
    auto files=bindings(program,limits);
    files.emplace("program.c",std::move(word.code));
    files.emplace("source.hpcw",std::move(word.evidence));
    return files;
}

inline bool replay(const Program& program,const Files& files,Limits limits){
    auto bindings_files=bindings(program,limits);
    if(files.size()!=bindings_files.size()+2)return false;
    for(const auto& [name,bytes]:bindings_files){
        auto found=files.find(name);
        if(found==files.end()||found->second!=bytes)return false;
    }
    auto code=files.find("program.c"),evidence=files.find("source.hpcw");
    return code!=files.end()&&evidence!=files.end()&&checked_word::replay(program,{code->second,evidence->second},false,limits);
}
}
