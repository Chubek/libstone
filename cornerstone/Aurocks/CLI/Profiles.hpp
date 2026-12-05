#pragma once

#include <string>
#include <string_view>

namespace aurocks::cli {

bool expandProfile(const std::string& profile, const std::string& directory,
                   std::string_view input, std::string& output);

} // namespace aurocks::cli
