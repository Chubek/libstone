/// @file OpenAIpp/Version.hpp
/// @brief Version and identity constants for the OpenAIpp client.
#pragma once

#include <string_view>

namespace openapipp::core
{
/// @brief Semantic version of this library.
inline constexpr std::string_view kVersion = "0.2.0";

/// @brief Default User-Agent sent with every request.
inline constexpr std::string_view kDefaultUserAgent = "OpenAIpp/0.2.0";

/// @brief Default OpenAI API base URL.
inline constexpr std::string_view kDefaultBaseUrl = "https://api.openai.com/v1";
} // namespace openapipp::core
