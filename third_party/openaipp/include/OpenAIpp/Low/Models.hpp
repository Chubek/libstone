/// @file OpenAIpp/Low/Models.hpp
/// @brief Raw model endpoints.
#pragma once

#include <string>
#include <string_view>

#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
inline std::string
models_list (HttpClient &http, core::QueryParams query = {})
{
  return http.get (generated::list_models_path, std::move (query));
}

inline std::string
models_retrieve (HttpClient &http, std::string_view model)
{
  if (model.empty ())
    throw std::invalid_argument ("model must not be empty");
  return http.get (fill_path (generated::retrieve_model_path,
                              { { "model", model } }));
}

inline std::string
models_delete (HttpClient &http, std::string_view model)
{
  if (model.empty ())
    throw std::invalid_argument ("model must not be empty");
  return http.del (fill_path (generated::delete_model_path,
                              { { "model", model } }));
}
} // namespace openapipp::low
