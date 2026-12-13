/// @file OpenAIpp/Low/Batches.hpp
/// @brief Raw Batch API endpoints.
#pragma once

#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
inline std::string
batches_list (HttpClient &http, core::QueryParams query = {})
{
  return http.get (generated::list_batches_path, std::move (query));
}

inline std::string
batches_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_batch_path, std::move (body_json));
}

inline std::string
batches_retrieve (HttpClient &http, std::string_view batch_id)
{
  if (batch_id.empty ())
    throw std::invalid_argument ("batch_id must not be empty");
  return http.get (fill_path (generated::retrieve_batch_path,
                              { { "batch_id", batch_id } }));
}

inline std::string
batches_cancel (HttpClient &http, std::string_view batch_id)
{
  if (batch_id.empty ())
    throw std::invalid_argument ("batch_id must not be empty");
  return http.post (fill_path (generated::cancel_batch_path,
                               { { "batch_id", batch_id } }),
                    "{}");
}
} // namespace openapipp::low
