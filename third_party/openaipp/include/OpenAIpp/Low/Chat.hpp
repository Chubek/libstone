/// @file OpenAIpp/Low/Chat.hpp
/// @brief Raw Chat Completions endpoints, including stored completions.
#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
inline std::string
chat_completions_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_chat_completion_path,
                    std::move (body_json));
}

inline std::string
chat_completions_list (HttpClient &http, core::QueryParams query = {})
{
  return http.get (generated::list_chat_completions_path, std::move (query));
}

inline std::string
chat_completions_retrieve (HttpClient &http, std::string_view completion_id)
{
  if (completion_id.empty ())
    throw std::invalid_argument ("completion_id must not be empty");
  return http.get (fill_path (generated::get_chat_completion_path,
                              { { "completion_id", completion_id } }));
}

inline std::string
chat_completions_update (HttpClient &http, std::string_view completion_id,
                         std::string body_json)
{
  if (completion_id.empty ())
    throw std::invalid_argument ("completion_id must not be empty");
  return http.post (fill_path (generated::update_chat_completion_path,
                               { { "completion_id", completion_id } }),
                    std::move (body_json));
}

inline std::string
chat_completions_delete (HttpClient &http, std::string_view completion_id)
{
  if (completion_id.empty ())
    throw std::invalid_argument ("completion_id must not be empty");
  return http.del (fill_path (generated::delete_chat_completion_path,
                              { { "completion_id", completion_id } }));
}

inline std::string
chat_completions_messages (HttpClient &http, std::string_view completion_id,
                           core::QueryParams query = {})
{
  if (completion_id.empty ())
    throw std::invalid_argument ("completion_id must not be empty");
  return http.get (fill_path (generated::get_chat_completion_messages_path,
                              { { "completion_id", completion_id } }),
                   std::move (query));
}
} // namespace openapipp::low
