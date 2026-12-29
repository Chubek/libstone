#pragma once
#include <filesystem>
#include <string>
#include <vector>
namespace henpeck::cli {
int normalize(const std::vector<std::string>&,const std::filesystem::path&);
}
