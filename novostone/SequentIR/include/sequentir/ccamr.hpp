#pragma once
#include "sequentir/embed.h"
#include "ccamr/ccamr.hpp"
#include <memory>
#include <stdexcept>
namespace sequentir {
namespace ccamr_bridge {
inline int collect(void* u,const char* s,std::size_t n) {
    try{static_cast<std::string*>(u)->append(s,n);return 0;}catch(...){return 1;}
}
inline ccamr::Value invoke(ccamr::State&,std::span<const ccamr::Value> args,ccamr::Span){
    if(args.size()!=2||!args[0].as_string()||!args[1].as_string())throw std::runtime_error("seq_native expects operation and input strings");
    const auto& op=*args[0].as_string();const auto& text=*args[1].as_string();
    if(op.find('\0')!=std::string::npos||text.find('\0')!=std::string::npos)throw std::runtime_error("NUL in SequentIR request");
    std::unique_ptr<seq_context,decltype(&seq_destroy)> c(seq_create(),seq_destroy);if(!c)throw std::runtime_error("seq_create failed");
    std::string result;
    if(seq_invoke(c.get(),op.c_str(),text.c_str(),collect,&result))throw std::runtime_error(seq_error(c.get()));
    return ccamr::Value(std::move(result));
}
inline bool install(ccamr::State& state) {return state.register_function("seq_native",invoke);}
}
}
