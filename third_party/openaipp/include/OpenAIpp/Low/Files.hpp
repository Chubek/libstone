/// @file OpenAIpp/Low/Files.hpp
/// @brief Raw file endpoints including multipart upload and binary download.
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
files_list (HttpClient &http, core::QueryParams query = {})
{
  return http.get (generated::list_files_path, std::move (query));
}

inline std::string
files_retrieve (HttpClient &http, std::string_view file_id)
{
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.get (
      fill_path (generated::retrieve_file_path, { { "file_id", file_id } }));
}

inline std::string
files_content (HttpClient &http, std::string_view file_id)
{
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.get_bytes (
      fill_path (generated::download_file_path, { { "file_id", file_id } }));
}

inline std::string
files_delete (HttpClient &http, std::string_view file_id)
{
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.del (
      fill_path (generated::delete_file_path, { { "file_id", file_id } }));
}

inline std::string
files_upload (HttpClient &http, http::MultipartForm form)
{
  return http.post_multipart (generated::create_file_path, std::move (form));
}

inline std::string
files_upload (HttpClient &http, std::string_view filename,
              std::string content, std::string_view purpose = "user_data",
              std::string_view content_type = "application/octet-stream")
{
  http::MultipartForm form;
  form.fields.push_back ({ "purpose", std::string (purpose) });
  form.files.push_back ({ "file", std::string (filename),
                          std::move (content), std::string (content_type) });
  return files_upload (http, std::move (form));
}
} // namespace openapipp::low
