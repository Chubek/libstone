/// @file OpenAIpp/Streaming.hpp
/// @brief Synchronous typed Responses and Chat Completions streams.
#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <OpenAIpp/High/Client.hpp>
#include <OpenAIpp/Sse.hpp>

namespace openapipp::stream
{
namespace detail
{
template <class Decoder>
auto
decode_event (const SseEvent &event, Decoder decode)
{
  try
    {
      auto decoded = decode (core::json_parse (event.data), event.event);
      decoded.event_name = event.event;
      return decoded;
    }
  catch (const core::JsonError &error)
    {
      throw core::StreamError ("invalid SSE payload for event '" + event.event
                               + "': " + error.what ());
    }
}
} // namespace detail

inline high::ResponseStreamEvent
decode_response_event (const SseEvent &event)
{
  return detail::decode_event (event, high::decode_response_stream_event);
}

inline high::ChatStreamEvent
decode_chat_event (const SseEvent &event)
{
  return detail::decode_event (event, high::decode_chat_stream_event);
}

struct StreamOptions
{
  std::size_t max_event_bytes = 1u << 20;
  bool stop_on_done = true;
};

/// @brief Why event consumption stopped; not a model completion status.
enum class StreamTermination
{
  eof, ///< The transport finished delivering the response body.
  done_marker, ///< Consumption stopped on [DONE].
  handler_stop ///< The event handler returned false.
};

struct StreamSummary
{
  std::size_t events = 0;
  bool done = false; ///< The wire sent a [DONE] marker.
  std::optional<std::string> request_id;
  int status = 0;
  StreamTermination termination = StreamTermination::eof;
};

namespace detail
{
template <class Handler, class Decoder>
StreamSummary
consume (http::Client &client, http::HttpRequest request,
         Handler &handler, Decoder decode, StreamOptions options,
         const core::CancellationToken &token)
{
  request.headers.push_back ({ "Accept", "text/event-stream" });

  SseParser parser ({ options.max_event_bytes });
  StreamSummary summary;
  std::exception_ptr failure;
  bool stopped = false;
  auto dispatch = [&] (const SseEvent &event) {
    token.throw_if_cancelled ();
    if (event.data == "[DONE]")
      {
        summary.done = true;
        if (options.stop_on_done)
          summary.termination = StreamTermination::done_marker;
        return !options.stop_on_done;
      }
    const auto decoded = decode (event);
    ++summary.events;
    if constexpr (std::is_void_v<decltype (std::invoke (handler, decoded))>)
      {
        std::invoke (handler, decoded);
        return true;
      }
    else
      {
        const bool keep_reading = static_cast<bool> (std::invoke (handler, decoded));
        if (!keep_reading)
          summary.termination = StreamTermination::handler_stop;
        return keep_reading;
      }
  };

  http::HttpResponse response;
  try
    {
      response = client.stream (
          request,
          [&] (std::string_view bytes) {
            if (stopped)
              return false;
            try
              {
                token.throw_if_cancelled ();
                // Dispatch before parsing any later lines in the same chunk.
                while (!bytes.empty ())
                  {
                    const auto end = bytes.find_first_of ("\r\n");
                    const auto size = end == bytes.npos ? bytes.size () : end + 1;
                    for (const auto &event : parser.feed (bytes.substr (0, size)))
                      if (!dispatch (event))
                        {
                          stopped = true;
                          return false;
                        }
                    bytes.remove_prefix (size);
                  }
                return true;
              }
            catch (...)
              {
                failure = std::current_exception ();
                stopped = true;
                return false;
              }
          },
          token);
    }
  catch (...)
    {
      if (failure)
        std::rethrow_exception (failure);
      throw;
    }
  if (failure)
    std::rethrow_exception (failure);
  token.throw_if_cancelled ();
  if (!response.ok ())
    throw http::Client::make_api_error (response);
  if (!stopped)
    if (auto tail = parser.finish ())
      dispatch (*tail);
  token.throw_if_cancelled ();

  summary.status = response.status;
  if (!response.request_id.empty ())
    summary.request_id = response.request_id;
  return summary;
}
} // namespace detail

/// @brief Deliver typed Responses events until EOF, [DONE], or a false return.
template <class Handler>
StreamSummary
stream_responses (high::Client &client, const high::ResponseRequest &request,
                  Handler handler, StreamOptions options = {},
                  core::CancellationToken token = {})
{
  token.throw_if_cancelled ();
  request.validate ();
  auto body = request.to_json ();
  body["stream"] = true;
  http::HttpRequest http_request;
  http_request.method = http::HttpMethod::post;
  http_request.path = low::generated::create_response_path;
  http_request.body = http::Body::json_body (std::move (body));
  return detail::consume (client.http (), std::move (http_request), handler,
                          decode_response_event, options, token);
}

/// @brief Query parameters for streaming an existing response.
struct ResponseStreamRetrieveOptions
{
  std::vector<std::string> include;
  std::optional<std::int64_t> starting_after;
  std::optional<bool> include_obfuscation;
};

/// @brief Stream an existing response, optionally resuming after a sequence number.
template <class Handler>
StreamSummary
stream_response_retrieve (high::Client &client, std::string_view response_id,
                          Handler handler,
                          ResponseStreamRetrieveOptions retrieve = {},
                          StreamOptions options = {},
                          core::CancellationToken token = {})
{
  token.throw_if_cancelled ();
  if (response_id.empty ())
    throw std::invalid_argument ("response_id must not be empty");
  http::HttpRequest request;
  request.method = http::HttpMethod::get;
  request.path = low::fill_path (low::generated::get_response_path,
                                 { { "response_id", response_id } });
  request.query.push_back ({ "stream", "true" });
  for (const auto &field : retrieve.include)
    request.query.push_back ({ "include", field });
  if (retrieve.starting_after)
    request.query.push_back ({ "starting_after", std::to_string (*retrieve.starting_after) });
  if (retrieve.include_obfuscation)
    request.query.push_back ({ "include_obfuscation", *retrieve.include_obfuscation ? "true" : "false" });
  return detail::consume (client.http (), std::move (request), handler,
                          decode_response_event, options, token);
}

/// @brief Deliver typed Chat Completions events. Void handlers always continue.
template <class Handler>
StreamSummary
stream_chat (high::Client &client, const high::ChatCompletionRequest &request,
             Handler handler, StreamOptions options = {},
             core::CancellationToken token = {})
{
  token.throw_if_cancelled ();
  request.validate ();
  auto body = request.to_json ();
  body["stream"] = true;
  http::HttpRequest http_request;
  http_request.method = http::HttpMethod::post;
  http_request.path = low::generated::create_chat_completion_path;
  http_request.body = http::Body::json_body (std::move (body));
  return detail::consume (client.http (), std::move (http_request), handler,
                          decode_chat_event, options, token);
}
} // namespace openapipp::stream
