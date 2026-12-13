/// @file OpenAIpp/High/VectorStores.hpp
/// @brief Typed vector store, file, batch and search models.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/Types.hpp>

namespace openapipp::high
{
enum class VectorStoreStatus
{
  completed,
  in_progress,
  expired,
  unknown
};

inline VectorStoreStatus
vector_store_status_from_string (std::string_view value)
{
  if (value == "completed")
    return VectorStoreStatus::completed;
  if (value == "in_progress")
    return VectorStoreStatus::in_progress;
  if (value == "expired")
    return VectorStoreStatus::expired;
  return VectorStoreStatus::unknown;
}

inline std::string_view
to_string (VectorStoreStatus status)
{
  switch (status)
    {
    case VectorStoreStatus::completed:
      return "completed";
    case VectorStoreStatus::in_progress:
      return "in_progress";
    case VectorStoreStatus::expired:
      return "expired";
    case VectorStoreStatus::unknown:
      return "unknown";
    }
  return "unknown";
}

struct VectorStoreFileCounts
{
  int in_progress = 0;
  int completed = 0;
  int failed = 0;
  int cancelled = 0;
  int total = 0;

  static VectorStoreFileCounts
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      VectorStoreFileCounts counts;
      counts.in_progress = source.value ("in_progress", 0);
      counts.completed = source.value ("completed", 0);
      counts.failed = source.value ("failed", 0);
      counts.cancelled = source.value ("cancelled", 0);
      counts.total = source.value ("total", 0);
      return counts;
    });
  }
};

inline void
to_json (core::json &target, const VectorStoreFileCounts &counts)
{
  target = { { "in_progress", counts.in_progress },
             { "completed", counts.completed },
             { "failed", counts.failed },
             { "cancelled", counts.cancelled },
             { "total", counts.total } };
}

inline void
from_json (const core::json &source, VectorStoreFileCounts &counts)
{
  counts = VectorStoreFileCounts::from_json (source);
}

struct VectorStore
{
  core::VectorStoreId id;
  std::string object;
  std::int64_t created_at = 0;
  std::string name;
  VectorStoreStatus status = VectorStoreStatus::unknown;
  std::int64_t usage_bytes = 0;
  VectorStoreFileCounts file_counts;
  core::Metadata metadata;
  core::json raw;

  static VectorStore
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      VectorStore store;
      store.id = core::VectorStoreId (source.at ("id").get<std::string> ());
      store.object = source.value ("object", "vector_store");
      store.created_at = source.value ("created_at", std::int64_t{ 0 });
      store.name = source.value ("name", "");
      store.status
          = vector_store_status_from_string (source.value ("status", ""));
      store.usage_bytes = source.value ("usage_bytes", std::int64_t{ 0 });
      if (source.contains ("file_counts"))
        store.file_counts
            = VectorStoreFileCounts::from_json (source.at ("file_counts"));
      if (source.contains ("metadata") && source.at ("metadata").is_object ())
        store.metadata = source.at ("metadata").get<core::Metadata> ();
      store.raw = source;
      return store;
    });
  }
};

inline void
to_json (core::json &target, const VectorStore &store)
{
  target = { { "id", store.id.value () },
             { "object", store.object },
             { "created_at", store.created_at },
             { "name", store.name },
             { "status", std::string (to_string (store.status)) },
             { "usage_bytes", store.usage_bytes },
             { "file_counts", store.file_counts } };
  if (!store.metadata.empty ())
    target["metadata"] = store.metadata;
}

inline void
from_json (const core::json &source, VectorStore &store)
{
  store = VectorStore::from_json (source);
}

using VectorStorePage = core::Page<VectorStore>;

struct VectorStoreFile
{
  core::FileId id;
  std::string object;
  std::int64_t created_at = 0;
  std::string vector_store_id;
  std::string status;
  std::int64_t usage_bytes = 0;
  core::json last_error;
  core::json attributes;
  core::json raw;

  static VectorStoreFile
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      VectorStoreFile file;
      file.id = core::FileId (source.at ("id").get<std::string> ());
      file.object = source.value ("object", "vector_store.file");
      file.created_at = source.value ("created_at", std::int64_t{ 0 });
      file.vector_store_id = source.value ("vector_store_id", "");
      file.status = source.value ("status", "");
      file.usage_bytes = source.value ("usage_bytes", std::int64_t{ 0 });
      if (source.contains ("last_error"))
        file.last_error = source.at ("last_error");
      if (source.contains ("attributes"))
        file.attributes = source.at ("attributes");
      file.raw = source;
      return file;
    });
  }
};

