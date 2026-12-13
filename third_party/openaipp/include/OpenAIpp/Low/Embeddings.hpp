/// @file OpenAIpp/Low/Embeddings.hpp
/// @brief Raw embeddings endpoint.
#pragma once

#include <string>

#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
inline std::string
embeddings_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_embedding_path, std::move (body_json));
}
} // namespace openapipp::low
