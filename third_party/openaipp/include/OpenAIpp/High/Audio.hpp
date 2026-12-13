/// @file OpenAIpp/High/Audio.hpp
/// @brief Typed, non-streaming audio transcription and translation.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::high
{
enum class AudioResponseFormat
{
  json,
  text,
  srt,
  verbose_json,
  vtt,
  diarized_json
};

inline std::string_view
to_string (AudioResponseFormat format)
{
  switch (format)
    {
    case AudioResponseFormat::json:
      return "json";
    case AudioResponseFormat::text:
      return "text";
    case AudioResponseFormat::srt:
      return "srt";
    case AudioResponseFormat::verbose_json:
      return "verbose_json";
    case AudioResponseFormat::vtt:
      return "vtt";
    case AudioResponseFormat::diarized_json:
      return "diarized_json";
    }
  throw core::Error (core::ErrorCode::invalid_argument,
                     "invalid audio response format");
}

enum class TimestampGranularity
{
  word,
  segment
};

enum class TranscriptionInclude
{
  logprobs
};

/// @brief In-memory audio with filename and media type for the multipart part.
struct AudioFile
{
  std::string filename;
  std::string content;
  std::string content_type = "application/octet-stream";
};

namespace detail
{
inline bool
invalid_audio_file_metadata (std::string_view value)
{
  for (unsigned char ch : value)
    if (ch < 0x20 || ch == 0x7f)
      return true;
  return value.empty ();
}

inline http::MultipartForm
make_audio_form (const AudioFile &file, const std::string &model,
                 const std::optional<std::string> &prompt,
                 AudioResponseFormat response_format,
                 const std::optional<double> &temperature)
{
  if (model.empty ())
    throw core::Error (core::ErrorCode::invalid_argument,
                       "audio request requires a model");
  if (file.content.empty ())
    throw core::Error (core::ErrorCode::invalid_argument,
                       "audio request requires non-empty file content");
  if (invalid_audio_file_metadata (file.filename)
      || invalid_audio_file_metadata (file.content_type))
    throw core::Error (core::ErrorCode::invalid_argument,
                       "audio file needs a valid filename and content type");
  if (temperature && !(*temperature >= 0.0 && *temperature <= 1.0))
    throw core::Error (core::ErrorCode::invalid_argument,
                       "audio temperature must be between 0 and 1");

  http::MultipartForm form;
  form.files.push_back ({ "file", file.filename, file.content,
                          file.content_type });
  form.fields.push_back ({ "model", model });
  form.fields.push_back (
      { "response_format", std::string (to_string (response_format)) });
  if (prompt)
    form.fields.push_back ({ "prompt", *prompt });
  if (temperature)
    form.fields.push_back (
        { "temperature", core::json_number (*temperature) });
  return form;
}
} // namespace detail

struct TranscriptionRequest
{
  AudioFile file;
  std::string model;
  std::optional<std::string> prompt;
  AudioResponseFormat response_format = AudioResponseFormat::json;
  std::optional<double> temperature;
  std::optional<std::string> language;
  std::vector<TimestampGranularity> timestamp_granularities;
  std::vector<TranscriptionInclude> include;

  [[nodiscard]] http::MultipartForm
  to_multipart () const
  {
    if (!timestamp_granularities.empty ()
        && response_format != AudioResponseFormat::verbose_json)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "timestamp granularities require verbose_json");
    if (!include.empty () && response_format != AudioResponseFormat::json)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "transcription logprobs require json");
    if (language && language->empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "transcription language must not be empty");

    auto form = detail::make_audio_form (
        file, model, prompt, response_format, temperature);
    if (language)
      form.fields.push_back ({ "language", *language });
    for (auto granularity : timestamp_granularities)
      {
        switch (granularity)
          {
          case TimestampGranularity::word:
            form.fields.push_back ({ "timestamp_granularities[]", "word" });
            break;
          case TimestampGranularity::segment:
            form.fields.push_back (
                { "timestamp_granularities[]", "segment" });
            break;
          default:
            throw core::Error (core::ErrorCode::invalid_argument,
                               "invalid timestamp granularity");
          }
      }
    for (auto item : include)
      {
        if (item != TranscriptionInclude::logprobs)
          throw core::Error (core::ErrorCode::invalid_argument,
                             "invalid transcription include");
        form.fields.push_back ({ "include[]", "logprobs" });
      }
    return form;
  }
};

struct TranslationRequest
{
  AudioFile file;
  std::string model;
  std::optional<std::string> prompt;
  AudioResponseFormat response_format = AudioResponseFormat::json;
  std::optional<double> temperature;

  [[nodiscard]] http::MultipartForm
  to_multipart () const
  {
    if (response_format == AudioResponseFormat::diarized_json)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "audio translation does not support diarized_json");
    return detail::make_audio_form (
        file, model, prompt, response_format, temperature);
  }
};

struct AudioResponse
{
  AudioResponseFormat format = AudioResponseFormat::json;
  /// @brief Transcript or translation, or the unchanged text/subtitle body.
  std::string text;
  /// @brief Full JSON payload (including metadata), null for text/subtitles.
  core::json raw;
};

namespace detail
{
inline AudioResponse
request_audio (low::HttpClient &client, std::string_view path,
               http::MultipartForm form, AudioResponseFormat format)
{
  const bool is_json = format == AudioResponseFormat::json
                       || format == AudioResponseFormat::verbose_json
                       || format == AudioResponseFormat::diarized_json;
  http::Headers headers;
  if (!is_json)
    headers.push_back (
        { "Accept", "text/plain, text/vtt, application/x-subrip" });

  auto body = client.http ().request_text (
      http::HttpMethod::post, std::string (path),
      http::Body::multipart (std::move (form)), {}, std::move (headers));
  if (!is_json)
    return { format, std::move (body), nullptr };

  auto raw = core::json_parse (body);
  auto text = decode ([&] { return raw.at ("text").get<std::string> (); });
  return { format, std::move (text), std::move (raw) };
}
} // namespace detail

/// @brief Transcribe in-memory audio using the non-streaming endpoint.
inline AudioResponse
audio_transcription_create (low::HttpClient &client,
                            const TranscriptionRequest &request)
{
  return detail::request_audio (
      client, low::generated::create_transcription_path,
      request.to_multipart (), request.response_format);
}

/// @brief Translate in-memory audio to English without streaming.
inline AudioResponse
audio_translation_create (low::HttpClient &client,
                          const TranslationRequest &request)
{
  return detail::request_audio (
      client, low::generated::create_translation_path,
      request.to_multipart (), request.response_format);
}
} // namespace openapipp::high
