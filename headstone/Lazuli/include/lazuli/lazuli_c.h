#ifndef LAZULI_C_H_INCLUDED
#define LAZULI_C_H_INCLUDED
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define LAZULI_ABI_VERSION 1u
/* C11 callers link a single C++ translation unit which defines
   LAZULI_C_IMPLEMENTATION and includes this header. No Lazuli library needed. */
typedef struct lazuli_session_v1 lazuli_session_v1;
typedef enum lazuli_status_v1 {
    LAZULI_OK=0, LAZULI_SYNTAX=1, LAZULI_INCOMPLETE=2, LAZULI_RUNTIME=3,
    LAZULI_MEMORY=4, LAZULI_HOST=5, LAZULI_INVALID_ARGUMENT=6
} lazuli_status_v1;
typedef void (*lazuli_output_v1)(void* userdata,const char* bytes,size_t size);
typedef struct lazuli_options_v1 {
    uint32_t abi_version;
    size_t struct_size;
    size_t max_steps;
    size_t max_source;
    size_t max_output;
    lazuli_output_v1 output;
    void* userdata;
} lazuli_options_v1;
typedef struct lazuli_result_v1 {
    lazuli_status_v1 status;
    const char* text; size_t text_size;
    const char* exception_class; size_t exception_class_size;
    size_t begin, end;
} lazuli_result_v1;
lazuli_session_v1* lazuli_create_v1(const lazuli_options_v1* options);
void lazuli_destroy_v1(lazuli_session_v1* session);
/* A result view is borrowed until the next eval or destroy on the same
   session. Calls are thread-confined, except cancellation requests. */
lazuli_result_v1 lazuli_eval_v1(lazuli_session_v1* session,const char* source,size_t size);
void lazuli_cancel_v1(lazuli_session_v1* session);
#ifdef __cplusplus
}
#endif

#ifdef LAZULI_C_IMPLEMENTATION
#ifndef __cplusplus
#error LAZULI_C_IMPLEMENTATION requires C++20
#endif
#include "lazuli.hpp"
#include <atomic>
#include <memory>
#include <string>
struct lazuli_session_v1 {
    std::atomic_bool cancelled{false};
    std::unique_ptr<lazuli::Session> session;
    std::string text, exception;
};
extern "C" {
lazuli_session_v1* lazuli_create_v1(const lazuli_options_v1* options) {
    try {
        if(options&&(options->abi_version!=LAZULI_ABI_VERSION||options->struct_size<sizeof(lazuli_options_v1)))return nullptr;
        auto out=std::make_unique<lazuli_session_v1>();
        lazuli::Options config;config.cancel=&out->cancelled;
        if(options){
            if(options->max_steps)config.limits.max_steps=options->max_steps;
            if(options->max_source)config.limits.max_source=options->max_source;
            if(options->max_output)config.limits.max_output=options->max_output;
            if(options->output){
                auto callback=options->output;auto userdata=options->userdata;
                config.output=[callback,userdata](std::string_view text){callback(userdata,text.data(),text.size());};
            }
        }
        out->session=std::make_unique<lazuli::Session>(std::move(config));
        return out.release();
    }catch(...){return nullptr;}
}
void lazuli_destroy_v1(lazuli_session_v1* session){delete session;}
void lazuli_cancel_v1(lazuli_session_v1* session){if(session)session->cancelled.store(true,std::memory_order_relaxed);}
lazuli_result_v1 lazuli_eval_v1(lazuli_session_v1* session,const char* source,size_t size){
    if(!session||(!source&&size))return {LAZULI_INVALID_ARGUMENT,nullptr,0,nullptr,0,0,0};
    try {
        session->cancelled.store(false,std::memory_order_relaxed);
        auto result=session->session->eval(std::string_view(source?source:"",size));
        session->text=result.ok()?result.value.inspect():result.message;
        session->exception=std::move(result.exception_class);
        auto status=LAZULI_HOST;
        switch(result.status){
        case lazuli::EvalStatus::Ok:status=LAZULI_OK;break;
        case lazuli::EvalStatus::SyntaxError:status=LAZULI_SYNTAX;break;
        case lazuli::EvalStatus::Incomplete:status=LAZULI_INCOMPLETE;break;
        case lazuli::EvalStatus::RuntimeError:status=LAZULI_RUNTIME;break;
        case lazuli::EvalStatus::OutOfMemory:status=LAZULI_MEMORY;break;
        case lazuli::EvalStatus::HostError:status=LAZULI_HOST;break;
        }
        return {status,session->text.data(),session->text.size(),session->exception.data(),session->exception.size(),result.span.begin,result.span.end};
    }catch(...){return {LAZULI_HOST,nullptr,0,nullptr,0,0,0};}
}
}
#endif
#endif
