/// @file OpenAIpp/Low/Assistants.hpp
/// @brief Legacy Assistants and Threads endpoints, isolated for compatibility.
///
/// These endpoints are retained because 0.1 exposed them, but they are not
/// used by the high-level client, DSL or examples. Prefer Responses and
/// Conversations for new code.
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
assistants_list (HttpClient &http, core::QueryParams query = {})
{
  return http.get (generated::list_assistants_path, std::move (query));
}

inline std::string
assistants_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_assistant_path, std::move (body_json));
}

inline std::string
assistants_retrieve (HttpClient &http, std::string_view assistant_id)
{
  if (assistant_id.empty ())
    throw std::invalid_argument ("assistant_id must not be empty");
  return http.get (fill_path (generated::get_assistant_path,
                              { { "assistant_id", assistant_id } }));
}

inline std::string
assistants_modify (HttpClient &http, std::string_view assistant_id,
                   std::string body_json)
{
  if (assistant_id.empty ())
    throw std::invalid_argument ("assistant_id must not be empty");
  return http.post (fill_path (generated::modify_assistant_path,
                               { { "assistant_id", assistant_id } }),
                    std::move (body_json));
}

inline std::string
assistants_delete (HttpClient &http, std::string_view assistant_id)
{
  if (assistant_id.empty ())
    throw std::invalid_argument ("assistant_id must not be empty");
  return http.del (fill_path (generated::delete_assistant_path,
                              { { "assistant_id", assistant_id } }));
}

inline std::string
threads_create (HttpClient &http, std::string body_json = "{}")
{
  return http.post (generated::create_thread_path, std::move (body_json));
}

inline std::string
threads_retrieve (HttpClient &http, std::string_view thread_id)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  return http.get (fill_path (generated::get_thread_path,
                              { { "thread_id", thread_id } }));
}

inline std::string
threads_modify (HttpClient &http, std::string_view thread_id,
                std::string body_json)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  return http.post (fill_path (generated::modify_thread_path,
                               { { "thread_id", thread_id } }),
                    std::move (body_json));
}

inline std::string
threads_delete (HttpClient &http, std::string_view thread_id)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  return http.del (fill_path (generated::delete_thread_path,
                              { { "thread_id", thread_id } }));
}

inline std::string
thread_messages_list (HttpClient &http, std::string_view thread_id,
                      core::QueryParams query = {})
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  return http.get (fill_path (generated::list_messages_path,
                              { { "thread_id", thread_id } }),
                   std::move (query));
}

inline std::string
thread_messages_create (HttpClient &http, std::string_view thread_id,
                        std::string body_json)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  return http.post (fill_path (generated::create_message_path,
                               { { "thread_id", thread_id } }),
                    std::move (body_json));
}

inline std::string
thread_messages_retrieve (HttpClient &http, std::string_view thread_id,
                          std::string_view message_id)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  if (message_id.empty ())
    throw std::invalid_argument ("message_id must not be empty");
  return http.get (fill_path (generated::get_message_path,
                              { { "thread_id", thread_id },
                                { "message_id", message_id } }));
}

inline std::string
thread_runs_list (HttpClient &http, std::string_view thread_id,
                  core::QueryParams query = {})
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  return http.get (fill_path (generated::list_runs_path,
                              { { "thread_id", thread_id } }),
                   std::move (query));
}

inline std::string
thread_runs_create (HttpClient &http, std::string_view thread_id,
                    std::string body_json)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  return http.post (fill_path (generated::create_run_path,
                               { { "thread_id", thread_id } }),
                    std::move (body_json));
}

inline std::string
thread_runs_retrieve (HttpClient &http, std::string_view thread_id,
                      std::string_view run_id)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  if (run_id.empty ())
    throw std::invalid_argument ("run_id must not be empty");
  return http.get (fill_path (generated::get_run_path,
                              { { "thread_id", thread_id },
                                { "run_id", run_id } }));
}

inline std::string
thread_runs_cancel (HttpClient &http, std::string_view thread_id,
                    std::string_view run_id)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  if (run_id.empty ())
    throw std::invalid_argument ("run_id must not be empty");
  return http.post (fill_path (generated::cancel_run_path,
                               { { "thread_id", thread_id },
                                 { "run_id", run_id } }),
                    "{}");
}

inline std::string
thread_runs_submit_tool_outputs (HttpClient &http, std::string_view thread_id,
                                 std::string_view run_id,
                                 std::string body_json)
{
  if (thread_id.empty ())
    throw std::invalid_argument ("thread_id must not be empty");
  if (run_id.empty ())
    throw std::invalid_argument ("run_id must not be empty");
  return http.post (fill_path (generated::submit_tool_ouputs_to_run_path,
                               { { "thread_id", thread_id },
                                 { "run_id", run_id } }),
                    std::move (body_json));
}
} // namespace openapipp::low
