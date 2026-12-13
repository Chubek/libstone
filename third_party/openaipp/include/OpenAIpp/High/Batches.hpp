/// @file OpenAIpp/High/Batches.hpp
/// @brief Typed Batch API models.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/Types.hpp>

namespace openapipp::high
{
enum class BatchStatus
{
  validating,
  failed,
  in_progress,
  finalizing,
  completed,
  expired,
  cancelling,
  cancelled,
  unknown
};

inline BatchStatus
batch_status_from_string (std::string_view value)
{
  if (value == "validating")
    return BatchStatus::validating;
  if (value == "failed")
    return BatchStatus::failed;
  if (value == "in_progress")
    return BatchStatus::in_progress;
  if (value == "finalizing")
    return BatchStatus::finalizing;
  if (value == "completed")
    return BatchStatus::completed;
  if (value == "expired")
    return BatchStatus::expired;
  if (value == "cancelling")
    return BatchStatus::cancelling;
  if (value == "cancelled")
    return BatchStatus::cancelled;
  return BatchStatus::unknown;
}

inline std::string_view
to_string (BatchStatus status)
{
  switch (status)
    {
    case BatchStatus::validating:
      return "validating";
    case BatchStatus::failed:
      return "failed";
    case BatchStatus::in_progress:
      return "in_progress";
    case BatchStatus::finalizing:
      return "finalizing";
    case BatchStatus::completed:
      return "completed";
    case BatchStatus::expired:
      return "expired";
    case BatchStatus::cancelling:
      return "cancelling";
    case BatchStatus::cancelled:
      return "cancelled";
    case BatchStatus::unknown:
      return "unknown";
    }
  return "unknown";
}

struct BatchRequestCounts
{
  int total = 0;
  int completed = 0;
  int failed = 0;

  static BatchRequestCounts
  from_json (const core::json &source)
  {
    BatchRequestCounts counts;
    counts.total = source.value ("total", 0);
    counts.completed = source.value ("completed", 0);
    counts.failed = source.value ("failed", 0);
    return counts;
  }
};

struct Batch
{
  core::BatchId id;
  std::string object;
  std::string endpoint;
  std::optional<core::json> errors;
  std::string input_file_id;
  std::string completion_window;
  BatchStatus status = BatchStatus::unknown;
  std::optional<std::string> output_file_id;
  std::optional<std::string> error_file_id;
  std::int64_t created_at = 0;
  std::optional<std::int64_t> in_progress_at;
  std::optional<std::int64_t> expires_at;
  std::optional<std::int64_t> finalizing_at;
  std::optional<std::int64_t> completed_at;
  std::optional<std::int64_t> failed_at;
  std::optional<std::int64_t> expired_at;
  std::optional<std::int64_t> cancelling_at;
  std::optional<std::int64_t> cancelled_at;
  BatchRequestCounts request_counts;
  core::Metadata metadata;
  core::json raw;

  static Batch
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      Batch batch;
      batch.id = core::BatchId (source.at ("id").get<std::string> ());
      batch.object = source.value ("object", "batch");
      batch.endpoint = source.value ("endpoint", "");
      if (source.contains ("errors"))
        batch.errors = source.at ("errors");
      batch.input_file_id = source.value ("input_file_id", "");
      batch.completion_window = source.value ("completion_window", "");
      batch.status = batch_status_from_string (source.value ("status", ""));
      if (source.contains ("output_file_id")
          && source.at ("output_file_id").is_string ())
        batch.output_file_id
            = source.at ("output_file_id").get<std::string> ();
      if (source.contains ("error_file_id")
          && source.at ("error_file_id").is_string ())
        batch.error_file_id = source.at ("error_file_id").get<std::string> ();
      batch.created_at = source.value ("created_at", std::int64_t{ 0 });
      auto timestamp = [&source] (const char *key,
                                          std::optional<std::int64_t> &out) {
        if (source.contains (key) && source.at (key).is_number ())
          out = source.at (key).get<std::int64_t> ();
      };
      timestamp ("in_progress_at", batch.in_progress_at);
      timestamp ("expires_at", batch.expires_at);
      timestamp ("finalizing_at", batch.finalizing_at);
      timestamp ("completed_at", batch.completed_at);
      timestamp ("failed_at", batch.failed_at);
      timestamp ("expired_at", batch.expired_at);
      timestamp ("cancelling_at", batch.cancelling_at);
      timestamp ("cancelled_at", batch.cancelled_at);
      if (source.contains ("request_counts"))
        batch.request_counts
            = BatchRequestCounts::from_json (source.at ("request_counts"));
      if (source.contains ("metadata") && source.at ("metadata").is_object ())
        batch.metadata = source.at ("metadata").get<core::Metadata> ();
      batch.raw = source;
      return batch;
    });
  }
};

inline void
to_json (core::json &target, const Batch &batch)
{
  target = { { "id", batch.id.value () },
             { "object", batch.object },
             { "endpoint", batch.endpoint },
             { "input_file_id", batch.input_file_id },
             { "completion_window", batch.completion_window },
             { "status", std::string (to_string (batch.status)) },
             { "created_at", batch.created_at },
             { "request_counts", { { "total", batch.request_counts.total },
                                   { "completed",
                                     batch.request_counts.completed },
                                   { "failed", batch.request_counts.failed } } } };
  if (batch.output_file_id)
    target["output_file_id"] = *batch.output_file_id;
  if (batch.error_file_id)
    target["error_file_id"] = *batch.error_file_id;
}

inline void
from_json (const core::json &source, Batch &batch)
{
  batch = Batch::from_json (source);
}

using BatchPage = core::Page<Batch>;

struct BatchCreateRequest
{
  std::string input_file_id;
  std::string endpoint;
  std::string completion_window = "24h";
  core::Metadata metadata;
  core::json extra = core::json::object ();

  void
  validate () const
  {
    if (input_file_id.empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "batch request requires input_file_id");
    if (endpoint.empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "batch request requires endpoint");
  }

  [[nodiscard]] core::json
  to_json () const
  {
    core::json body = { { "input_file_id", input_file_id },
                        { "endpoint", endpoint },
                        { "completion_window", completion_window } };
    if (!metadata.empty ())
      body["metadata"] = metadata;
    for (const auto &item : extra.items ())
      body[item.key ()] = item.value ();
    return body;
  }
};
} // namespace openapipp::high
