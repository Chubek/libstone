/// @file OpenAIpp/Low/Audio.hpp
/// @brief Raw audio speech, transcription and translation endpoints.
#pragma once

#include <string>
#include <utility>

#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
inline std::string
audio_speech_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_speech_path, std::move (body_json));
}

inline std::string
audio_transcription_create (HttpClient &http, http::MultipartForm form)
{
  return http.post_multipart (generated::create_transcription_path,
                              std::move (form));
}

inline std::string
audio_translation_create (HttpClient &http, http::MultipartForm form)
{
  return http.post_multipart (generated::create_translation_path,
                              std::move (form));
}
} // namespace openapipp::low
