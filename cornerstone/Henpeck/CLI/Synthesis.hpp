#pragma once
#include <filesystem>
#include <string>
namespace henpeck::cli {
int synth(const std::filesystem::path&,const std::filesystem::path&,std::size_t);
}
