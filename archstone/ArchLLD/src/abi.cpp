#include "abi_internal.hpp"
extern "C" {
uint32_t archlld_abi_version(){return ARCHLLD_ABI_VERSION;}
archlld_options archlld_default_options(){return {ARCHLLD_ABI_VERSION,"_start",0x400000,0,0,1};}
archlld_context* archlld_open(const char* directory){
    try{if(!directory)return nullptr;return new archlld_context{archbfo::load_catalog(directory),{}};}catch(...){return nullptr;}
}
void archlld_close(archlld_context* c){delete c;}
const char* archlld_error(const archlld_context* c){return c?c->error.c_str():"invalid context";}
void archlld_result_free(archlld_result* r){delete r;}
const uint8_t* archlld_result_bytes(const archlld_result* r,size_t* n){if(n)*n=r?r->bytes.size():0;return r?r->bytes.data():nullptr;}
const uint8_t* archlld_result_gbin(const archlld_result* r,size_t* n){if(n)*n=r?r->gbin.size():0;return r?r->gbin.data():nullptr;}
const char* archlld_result_report(const archlld_result* r){return r?r->report.c_str():nullptr;}
const char* archlld_result_proofs(const archlld_result* r){return r?r->proofs.c_str():nullptr;}
const char* archlld_result_dot(const archlld_result* r){return r?r->dot.c_str():nullptr;}
}
