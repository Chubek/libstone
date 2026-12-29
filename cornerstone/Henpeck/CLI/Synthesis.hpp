#pragma once
#include <filesystem>
#include <string>
namespace henpeck::cli {
int synth_native(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&,std::size_t);
int synth_native_replay(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&,std::size_t);
int synth_x86(const std::filesystem::path&,const std::filesystem::path&,std::size_t);
int synth_x86_replay(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&);
int synth_replay(const std::filesystem::path&,const std::filesystem::path&,bool,std::size_t);
int synth_joint(const std::filesystem::path&,const std::filesystem::path&,std::size_t);
int synth(const std::filesystem::path&,const std::filesystem::path&,std::size_t);
}
