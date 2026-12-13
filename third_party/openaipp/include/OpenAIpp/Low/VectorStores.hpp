/// @file OpenAIpp/Low/VectorStores.hpp
/// @brief Raw vector store, file and file-batch endpoints.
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
vector_stores_list (HttpClient &http, core::QueryParams query = {})
{
  return http.get (generated::list_vector_stores_path, std::move (query));
}

inline std::string
vector_stores_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_vector_store_path, std::move (body_json));
}

inline std::string
vector_stores_retrieve (HttpClient &http, std::string_view vector_store_id)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  return http.get (fill_path (generated::get_vector_store_path,
                              { { "vector_store_id", vector_store_id } }));
}

inline std::string
vector_stores_modify (HttpClient &http, std::string_view vector_store_id,
                      std::string body_json)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  return http.post (fill_path (generated::modify_vector_store_path,
                               { { "vector_store_id", vector_store_id } }),
                    std::move (body_json));
}

inline std::string
vector_stores_delete (HttpClient &http, std::string_view vector_store_id)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  return http.del (fill_path (generated::delete_vector_store_path,
                              { { "vector_store_id", vector_store_id } }));
}

inline std::string
vector_stores_search (HttpClient &http, std::string_view vector_store_id,
                      std::string body_json)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  return http.post (fill_path (generated::search_vector_store_path,
                               { { "vector_store_id", vector_store_id } }),
                    std::move (body_json));
}

inline std::string
vector_store_files_list (HttpClient &http, std::string_view vector_store_id,
                         core::QueryParams query = {})
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  return http.get (fill_path (generated::list_vector_store_files_path,
                              { { "vector_store_id", vector_store_id } }),
                   std::move (query));
}

inline std::string
vector_store_files_create (HttpClient &http, std::string_view vector_store_id,
                           std::string body_json)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  return http.post (fill_path (generated::create_vector_store_file_path,
                               { { "vector_store_id", vector_store_id } }),
                    std::move (body_json));
}

inline std::string
vector_store_files_retrieve (HttpClient &http,
                             std::string_view vector_store_id,
                             std::string_view file_id)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.get (fill_path (generated::get_vector_store_file_path,
                              { { "vector_store_id", vector_store_id },
                                { "file_id", file_id } }));
}

inline std::string
vector_store_files_update (HttpClient &http, std::string_view vector_store_id,
                           std::string_view file_id, std::string body_json)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.post (
      fill_path (generated::update_vector_store_file_attributes_path,
                 { { "vector_store_id", vector_store_id },
                   { "file_id", file_id } }),
      std::move (body_json));
}

inline std::string
vector_store_files_delete (HttpClient &http, std::string_view vector_store_id,
                           std::string_view file_id)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.del (fill_path (generated::delete_vector_store_file_path,
                              { { "vector_store_id", vector_store_id },
                                { "file_id", file_id } }));
}

inline std::string
vector_store_files_content (HttpClient &http, std::string_view vector_store_id,
                            std::string_view file_id)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  if (file_id.empty ())
    throw std::invalid_argument ("file_id must not be empty");
  return http.get_bytes (
      fill_path (generated::retrieve_vector_store_file_content_path,
                 { { "vector_store_id", vector_store_id },
                   { "file_id", file_id } }));
}

inline std::string
vector_store_file_batches_create (HttpClient &http,
                                  std::string_view vector_store_id,
                                  std::string body_json)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  return http.post (
      fill_path (generated::create_vector_store_file_batch_path,
                 { { "vector_store_id", vector_store_id } }),
      std::move (body_json));
}

inline std::string
vector_store_file_batches_retrieve (HttpClient &http,
                                    std::string_view vector_store_id,
                                    std::string_view batch_id)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  if (batch_id.empty ())
    throw std::invalid_argument ("batch_id must not be empty");
  return http.get (fill_path (generated::get_vector_store_file_batch_path,
                              { { "vector_store_id", vector_store_id },
                                { "batch_id", batch_id } }));
}

inline std::string
vector_store_file_batches_cancel (HttpClient &http,
                                  std::string_view vector_store_id,
                                  std::string_view batch_id)
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  if (batch_id.empty ())
    throw std::invalid_argument ("batch_id must not be empty");
  return http.post (fill_path (generated::cancel_vector_store_file_batch_path,
                               { { "vector_store_id", vector_store_id },
                                 { "batch_id", batch_id } }),
                    "{}");
}

inline std::string
vector_store_file_batches_list_files (HttpClient &http,
                                      std::string_view vector_store_id,
                                      std::string_view batch_id,
                                      core::QueryParams query = {})
{
  if (vector_store_id.empty ())
    throw std::invalid_argument ("vector_store_id must not be empty");
  if (batch_id.empty ())
    throw std::invalid_argument ("batch_id must not be empty");
  return http.get (
      fill_path (generated::list_files_in_vector_store_batch_path,
                 { { "vector_store_id", vector_store_id },
                   { "batch_id", batch_id } }),
      std::move (query));
}
} // namespace openapipp::low
