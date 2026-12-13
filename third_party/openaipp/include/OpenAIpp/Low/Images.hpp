/// @file OpenAIpp/Low/Images.hpp
/// @brief Raw image endpoints.
#pragma once

#include <string>
#include <utility>

#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
inline std::string
images_generate (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_image_path, std::move (body_json));
}

inline std::string
images_edit (HttpClient &http, http::MultipartForm form)
{
  return http.post_multipart (generated::create_image_edit_path,
                              std::move (form));
}

/// @brief Edit images with a raw JSON request body.
inline std::string
images_edit_json (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_image_edit_path, std::move (body_json));
}

inline std::string
images_variation (HttpClient &http, http::MultipartForm form)
{
  return http.post_multipart (generated::create_image_variation_path,
                              std::move (form));
}
} // namespace openapipp::low
