#pragma once
#include <filesystem>
#include <string>
namespace henpeck::cli {
int synth_replay(const std::filesystem::path&,const std::filesystem::path&,bool,std::size_t);
int synth_joint(const std::filesystem::path&,const std::filesystem::path&,std::size_t);
int synth(const std::filesystem::path&,const std::filesystem::path&,std::size_t);
}
