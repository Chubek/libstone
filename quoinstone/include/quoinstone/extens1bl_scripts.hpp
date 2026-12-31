#pragma once
#include "document.hpp"
#include "extens1bl_document.hpp"
namespace quoinstone::document {
// Register a trusted evaluator only after explicit host authorization.
// Native operations and all language sessions share the Extens1bl ABI.
inline void enable_extens1bl(Compiler& compiler,ex1_language language){
    if(!ex1_available(language))throw std::runtime_error("requested Extens1bl language unavailable");
    const char* name=language==EX1_CCAMR?"lua":language==EX1_XTL?"txl":language==EX1_LAZULI?"ruby":nullptr;
    if(!name)throw std::invalid_argument("invalid Extens1bl language");
    compiler.register_document_script(name,[language](std::string_view code,ScriptContext& context){
        return integrations::evaluate_extens1bl_document(language,code,context);
    });
    if(language==EX1_CCAMR)compiler.register_script("quoinccamr",[](std::string_view code){
        return integrations::evaluate_extens1bl_transform(EX1_CCAMR,code);
    });
}
}
