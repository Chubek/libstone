# Chapter 2: Chat Completions

The Chat Completions API is the primary interface for conversational AI. It
accepts a list of messages and returns a model-generated response.

## Low-Level API

The low-level function directly mirrors the OpenAI endpoint:

```cpp
#include <OpenAI.hpp>

namespace low = openapipp::low;

low::HttpClient http(low::from_env());
std::string result = low::chat_completions_create(http, R"({
  "model": "gpt-4o",
  "messages": [
    {"role": "system", "content": "You are a helpful assistant."},
    {"role": "user", "content": "What is C++20?"}
  ]
})");
```

The function signature is:

```cpp
std::string chat_completions_create(HttpClient &http, std::string body_json);
```

It returns the raw JSON response body. On HTTP errors it throws
`HttpError`.

## High-Level API

The high-level client wraps the endpoint in a typed method:

```cpp
auto client = openapipp::high::Client::from_env();
openapipp::high::ChatCompletionRequest request;
request.model = "gpt-4.1";
request.messages.emplace_back().content = std::string("What is C++20?");
auto response = client.chat().create(request);
```

## Message Format

Each message in the `messages` array is a JSON object with at minimum:

- `role`: One of `"system"`, `"user"`, `"assistant"`, `"tool"`, or `"function"`
- `content`: The message text (string or array of content parts)

## Function tools and multimodal content

`high::FunctionTool` can be used in `request.tools`; Chat serializes it as a
nested `function` object, unlike the flattened Responses API representation.
When parsing messages, content parts retain their original JSON so fields such
as image detail and audio input survive reserialization. Unmodeled message
fields are retained in `ChatMessage::raw`.

## Streaming

Use `openapipp::stream::stream_chat(client, request, handler)` to receive
incremental `ChatStreamEvent` values. It sets `stream` on the wire without
modifying `request`. Inspect `event.chunk` for all choices or `event.delta`
for the first choice's text fragment when present.

## Error Handling

The raw `chat_completions_create` and typed `chat().create` methods report
HTTP errors as `openapipp::low::HttpError`, a subtype of `core::ApiError`.
Streaming reports `core::ApiError` for unsuccessful HTTP responses. The
low-level exception retains these legacy fields:

- `http_status`: The HTTP status code (e.g., 429 for rate limits)
- `transport_error`: The `httplib::Error` enum value
- `response_body`: The response body, often containing an error message

## Next Steps

The next chapter covers the Responses API, a newer endpoint that unifies
several capabilities into a single request.
