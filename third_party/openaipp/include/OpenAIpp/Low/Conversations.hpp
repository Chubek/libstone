/// @file OpenAIpp/Low/Conversations.hpp
/// @brief Raw Conversations API endpoints.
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
conversations_create (HttpClient &http, std::string body_json = "{}")
{
  return http.post (generated::create_conversation_path, std::move (body_json));
}

inline std::string
conversations_retrieve (HttpClient &http, std::string_view conversation_id)
{
  if (conversation_id.empty ())
    throw std::invalid_argument ("conversation_id must not be empty");
  return http.get (fill_path (generated::get_conversation_path,
                              { { "conversation_id", conversation_id } }));
}

inline std::string
conversations_update (HttpClient &http, std::string_view conversation_id,
                      std::string body_json)
{
  if (conversation_id.empty ())
    throw std::invalid_argument ("conversation_id must not be empty");
  return http.post (fill_path (generated::update_conversation_path,
                               { { "conversation_id", conversation_id } }),
                    std::move (body_json));
}

inline std::string
conversations_delete (HttpClient &http, std::string_view conversation_id)
{
  if (conversation_id.empty ())
    throw std::invalid_argument ("conversation_id must not be empty");
  return http.del (fill_path (generated::delete_conversation_path,
                              { { "conversation_id", conversation_id } }));
}

inline std::string
conversations_items_create (HttpClient &http,
                            std::string_view conversation_id,
                            std::string body_json, core::QueryParams query = {})
{
  if (conversation_id.empty ())
    throw std::invalid_argument ("conversation_id must not be empty");
  return http.post (
      fill_path (generated::create_conversation_items_path,
                 { { "conversation_id", conversation_id } }),
      std::move (body_json), std::move (query));
}

inline std::string
conversations_items_list (HttpClient &http, std::string_view conversation_id,
                          core::QueryParams query = {})
{
  if (conversation_id.empty ())
    throw std::invalid_argument ("conversation_id must not be empty");
  return http.get (
      fill_path (generated::list_conversation_items_path,
                 { { "conversation_id", conversation_id } }),
      std::move (query));
}

inline std::string
conversations_items_retrieve (HttpClient &http,
                              std::string_view conversation_id,
                              std::string_view item_id,
                              core::QueryParams query = {})
{
  if (conversation_id.empty ())
    throw std::invalid_argument ("conversation_id must not be empty");
  if (item_id.empty ())
    throw std::invalid_argument ("item_id must not be empty");
  return http.get (fill_path (generated::get_conversation_item_path,
                              { { "conversation_id", conversation_id },
                                { "item_id", item_id } }),
                   std::move (query));
}

inline std::string
conversations_items_delete (HttpClient &http,
                            std::string_view conversation_id,
                            std::string_view item_id)
{
  if (conversation_id.empty ())
    throw std::invalid_argument ("conversation_id must not be empty");
  if (item_id.empty ())
    throw std::invalid_argument ("item_id must not be empty");
  return http.del (fill_path (generated::delete_conversation_item_path,
                              { { "conversation_id", conversation_id },
                                { "item_id", item_id } }));
}
} // namespace openapipp::low
