/// @file OpenAIpp/Low/FineTuning.hpp
/// @brief Raw fine-tuning job, event and checkpoint endpoints.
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
fine_tuning_jobs_list (HttpClient &http, core::QueryParams query = {})
{
  return http.get (generated::list_paginated_fine_tuning_jobs_path,
                   std::move (query));
}

inline std::string
fine_tuning_jobs_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_fine_tuning_job_path,
                    std::move (body_json));
}

inline std::string
fine_tuning_jobs_retrieve (HttpClient &http,
                           std::string_view fine_tuning_job_id)
{
  if (fine_tuning_job_id.empty ())
    throw std::invalid_argument ("fine_tuning_job_id must not be empty");
  return http.get (fill_path (generated::retrieve_fine_tuning_job_path,
                              { { "fine_tuning_job_id",
                                  fine_tuning_job_id } }));
}

inline std::string
fine_tuning_jobs_cancel (HttpClient &http,
                         std::string_view fine_tuning_job_id)
{
  if (fine_tuning_job_id.empty ())
    throw std::invalid_argument ("fine_tuning_job_id must not be empty");
  return http.post (fill_path (generated::cancel_fine_tuning_job_path,
                               { { "fine_tuning_job_id",
                                   fine_tuning_job_id } }),
                    "{}");
}

inline std::string
fine_tuning_jobs_pause (HttpClient &client,
                        std::string_view fine_tuning_job_id)
{
  if (fine_tuning_job_id.empty ())
    throw std::invalid_argument ("fine_tuning_job_id must not be empty");
  return client.http ().request_text (
      http::HttpMethod::post,
      fill_path (generated::pause_fine_tuning_job_path,
                 { { "fine_tuning_job_id", fine_tuning_job_id } }));
}

inline std::string
fine_tuning_jobs_resume (HttpClient &client,
                         std::string_view fine_tuning_job_id)
{
  if (fine_tuning_job_id.empty ())
    throw std::invalid_argument ("fine_tuning_job_id must not be empty");
  return client.http ().request_text (
      http::HttpMethod::post,
      fill_path (generated::resume_fine_tuning_job_path,
                 { { "fine_tuning_job_id", fine_tuning_job_id } }));
}

inline std::string
fine_tuning_jobs_events_list (HttpClient &http,
                              std::string_view fine_tuning_job_id,
                              core::QueryParams query = {})
{
  if (fine_tuning_job_id.empty ())
    throw std::invalid_argument ("fine_tuning_job_id must not be empty");
  return http.get (fill_path (generated::list_fine_tuning_events_path,
                              { { "fine_tuning_job_id",
                                  fine_tuning_job_id } }),
                   std::move (query));
}

inline std::string
fine_tuning_jobs_checkpoints_list (HttpClient &http,
                                   std::string_view fine_tuning_job_id,
                                   core::QueryParams query = {})
{
  if (fine_tuning_job_id.empty ())
    throw std::invalid_argument ("fine_tuning_job_id must not be empty");
  return http.get (fill_path (generated::list_fine_tuning_job_checkpoints_path,
                              { { "fine_tuning_job_id",
                                  fine_tuning_job_id } }),
                   std::move (query));
}
} // namespace openapipp::low
