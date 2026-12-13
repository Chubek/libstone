/// @file OpenAIpp/High/FineTuning.hpp
/// @brief Typed fine-tuning job lifecycle API.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/Low/FineTuning.hpp>

namespace openapipp::high
{
enum class FineTuningJobStatus
{
  validating_files,
  queued,
  running,
  pausing,
  paused,
  succeeded,
  failed,
  cancelled,
  unknown
};

inline FineTuningJobStatus
fine_tuning_job_status_from_string (std::string_view value)
{
  if (value == "validating_files")
    return FineTuningJobStatus::validating_files;
  if (value == "queued")
    return FineTuningJobStatus::queued;
  if (value == "running")
    return FineTuningJobStatus::running;
  if (value == "pausing")
    return FineTuningJobStatus::pausing;
  if (value == "paused")
    return FineTuningJobStatus::paused;
  if (value == "succeeded")
    return FineTuningJobStatus::succeeded;
  if (value == "failed")
    return FineTuningJobStatus::failed;
  if (value == "cancelled")
    return FineTuningJobStatus::cancelled;
  return FineTuningJobStatus::unknown;
}

struct FineTuningJobError
{
  std::string code;
  std::string message;
  std::optional<std::string> param;
};

/// @brief Current status, inputs and results of a fine-tuning job.
struct FineTuningJob
{
  std::string id;
  std::string object;
  std::string model;
  std::string organization_id;
  std::string training_file;
  FineTuningJobStatus status = FineTuningJobStatus::unknown;
  std::int64_t created_at = 0;
  std::vector<std::string> result_files;
  std::optional<FineTuningJobError> error;
  std::optional<std::string> fine_tuned_model;
  std::optional<std::string> validation_file;
  std::optional<std::int64_t> finished_at;
  std::optional<std::int64_t> trained_tokens;
  std::optional<std::int64_t> seed;
  std::optional<std::int64_t> estimated_finish;
  core::Metadata metadata;
  core::json raw;

  static FineTuningJob
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      FineTuningJob job;
      job.id = source.at ("id").get<std::string> ();
      job.object = source.value ("object", "fine_tuning.job");
      job.model = source.value ("model", "");
      job.organization_id = source.value ("organization_id", "");
      job.training_file = source.value ("training_file", "");
      job.status
          = fine_tuning_job_status_from_string (source.value ("status", ""));
      job.created_at = source.value ("created_at", std::int64_t{ 0 });
      job.result_files
          = source.value ("result_files", std::vector<std::string>{});
      job.fine_tuned_model
          = read_nullable<std::string> (source, "fine_tuned_model");
      job.validation_file
          = read_nullable<std::string> (source, "validation_file");
      job.finished_at = read_nullable<std::int64_t> (source, "finished_at");
      job.trained_tokens = read_nullable<std::int64_t> (source, "trained_tokens");
      job.seed = read_nullable<std::int64_t> (source, "seed");
      job.estimated_finish
          = read_nullable<std::int64_t> (source, "estimated_finish");
      if (auto metadata = read_nullable<core::Metadata> (source, "metadata"))
        job.metadata = std::move (*metadata);
      const auto error = source.find ("error");
      if (error != source.end () && !error->is_null ()
          && *error != core::json::object ())
        job.error = FineTuningJobError{
          error->at ("code").get<std::string> (),
          error->at ("message").get<std::string> (),
          read_nullable<std::string> (*error, "param")
        };
      job.raw = source;
      return job;
    });
  }

private:
  template <class T>
  static std::optional<T>
  read_nullable (const core::json &source, const char *key)
  {
    const auto value = source.find (key);
    if (value == source.end () || value->is_null ())
      return std::nullopt;
    return value->get<T> ();
  }
};

using FineTuningJobPage = core::Page<FineTuningJob>;

/// @brief Typed lifecycle operations using an existing low-level client.
class FineTuningApi
{
public:
  explicit FineTuningApi (low::HttpClient &client) : client_ (client) {}

  /// @brief List jobs; `last_id` is derived from the last job in the response.
  FineTuningJobPage
  list (core::QueryParams query = {}) const
  {
    auto page = core::page_from_json<FineTuningJob> (core::json_parse (
        low::fine_tuning_jobs_list (client_, std::move (query))));
    page.last_id = std::nullopt;
    if (!page.data.empty ())
      page.last_id = page.data.back ().id;
    return page;
  }

  FineTuningJob
  retrieve (std::string_view job_id) const
  {
    return FineTuningJob::from_json (
        core::json_parse (low::fine_tuning_jobs_retrieve (client_, job_id)));
  }

  FineTuningJob
  cancel (std::string_view job_id) const
  {
    return FineTuningJob::from_json (
        core::json_parse (low::fine_tuning_jobs_cancel (client_, job_id)));
  }

  FineTuningJob
  pause (std::string_view job_id) const
  {
    return FineTuningJob::from_json (
        core::json_parse (low::fine_tuning_jobs_pause (client_, job_id)));
  }

  FineTuningJob
  resume (std::string_view job_id) const
  {
    return FineTuningJob::from_json (
        core::json_parse (low::fine_tuning_jobs_resume (client_, job_id)));
  }

private:
  low::HttpClient &client_;
};
} // namespace openapipp::high
