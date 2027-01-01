#pragma once
#include "archasm.h"
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
namespace archasm {
struct Result {std::vector<uint8_t> artifact;std::string manifest;};
inline void check(int status){if(status)throw std::runtime_error(aa_embed_error());}
inline void initialize(){check(aa_embed_initialize());}
inline void add_path(const std::string& path){check(aa_embed_add_path(path.c_str()));}
inline Result assemble(const std::string& target,std::string_view source,const std::string& options="{}"){
    struct Buffer {aa_buffer b{};~Buffer(){aa_buffer_free(&b);}} artifact,manifest;
    check(aa_embed_assemble(target.c_str(),source.data(),source.size(),options.c_str(),&artifact.b,&manifest.b));
    return {{artifact.b.data,artifact.b.data+artifact.b.size},std::string(reinterpret_cast<const char*>(manifest.b.data),manifest.b.size)};
}
}
