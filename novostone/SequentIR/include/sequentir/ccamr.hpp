#pragma once
#include "sequentir/embed.h"
#include "ccamr/ccamr.hpp"
#include <memory>
#include <stdexcept>
#include <string>
namespace sequentir {
namespace ccamr_bridge {
struct output_buffer {
    std::string text;
    bool failed = false;
};
inline int collect(void* u,const char* s,std::size_t n) {
    auto& out=*static_cast<output_buffer*>(u);
    if(out.failed || (n && !s)){out.failed=true;return 1;}
    try{if(n)out.text.append(s,n);return 0;}catch(...){out.failed=true;return 1;}
}
inline ccamr::Value invoke(ccamr::State&,std::span<const ccamr::Value> args,ccamr::Span){
    if(args.size()!=2||!args[0].as_string()||!args[1].as_string())throw std::runtime_error("seq_native expects operation and input strings");
    const auto& op=*args[0].as_string();const auto& text=*args[1].as_string();
    if(op.find('\0')!=std::string::npos||text.find('\0')!=std::string::npos)throw std::runtime_error("NUL in SequentIR request");
    std::unique_ptr<seq_context,decltype(&seq_destroy)> c(seq_create(),seq_destroy);if(!c)throw std::runtime_error("seq_create failed");
    output_buffer result;
    if(seq_invoke(c.get(),op.c_str(),text.c_str(),collect,&result))throw std::runtime_error(seq_error(c.get()));
    if(result.failed)throw std::runtime_error("SequentIR output collection failed");
    return ccamr::Value(std::move(result.text));
}
inline bool install(ccamr::State& state) {return state.register_function("seq_native",invoke);}
}
}
