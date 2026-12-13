#include <OpenAIpp/High/Audio.hpp>

#include <cassert>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace
{
using namespace openapipp;
using Format = high::AudioResponseFormat;

struct Mock : http::Transport
{
  http::HttpResponse response;
  std::vector<http::HttpRequest> requests;

  http::HttpResponse
  send (const http::HttpRequest &request,
        const core::CancellationToken &) override
  {
    requests.push_back (request);
    return response;
  }
};

struct Fixture
{
  std::shared_ptr<Mock> mock = std::make_shared<Mock> ();
  low::HttpClient client{ core::ClientConfig{}, mock };

  Fixture () { mock->response.status = 200; }

  const http::MultipartForm &
  form (std::string_view expected_path) const
  {
    const auto &request = mock->requests.back ();
    assert (request.method == http::HttpMethod::post);
    assert (request.path == expected_path);
    assert (request.body.content_type == "multipart/form-data");
    return std::get<http::MultipartForm> (request.body.value);
  }
};

std::vector<std::string>
field_values (const http::MultipartForm &form, std::string_view name)
{
  std::vector<std::string> values;
  for (const auto &field : form.fields)
    if (field.name == name)
      values.push_back (field.value);
  return values;
}

void
json_transcription ()
{
  Fixture fixture;
  fixture.mock->response.body = R"({
    "text": "Hi",
    "logprobs": [{"token":"Hi","logprob":-0.125,"bytes":[72,105]}],
    "usage": {"type":"tokens","input_tokens":2},
    "future_field": true
  })";

  high::TranscriptionRequest request;
  request.file = { "sound.wav", std::string ("RIFF\0\xff\r\n", 8),
                   "audio/wav" };
  request.model = "future-transcription-model";
  request.prompt = "Speech sample";
  request.temperature = 0.125;
  request.language = "en";
  request.include = { high::TranscriptionInclude::logprobs,
                      high::TranscriptionInclude::logprobs };

  const auto result
      = high::audio_transcription_create (fixture.client, request);
  assert (result.format == Format::json);
  assert (result.text == "Hi");
  assert (result.raw.at ("logprobs").at (0).at ("bytes").at (1) == 105);
  assert (result.raw.at ("future_field") == true);

  const auto &form = fixture.form ("/audio/transcriptions");
  assert (form.files.size () == 1);
  assert (form.files[0].name == "file");
  assert (form.files[0].filename == "sound.wav");
  assert (form.files[0].content_type == "audio/wav");
  assert (form.files[0].content == request.file.content);
  assert (field_values (form, "model")
          == std::vector<std::string>{ "future-transcription-model" });
  assert (field_values (form, "response_format")
          == std::vector<std::string>{ "json" });
  assert (field_values (form, "prompt")
          == std::vector<std::string>{ "Speech sample" });
  assert (field_values (form, "temperature")
          == std::vector<std::string>{ "0.125" });
  assert (field_values (form, "language") == std::vector<std::string>{ "en" });
  assert ((field_values (form, "include[]")
           == std::vector<std::string>{ "logprobs", "logprobs" }));
  assert (field_values (form, "include").empty ());

  const auto wire = http::detail::encode_multipart (form, "test-boundary");
  const std::string file_part
      = "name=\"file\"; filename=\"sound.wav\"\r\n"
        "Content-Type: audio/wav\r\n\r\n"
        + request.file.content + "\r\n--test-boundary--\r\n";
  assert (wire.find (file_part) != std::string::npos);
}

void
verbose_and_diarized_transcription ()
{
  Fixture fixture;
  fixture.mock->response.body = R"({
    "language":"english","duration":1.5,"text":"Hi",
    "words":[{"word":"Hi","start":0,"end":1.5}],
    "segments":[{"id":0,"seek":0,"start":0,"end":1.5,"text":"Hi","tokens":[42],
                 "temperature":0,"avg_logprob":-0.25,"compression_ratio":1,
                 "no_speech_prob":0.01}]
  })";

  high::TranscriptionRequest request;
  request.file = { "sound.wav", "bytes" };
  request.model = "whisper-1";
  request.response_format = Format::verbose_json;
  request.timestamp_granularities = { high::TimestampGranularity::word,
                                      high::TimestampGranularity::segment };

  const auto verbose
      = high::audio_transcription_create (fixture.client, request);
  assert (verbose.format == Format::verbose_json);
  assert (verbose.text == "Hi");
  assert (verbose.raw.at ("words").at (0).at ("end") == 1.5);
  assert (verbose.raw.at ("segments").at (0).at ("id") == 0);
  const auto &form = fixture.form ("/audio/transcriptions");
  assert ((field_values (form, "timestamp_granularities[]")
           == std::vector<std::string>{ "word", "segment" }));
  assert (field_values (form, "timestamp_granularities").empty ());
  assert (field_values (form, "include[]").empty ());

  fixture.mock->response.body = R"({
    "task":"transcribe","duration":1,"text":"Hello",
    "segments":[{"type":"transcript.text.segment","id":"seg_1","start":0,
                 "end":1,"text":"Hello","speaker":"A"}]
  })";
  request.model = "gpt-4o-transcribe-diarize";
  request.response_format = Format::diarized_json;
  request.timestamp_granularities.clear ();
  const auto diarized
      = high::audio_transcription_create (fixture.client, request);
  assert (diarized.format == Format::diarized_json);
  assert (diarized.text == "Hello");
  assert (diarized.raw.at ("segments").at (0).at ("speaker") == "A");
  const auto &diarized_form = fixture.form ("/audio/transcriptions");
  assert (field_values (diarized_form, "response_format")
          == std::vector<std::string>{ "diarized_json" });
}

