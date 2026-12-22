#pragma once
#include "document.hpp"
#include <ccamr/ccamr.hpp>
#include <memory>

namespace quoinstone::document {
// Explicit host opt-in only. CCAMR is not a security sandbox. The scalar
// result is treated as generated TeX source, not automatically escaped text.
inline void enable_ccamr(Compiler& compiler,ccamr::StateOptions options={}) {
    auto vm=std::make_shared<ccamr::Engine>(std::move(options));
    compiler.register_script("quoinccamr",[vm](std::string_view code){
        auto result=vm->eval(code);
        if(!result)throw std::runtime_error("CCAMR: "+result.message);
        if(auto text=result.value.as_string())return *text;
        if(auto integer=result.value.as_integer())return std::to_string(*integer);
        if(auto boolean=result.value.as_boolean())return std::string(*boolean?"true":"false");
        throw std::runtime_error("CCAMR document transform requires a string, integer or boolean result");
    });
}
// The same explicit facility supports Xtl or QMR without imposing an external
// interpreter dependency on the document library or granting file access.
inline void enable_xtl(Compiler& compiler,Compiler::Script evaluator) {
    compiler.register_script("quoinxtl",std::move(evaluator));
}
inline void enable_qmr(Compiler& compiler,Compiler::Transform render_template) {
    compiler.add_transform(std::move(render_template));
}
}
