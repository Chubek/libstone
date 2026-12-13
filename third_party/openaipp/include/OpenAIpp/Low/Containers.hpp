/// @file OpenAIpp/Low/Containers.hpp
/// @brief Raw container and container-file resource endpoints.
#pragma once

#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <OpenAIpp/Json.hpp>
#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
/// @brief List containers with optional limit, order, after and name filters.
inline std::string
containers_list (HttpClient &http, core::QueryParams query = {})
{
  return http.get (generated::list_containers_path, std::move (query));
}

inline std::string
containers_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_container_path, std::move (body_json));
}

inline std::string
containers_retrieve (HttpClient &http, std::string_view container_id)
{
  if (container_id.empty ())
    throw std::invalid_argument ("container_id must not be empty");
  return http.get (fill_path (generated::retrieve_container_path,
                             { { "container_id", container_id } }));
}

inline std::string
containers_delete (HttpClient &http, std::string_view container_id)
{
  if (container_id.empty ())
    throw std::invalid_argument ("container_id must not be empty");
  return http.del (fill_path (generated::delete_container_path,
                             { { "container_id", container_id } }));
}

/// @brief List container files with optional limit, order and after filters.
inline std::string
container_files_list (HttpClient &http, std::string_view container_id,
                      core::QueryParams query = {})
{
  if (container_id.empty ())
    throw std::invalid_argument ("container_id must not be empty");
  return http.get (fill_path (generated::list_container_files_path,
                             { { "container_id", container_id } }),
                   std::move (query));
}

/// @brief Attach an existing file by ID using a JSON request.
inline std::string
container_files_create (HttpClient &http, std::string_view container_id,
                        std::string_view file_id)
{
  if (container_id.empty ())
    throw std::invalid_argument ("container_id must not be empty");
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.post (fill_path (generated::create_container_file_path,
                              { { "container_id", container_id } }),
                    "{\"file_id\":" + core::json_string (file_id) + "}");
}

inline std::string
container_files_create (HttpClient &http, std::string_view container_id,
                        http::MultipartForm form)
{
  if (container_id.empty ())
    throw std::invalid_argument ("container_id must not be empty");
  return http.post_multipart (
      fill_path (generated::create_container_file_path,
                 { { "container_id", container_id } }),
      std::move (form));
}

/// @brief Upload raw file bytes as the multipart file part.
inline std::string
container_files_create (HttpClient &http, std::string_view container_id,
                        std::string_view filename, std::string content,
                        std::string_view content_type
                        = "application/octet-stream")
{
  http::MultipartForm form;
  form.files.push_back ({ "file", std::string (filename),
                          std::move (content), std::string (content_type) });
  return container_files_create (http, container_id, std::move (form));
}

inline std::string
container_files_retrieve (HttpClient &http, std::string_view container_id,
                          std::string_view file_id)
{
  if (container_id.empty ())
    throw std::invalid_argument ("container_id must not be empty");
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.get (fill_path (generated::retrieve_container_file_path,
                             { { "container_id", container_id },
                               { "file_id", file_id } }));
}

inline std::string
container_files_delete (HttpClient &http, std::string_view container_id,
                        std::string_view file_id)
{
  if (container_id.empty ())
    throw std::invalid_argument ("container_id must not be empty");
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.del (fill_path (generated::delete_container_file_path,
                             { { "container_id", container_id },
                               { "file_id", file_id } }));
}

/// @brief Retrieve the raw file content, preserving embedded NUL bytes.
inline std::string
container_files_content (HttpClient &http, std::string_view container_id,
                         std::string_view file_id)
{
  if (container_id.empty ())
    throw std::invalid_argument ("container_id must not be empty");
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.get_bytes (
      fill_path (generated::retrieve_container_file_content_path,
                 { { "container_id", container_id },
                   { "file_id", file_id } }));
}
} // namespace openapipp::low
