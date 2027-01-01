#include <pascalp8/compiler.hpp>
#include <pascalp8/pascalp8.h>
#include <cstring>
namespace {
void error_text(char* dst,size_t n,const char* msg) noexcept {
    if(dst&&n){auto len=std::min(n-1,std::strlen(msg));std::memcpy(dst,msg,len);dst[len]=0;}
}
}
extern "C" p8code_status pascalp8_compile(const char* source,size_t source_length,
                                        uint8_t* output,size_t* length,char* diagnostic,size_t capacity){
    error_text(diagnostic,capacity,"");
    try {
        p8code::require(source&&length,"null compiler argument");
        auto bytes=pascalp8::compile_object({source,source_length});
        auto cap=output?*length:0;*length=bytes.size();
        if(!output)return P8CODE_OK;
        if(cap<bytes.size())return P8CODE_BUFFER;
        std::memcpy(output,bytes.data(),bytes.size());return P8CODE_OK;
    }catch(const p8code::Error& e){error_text(diagnostic,capacity,e.what());return P8CODE_INVALID;}
    catch(const std::exception& e){error_text(diagnostic,capacity,e.what());return P8CODE_INTERNAL;}
    catch(...){error_text(diagnostic,capacity,"unknown compiler error");return P8CODE_INTERNAL;}
}
