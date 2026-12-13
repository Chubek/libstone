/// @file OpenAIpp/Sse.hpp
/// @brief Incremental server-sent-event parser with bounded buffering.
#pragma once

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <OpenAIpp/Error.hpp>

namespace openapipp::stream
{
/// @brief One dispatched server-sent event.
struct SseEvent
{
  std::string event = "message";
  std::string data;
  std::string id;
  std::optional<int> retry;
};

struct SseParserOptions
{
  std::size_t max_event_bytes = 1u << 20;
  std::size_t max_line_bytes = 1u << 16;
};

/// @brief Streaming parser for the text/event-stream format.
///
/// Accepts arbitrary chunk boundaries, LF/CRLF/CR line endings, comments,
/// multiline data fields and field values without a leading space.
class SseParser
{
public:
  explicit SseParser (SseParserOptions options = {})
      : options_ (options)
  {
  }

  /// @brief Feed bytes and return every event completed by this chunk.
  std::vector<SseEvent>
  feed (std::string_view bytes)
  {
    std::vector<SseEvent> events;
    for (char c : bytes)
      {
        if (skip_lf_)
          {
            skip_lf_ = false;
            if (c == '\n')
              continue;
          }
        if (c == '\r')
          {
            process_line (events);
            skip_lf_ = true;
          }
        else if (c == '\n')
          {
            process_line (events);
          }
        else
          {
            line_.push_back (c);
            if (line_.size () > options_.max_line_bytes)
              {
                reset ();
                throw core::StreamError ("SSE line exceeds max_line_bytes");
              }
          }
      }
    return events;
  }

  /// @brief Finish the stream, dispatching a final unterminated event.
  std::optional<SseEvent>
  finish ()
  {
    std::vector<SseEvent> events;
    if (!line_.empty ())
      process_line (events);
    if (!data_.empty ())
      {
        events.push_back (make_event ());
        reset_event ();
      }
    reset ();
    if (events.empty ())
      return std::nullopt;
    return events.back ();
  }

  /// @brief Discard all buffered state.
  void
  reset ()
  {
    line_.clear ();
    data_.clear ();
    event_.clear ();
    id_.clear ();
    retry_.reset ();
    skip_lf_ = false;
    data_bytes_ = 0;
  }

private:
  void
  process_line (std::vector<SseEvent> &events)
  {
    std::string line = std::move (line_);
    line_.clear ();

    if (line.empty ())
      {
        if (data_.empty ())
          {
            reset_event ();
            return;
          }
        events.push_back (make_event ());
        reset_event ();
        return;
      }

    if (line.front () == ':')
      return;

    const auto colon = line.find (':');
    std::string field;
    std::string value;
    if (colon == std::string::npos)
      {
        field = std::move (line);
      }
    else
      {
        field = line.substr (0, colon);
        value = line.substr (colon + 1);
        if (!value.empty () && value.front () == ' ')
          value.erase (value.begin ());
      }

    if (field == "data")
      {
        if (value.size () >= options_.max_event_bytes - data_bytes_)
          {
            reset ();
            throw core::StreamError ("SSE event exceeds max_event_bytes");
          }
        data_bytes_ += value.size () + 1;
        data_ += value;
        data_.push_back ('\n');
      }
    else if (field == "event")
      event_ = std::move (value);
    else if (field == "id")
      {
        if (value.find ('\0') == std::string::npos)
          id_ = std::move (value);
      }
    else if (field == "retry")
      {
        if (!value.empty ())
          {
            int parsed = 0;
            bool valid = true;
            for (char c : value)
              {
                if (c < '0' || c > '9')
                  {
                    valid = false;
                    break;
                  }
                if (parsed > (std::numeric_limits<int>::max () - (c - '0')) / 10)
                  {
                    valid = false;
                    break;
                  }
                parsed = parsed * 10 + (c - '0');
              }
            if (valid)
              retry_ = parsed;
          }
      }
  }

  SseEvent
  make_event () const
  {
    SseEvent out;
    out.event = event_.empty () ? "message" : event_;
    out.data = data_;
    if (!out.data.empty () && out.data.back () == '\n')
      out.data.pop_back ();
    out.id = id_;
    out.retry = retry_;
    return out;
  }

  void
  reset_event ()
  {
    data_.clear ();
    event_.clear ();
    data_bytes_ = 0;
  }

  SseParserOptions options_;
  std::string line_;
  std::string data_;
  std::string event_;
  std::string id_;
  std::optional<int> retry_;
  std::size_t data_bytes_ = 0;
  bool skip_lf_ = false;
};
} // namespace openapipp::stream