void
translation_and_raw_responses ()
{
  Fixture fixture;
  high::TranslationRequest translation;
  translation.file = { "speech.m4a", "m4a bytes", "audio/mp4" };
  translation.model = "future-translation-model";
  translation.prompt = "A greeting";
  translation.temperature = 0.0;
  fixture.mock->response.body = R"({"text":"Good morning"})";
  const auto json
      = high::audio_translation_create (fixture.client, translation);
  assert (json.format == Format::json && json.text == "Good morning");
  const auto &form = fixture.form ("/audio/translations");
  assert (field_values (form, "model")
          == std::vector<std::string>{ "future-translation-model" });
  assert (field_values (form, "prompt")
          == std::vector<std::string>{ "A greeting" });
  assert (field_values (form, "temperature")
          == std::vector<std::string>{ "0" });
  assert (field_values (form, "language").empty ());

  translation.response_format = Format::verbose_json;
  fixture.mock->response.body = R"({
    "language":"english","duration":1,"text":"Good morning","segments":[]
  })";
  const auto verbose
      = high::audio_translation_create (fixture.client, translation);
  assert (verbose.text == "Good morning");
  assert (verbose.raw.at ("segments").is_array ());

  translation.response_format = Format::vtt;
  fixture.mock->response.body = "WEBVTT\n\n00:00.000 --> 00:01.000\nHello\n";
  const auto vtt
      = high::audio_translation_create (fixture.client, translation);
  assert (vtt.format == Format::vtt && vtt.raw.is_null ());
  assert (vtt.text == fixture.mock->response.body);
  assert (http::header_value (fixture.mock->requests.back ().headers, "Accept")
              .find ("text/vtt") != std::string_view::npos);

  high::TranscriptionRequest transcription;
  transcription.file = translation.file;
  transcription.model = "whisper-1";
  transcription.response_format = Format::srt;
  fixture.mock->response.body
      = "1\r\n00:00:00,000 --> 00:00:01,000\r\nHi\r\n\r\n";
  const auto srt
      = high::audio_transcription_create (fixture.client, transcription);
  assert (srt.format == Format::srt && srt.raw.is_null ());
  assert (srt.text == fixture.mock->response.body);

  transcription.response_format = Format::text;
  // Even a body that looks like JSON is text when that format was requested.
  fixture.mock->response.body = R"({"text":"literal"})";
  const auto text
      = high::audio_transcription_create (fixture.client, transcription);
  assert (text.format == Format::text && text.raw.is_null ());
  assert (text.text == fixture.mock->response.body);
}

void
invalid_audio_requests_and_responses ()
{
  Fixture fixture;
  high::TranscriptionRequest request;
  request.file = { "sound.wav", "bytes", "audio/wav" };
  request.model = "audio-model";

  const auto check_invalid = [&] (const high::TranscriptionRequest &invalid) {
    try
      {
        (void) high::audio_transcription_create (fixture.client, invalid);
        assert (false);
      }
    catch (const core::Error &error)
      {
        assert (error.code () == core::ErrorCode::invalid_argument);
      }
  };
  auto invalid = request;
  invalid.model.clear ();
  check_invalid (invalid);
  invalid = request;
  invalid.file.content.clear ();
  check_invalid (invalid);
  invalid = request;
  invalid.file.filename.clear ();
  check_invalid (invalid);
  invalid = request;
  invalid.file.content_type = "audio/wav\r\n";
  check_invalid (invalid);
  for (auto temperature :
       { -0.1, 1.1, std::numeric_limits<double>::quiet_NaN (),
         std::numeric_limits<double>::infinity () })
    {
      invalid = request;
      invalid.temperature = temperature;
      check_invalid (invalid);
    }
  invalid = request;
  invalid.timestamp_granularities = { high::TimestampGranularity::word };
  check_invalid (invalid);
  invalid = request;
  invalid.response_format = Format::text;
  invalid.include = { high::TranscriptionInclude::logprobs };
  check_invalid (invalid);

  high::TranslationRequest translation;
  translation.file = request.file;
  translation.model = request.model;
  translation.response_format = Format::diarized_json;
  try
    {
      (void) high::audio_translation_create (fixture.client, translation);
      assert (false);
    }
  catch (const core::Error &error)
    {
      assert (error.code () == core::ErrorCode::invalid_argument);
    }
  assert (fixture.mock->requests.empty ());

  for (const char *body : { "{", "{}", R"({"text":17})" })
    {
      fixture.mock->response.body = body;
      try
        {
          (void) high::audio_transcription_create (fixture.client, request);
          assert (false);
        }
      catch (const core::JsonError &)
        {
        }
    }
}
} // namespace

int
main ()
{
  json_transcription ();
  verbose_and_diarized_transcription ();
  translation_and_raw_responses ();
  invalid_audio_requests_and_responses ();
}
