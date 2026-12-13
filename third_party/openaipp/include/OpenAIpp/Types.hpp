/// @file OpenAIpp/Types.hpp
/// @brief Strong identifiers, usage, metadata and pagination primitives.
#pragma once

#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <OpenAIpp/Error.hpp>
#include <OpenAIpp/Json.hpp>

namespace openapipp::core
{
/// @brief A string identifier tagged with its resource kind.
template <class Tag> class StrongId
{
public:
  StrongId () = default;
  explicit StrongId (std::string value) : value_ (std::move (value)) {}

  [[nodiscard]] const std::string &
  value () const noexcept
  {
    return value_;
  }

  [[nodiscard]] bool
  empty () const noexcept
  {
    return value_.empty ();
  }

  explicit operator bool () const noexcept { return !empty (); }

  [[nodiscard]] std::string
  str () const
  {
    return value_;
  }

  auto operator<=> (const StrongId &) const = default;

private:
  std::string value_;
};

/// @brief Identifier tags; never construct these directly.
struct ModelIdTag
{
};
struct ResponseIdTag
{
};
struct FileIdTag
{
};
struct UploadIdTag
{
};
struct VectorStoreIdTag
{
};
struct BatchIdTag
{
};
struct ConversationIdTag
{
};
struct AssistantIdTag
{
};
struct ThreadIdTag
{
};
struct RunIdTag
{
};
struct OrganizationIdTag
{
};
struct ProjectIdTag
{
};
struct RequestIdTag
{
};
struct MessageIdTag
{
};

using ModelId = StrongId<ModelIdTag>;
using ResponseId = StrongId<ResponseIdTag>;
using FileId = StrongId<FileIdTag>;
using UploadId = StrongId<UploadIdTag>;
using VectorStoreId = StrongId<VectorStoreIdTag>;
using BatchId = StrongId<BatchIdTag>;
using ConversationId = StrongId<ConversationIdTag>;
using AssistantId = StrongId<AssistantIdTag>;
using ThreadId = StrongId<ThreadIdTag>;
using RunId = StrongId<RunIdTag>;
using OrganizationId = StrongId<OrganizationIdTag>;
using ProjectId = StrongId<ProjectIdTag>;
using RequestId = StrongId<RequestIdTag>;
using MessageId = StrongId<MessageIdTag>;

template <class Tag>
void
to_json (json &target, const StrongId<Tag> &id)
{
  target = id.value ();
}

template <class Tag>
void
from_json (const json &source, StrongId<Tag> &id)
{
  if (!source.is_string ())
    throw JsonError ("expected a string resource identifier");
  id = StrongId<Tag> (source.get<std::string> ());
}

/// @brief Token accounting shared by chat, responses and embeddings.
struct Usage
{
  int input_tokens = 0;
  int output_tokens = 0;
  int total_tokens = 0;
  std::optional<int> cached_tokens;
  std::optional<int> reasoning_tokens;
  json details = json::object ();

  static Usage
  from_json (const json &source)
  {
    if (!source.is_object ())
      throw JsonError ("usage must be a JSON object");
    Usage usage;
    usage.input_tokens = source.value ("input_tokens", 0);
    usage.output_tokens = source.value ("output_tokens", 0);
    usage.total_tokens = source.value ("total_tokens", 0);

    auto cached_from = [&source] (const char *key) -> std::optional<int> {
      const auto details = source.find (key);
      if (details == source.end () || !details->is_object ())
        return std::nullopt;
      return details->value ("cached_tokens", 0);
    };
    usage.cached_tokens = cached_from ("input_tokens_details");
    if (!usage.cached_tokens)
      usage.cached_tokens = cached_from ("prompt_tokens_details");

    const auto output_details = source.find ("output_tokens_details");
    if (output_details != source.end () && output_details->is_object ())
      usage.reasoning_tokens = output_details->value ("reasoning_tokens", 0);

    if (source.find ("details") != source.end ())
      usage.details = source.at ("details");
    else
      usage.details = source;
    return usage;
  }
};

inline void
to_json (json &target, const Usage &usage)
{
  target = json::object ();
  target["input_tokens"] = usage.input_tokens;
  target["output_tokens"] = usage.output_tokens;
  target["total_tokens"] = usage.total_tokens;
  if (usage.cached_tokens)
    target["input_tokens_details"] = { { "cached_tokens",
                                         *usage.cached_tokens } };
  if (usage.reasoning_tokens)
    target["output_tokens_details"] = { { "reasoning_tokens",
                                          *usage.reasoning_tokens } };
}

inline void
from_json (const json &source, Usage &usage)
{
  usage = Usage::from_json (source);
}

/// @brief Result of a delete endpoint.
struct DeletedObject
{
  std::string id;
  std::string object;
  bool deleted = false;
  json raw;

