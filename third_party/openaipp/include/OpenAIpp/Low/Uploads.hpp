/// @file OpenAIpp/Low/Uploads.hpp
/// @brief Raw large-file upload endpoints.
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
uploads_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_upload_path, std::move (body_json));
}

inline std::string
uploads_add_part (HttpClient &http, std::string_view upload_id,
                  http::MultipartForm form)
{
  if (upload_id.empty ())
    throw std::invalid_argument ("upload_id must not be empty");
  return http.post_multipart (
      fill_path (generated::add_upload_part_path,
                 { { "upload_id", upload_id } }),
      std::move (form));
}

inline std::string
uploads_complete (HttpClient &http, std::string_view upload_id,
                  std::string body_json)
{
  if (upload_id.empty ())
    throw std::invalid_argument ("upload_id must not be empty");
  return http.post (fill_path (generated::complete_upload_path,
                               { { "upload_id", upload_id } }),
                    std::move (body_json));
}

inline std::string
uploads_cancel (HttpClient &http, std::string_view upload_id)
{
  if (upload_id.empty ())
    throw std::invalid_argument ("upload_id must not be empty");
  return http.post (fill_path (generated::cancel_upload_path,
                               { { "upload_id", upload_id } }),
                    "{}");
}
} // namespace openapipp::low
