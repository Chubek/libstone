/// @file OpenAIpp/High/Conversations.hpp
/// @brief Typed Conversations API models.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/High/Responses.hpp>
#include <OpenAIpp/Types.hpp>
#include <OpenAIpp/Url.hpp>

namespace openapipp::high
{
struct Conversation
{
  core::ConversationId id;
  std::string object;
  std::int64_t created_at = 0;
  core::Metadata metadata;
  core::json raw;

  static Conversation
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      Conversation conversation;
      conversation.id
          = core::ConversationId (source.at ("id").get<std::string> ());
      conversation.object = source.value ("object", "conversation");
      conversation.created_at = source.value ("created_at", std::int64_t{ 0 });
      if (source.contains ("metadata") && source.at ("metadata").is_object ())
        conversation.metadata
            = source.at ("metadata").get<core::Metadata> ();
      conversation.raw = source;
      return conversation;
    });
  }
};

inline void
to_json (core::json &target, const Conversation &conversation)
{
  target = { { "id", conversation.id.value () },
             { "object", conversation.object },
             { "created_at", conversation.created_at } };
  if (!conversation.metadata.empty ())
    target["metadata"] = conversation.metadata;
}

inline void
from_json (const core::json &source, Conversation &conversation)
{
  conversation = Conversation::from_json (source);
}

using ConversationPage = core::Page<Conversation>;
using ConversationItem = InputItem;
using ConversationItemPage = InputItemPage;

/// @brief Additional fields to include when creating, listing or retrieving items.
struct ConversationItemOptions
{
  std::vector<std::string> include;

  [[nodiscard]] core::QueryParams
  to_query (core::QueryParams query = {}) const
  {
    for (const auto &field : include)
      query.push_back ({ "include", field });
    return query;
  }
};

struct ConversationCreateRequest
{
  core::Metadata metadata;
  std::vector<InputItem> items;
  core::json extra = core::json::object ();

  [[nodiscard]] core::json
  to_json () const
  {
    core::json body = core::json::object ();
    if (!metadata.empty ())
      body["metadata"] = metadata;
    if (!items.empty ())
      {
        body["items"] = core::json::array ();
        for (const auto &item : items)
          {
            core::json encoded;
            high::to_json (encoded, item);
            body["items"].push_back (std::move (encoded));
          }
      }
    for (const auto &item : extra.items ())
      body[item.key ()] = item.value ();
    return body;
  }
};

struct ConversationUpdateRequest
{
  core::Metadata metadata;
  core::json extra = core::json::object ();

  [[nodiscard]] core::json
  to_json () const
  {
    core::json body = { { "metadata", metadata } };
    for (const auto &item : extra.items ())
      body[item.key ()] = item.value ();
    return body;
  }
};
} // namespace openapipp::high