  static DeletedObject
  from_json (const json &source)
  {
    if (!source.is_object ())
      throw JsonError ("deleted object must be a JSON object");
    DeletedObject out;
    out.id = source.value ("id", "");
    out.object = source.value ("object", "");
    out.deleted = source.value ("deleted", false);
    out.raw = source;
    return out;
  }
};

inline void
to_json (json &target, const DeletedObject &value)
{
  target = { { "id", value.id }, { "object", value.object },
             { "deleted", value.deleted } };
}

inline void
from_json (const json &source, DeletedObject &value)
{
  value = DeletedObject::from_json (source);
}

/// @brief Free-form string metadata accepted by several endpoints.
using Metadata = std::map<std::string, std::string>;

/// @brief A cursor-paginated collection.
template <class T> struct Page
{
  std::vector<T> data;
  bool has_more = false;
  std::optional<std::string> first_id;
  std::optional<std::string> last_id;
  json raw;

  static Page
  from_json (const json &source)
  {
    if (!source.is_object ())
      throw JsonError ("page must be a JSON object");
    const auto items = source.find ("data");
    if (items == source.end () || !items->is_array ())
      throw JsonError ("page is missing a data array");
    Page page;
    page.data.reserve (items->size ());
    for (const auto &item : *items)
      {
        if constexpr (requires (const json &value) { T::from_json (value); })
          page.data.push_back (T::from_json (item));
        else
          page.data.push_back (item.get<T> ());
      }
    page.has_more = source.value ("has_more", false);
    if (source.contains ("first_id") && !source.at ("first_id").is_null ())
      page.first_id = source.at ("first_id").get<std::string> ();
    if (source.contains ("last_id") && !source.at ("last_id").is_null ())
      page.last_id = source.at ("last_id").get<std::string> ();
    page.raw = source;
    return page;
  }
};

template <class T>
void
to_json (json &target, const Page<T> &page)
{
  target = json::object ();
  target["data"] = json::array ();
  for (const auto &item : page.data)
    target["data"].push_back (json (item));
  target["has_more"] = page.has_more;
  if (page.first_id)
    target["first_id"] = *page.first_id;
  if (page.last_id)
    target["last_id"] = *page.last_id;
}

template <class T>
void
from_json (const json &source, Page<T> &page)
{
  page = Page<T>::from_json (source);
}

/// @brief Decode a page with nlohmann/conversion errors mapped to JsonError.
template <class T>
Page<T>
page_from_json (const json &source)
{
  try
    {
      return Page<T>::from_json (source);
    }
  catch (const JsonError &)
    {
      throw;
    }
  catch (const std::exception &error)
    {
      throw JsonError (std::string ("failed to decode page: ")
                       + error.what ());
    }
}
} // namespace openapipp::core

namespace std
{
template <class Tag> struct hash<openapipp::core::StrongId<Tag>>
{
  std::size_t
  operator() (const openapipp::core::StrongId<Tag> &id) const noexcept
  {
    return std::hash<std::string>{}(id.value ());
  }
};
} // namespace std
