# Chapter 9: Audio

The Audio API provides speech synthesis (text-to-speech), transcription
(speech-to-text), and translation capabilities.

## Speech (Text-to-Speech)

The speech endpoint generates audio from text:

```cpp
#include <OpenAIpp/Low/Audio.hpp>

namespace low = openapipp::low;

low::HttpClient http(low::from_env());

// Returns audio bytes, not JSON.
std::string bytes = low::audio_speech_create(http, R"({
  "model": "tts-1", "voice": "alloy", "input": "Hello."
})");
```

Available voices include `"alloy"`, `"echo"`, `"fable"`, `"onyx"`, `"nova"`,
and `"shimmer"`. Supported formats are `mp3`, `opus`, `aac`, `flac`, `wav`,
and `pcm`.

## Transcriptions

The non-streaming transcriptions endpoint converts audio to text. Include
`<OpenAIpp/High/Audio.hpp>` explicitly to use typed requests:

```cpp
#include <OpenAIpp/High/Audio.hpp>

namespace high = openapipp::high;

// audio_bytes is a std::string containing the original binary file contents.
high::TranscriptionRequest request;
request.file = {"speech.wav", audio_bytes, "audio/wav"};
request.model = "gpt-transcribe";
request.language = "en";
auto transcript = high::audio_transcription_create(http, request);
// transcript.text contains the transcription.
```

Use an extension-bearing filename and a matching content type. Supported input
formats include FLAC, MP3, MP4, MPEG, MPGA, M4A, Ogg, WAV, and WebM. Model IDs
are strings; check the model's supported options when selecting a response
format.

The default format is `AudioResponseFormat::json`. For models with word or
segment timestamps, select `verbose_json` and set `timestamp_granularities` to
`TimestampGranularity::word`, `TimestampGranularity::segment`, or both. Where
supported, select `diarized_json` for speaker-labeled segments, or use
`TranscriptionInclude::logprobs` in `include` with `json` to request token
log probabilities. `transcript.raw` retains the full JSON response, including
any `segments`, `words`, speaker labels, and `logprobs`.

For `text`, `srt`, and `vtt`, `transcript.text` holds the unchanged response
body, including subtitle timing lines and line endings, and `transcript.raw`
is null.

## Translations

The non-streaming translations endpoint translates audio to English:

```cpp
high::TranslationRequest request;
request.file = {"speech.m4a", audio_bytes, "audio/mp4"};
request.model = "whisper-1";
request.response_format = high::AudioResponseFormat::vtt;
auto translation = high::audio_translation_create(http, request);
// translation.text contains the WebVTT subtitle body.
```

Translation supports the same response formats as transcription except
`diarized_json`. Both requests accept an optional `prompt` and a `temperature`
between 0 and 1. The translation prompt should be in English. The upstream
spec marks the non-streaming translation endpoint deprecated, with shutdown
scheduled for February 26, 2027.

## Next Steps

The next chapter covers the Images API for generating, editing, and
creating variations of images.