inline void
to_json (core::json &target, const VectorStoreFile &file)
{
  target = { { "id", file.id.value () },
             { "object", file.object },
             { "created_at", file.created_at },
             { "vector_store_id", file.vector_store_id },
             { "status", file.status },
             { "usage_bytes", file.usage_bytes } };
  if (!file.attributes.is_null ())
    target["attributes"] = file.attributes;
}

inline void
from_json (const core::json &source, VectorStoreFile &file)
{
  file = VectorStoreFile::from_json (source);
}

using VectorStoreFilePage = core::Page<VectorStoreFile>;

struct VectorStoreFileBatch
{
  std::string id;
  std::string object;
  std::int64_t created_at = 0;
  std::string vector_store_id;
  std::string status;
  VectorStoreFileCounts file_counts;
  core::json raw;

  static VectorStoreFileBatch
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      VectorStoreFileBatch batch;
      batch.id = source.at ("id").get<std::string> ();
      batch.object = source.value ("object", "vector_store.files_batch");
      batch.created_at = source.value ("created_at", std::int64_t{ 0 });
      batch.vector_store_id = source.value ("vector_store_id", "");
      batch.status = source.value ("status", "");
      if (source.contains ("file_counts"))
        batch.file_counts
            = VectorStoreFileCounts::from_json (source.at ("file_counts"));
      batch.raw = source;
      return batch;
    });
  }
};

struct VectorStoreCreateRequest
{
  std::string name;
  core::json file_ids = core::json::array ();
  std::optional<std::int64_t> expires_after_days;
  core::Metadata metadata;
  core::json extra = core::json::object ();

  [[nodiscard]] core::json
  to_json () const
  {
    core::json body = core::json::object ();
    if (!name.empty ())
      body["name"] = name;
    if (!file_ids.empty ())
      body["file_ids"] = file_ids;
    if (expires_after_days)
      body["expires_after"] = { { "anchor", "last_active_at" },
                                { "days", *expires_after_days } };
    if (!metadata.empty ())
      body["metadata"] = metadata;
    for (const auto &item : extra.items ())
      body[item.key ()] = item.value ();
    return body;
  }
};

struct VectorStoreSearchRequest
{
  std::variant<std::string, std::vector<std::string>> query = std::string{};
  std::optional<int> max_num_results;
  core::json filters;
  core::json ranking_options;
  std::optional<bool> rewrite_query;
  core::json extra = core::json::object ();

  [[nodiscard]] core::json
  to_json () const
  {
    core::json body = core::json::object ();
    if (std::holds_alternative<std::string> (query))
      body["query"] = std::get<std::string> (query);
    else
      body["query"] = std::get<std::vector<std::string>> (query);
    if (max_num_results)
      body["max_num_results"] = *max_num_results;
    if (!filters.is_null ())
      body["filters"] = filters;
    if (!ranking_options.is_null ())
      body["ranking_options"] = ranking_options;
    if (rewrite_query)
      body["rewrite_query"] = *rewrite_query;
    for (const auto &item : extra.items ())
      body[item.key ()] = item.value ();
    return body;
  }
};

struct VectorStoreSearchResult
{
  std::string file_id;
  std::string filename;
  double score = 0.0;
  core::json attributes;
  core::json content;
  core::json raw;

  static VectorStoreSearchResult
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      VectorStoreSearchResult result;
      result.file_id = source.value ("file_id", "");
      result.filename = source.value ("filename", "");
      result.score = source.value ("score", 0.0);
      if (source.contains ("attributes"))
        result.attributes = source.at ("attributes");
      if (source.contains ("content"))
        result.content = source.at ("content");
      result.raw = source;
      return result;
    });
  }
};

struct VectorStoreSearchResponse
{
  std::vector<VectorStoreSearchResult> data;
  bool has_more = false;
  std::string search_query;
  core::json raw;

  static VectorStoreSearchResponse
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      VectorStoreSearchResponse response;
      if (source.contains ("data"))
        for (const auto &item : source.at ("data"))
          response.data.push_back (VectorStoreSearchResult::from_json (item));
      response.has_more = source.value ("has_more", false);
      response.search_query = source.value ("search_query", "");
      response.raw = source;
      return response;
    });
  }
};
} // namespace openapipp::high
