/// @file OpenAIpp/Environment.hpp
/// @brief Safe, centralized environment-variable access.
#pragma once

#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace openapipp::core::env
{
/// @brief Read an environment variable into an owned string.
///
/// Performs exactly one lookup and never stores the pointer returned by
/// std::getenv, so concurrent environment mutation cannot leave a dangling
/// reference. An empty name is treated as absent.
inline std::optional<std::string>
get (std::string_view name)
{
  if (name.empty ())
    return std::nullopt;
  const std::string key (name);
  if (const char *value = std::getenv (key.c_str ()))
    return std::string (value);
  return std::nullopt;
}

/// @brief Read an environment variable or return @p fallback.
inline std::string
get_or (std::string_view name, std::string_view fallback)
{
  if (auto value = get (name))
    return *value;
  return std::string (fallback);
}

/// @brief Whether the variable is present, even if empty.
inline bool
is_set (std::string_view name)
{
  return get (name).has_value ();
}
} // namespace openapipp::core::env
