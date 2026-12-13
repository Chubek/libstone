/// @file OpenAIpp/Low/Moderations.hpp
/// @brief Raw moderation endpoint.
#pragma once

#include <string>

#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
inline std::string
moderations_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_moderation_path, std::move (body_json));
}
} // namespace openapipp::low
