#pragma once
#include <filesystem>
#include <variant>
#include <vector>
namespace henpeck::cli {
enum class NormalizeProjection { First, Second };
using NormalizeStep=std::variant<std::filesystem::path,NormalizeProjection>;
int normalize(const std::filesystem::path& source,const std::vector<NormalizeStep>& steps,
              const std::filesystem::path& output);
}
