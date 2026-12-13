# Chapter 3: Responses API

The Responses API is a unified endpoint that combines chat, tool use, and
structured output capabilities into a single request.

## Low-Level API

```cpp
namespace low = openapipp::low;

low::HttpClient http(low::from_env());
std::string result = low::responses_create(http, R"({
  "model": "gpt-4o",
  "input": "What is the capital of France?",
  "tools": [
    {
      "type": "web_search"
    }
  ]
})");
```

The function signature is:

```cpp
std::string responses_create(HttpClient &http, std::string body_json);
```

## High-Level API

```cpp
auto client = openapipp::high::Client::from_env();
openapipp::high::ResponseRequest request;
request.model = "gpt-4.1";
request.input = std::string("What is the capital of France?");
auto response = client.responses().create(request);
std::cout << response.output_text() << '\n';
```

For incremental output, pass the same request and a callback to
`openapipp::stream::stream_responses`. The callback receives a typed event
whose `raw` member keeps the original JSON payload. `StreamSummary::done`
reports whether a literal `[DONE]` marker appeared; Responses streams can
also end with a `response.completed` event and no such marker. Inspect the
terminal event and response status to distinguish completion, failure and
incomplete output; EOF alone does not establish completion.

To stream an existing response, use
`stream::stream_response_retrieve(client, response_id, handler, options)`.
`ResponseStreamRetrieveOptions` accepts `starting_after` for resuming after an
event sequence number, `include` fields, and `include_obfuscation`. The handler
and returned summary have the same behavior as for `stream_responses`. Ordinary
`client.responses().retrieve(id, query)` also accepts query parameters; do not
set `stream=true` on that non-streaming method.

## Key Differences from Chat Completions

- **Input format**: The `input` field accepts both a plain string and a
  structured array of content parts.
- **Tool integration**: Built-in tools like `web_search`, `file_search`, and
  `code_interpreter` are configured directly in the request.
- **Structured output**: The `text` field in the request contains a `format`
  sub-field for specifying output structure.

## Response Format

The response includes:

- `id`: Unique response identifier
- `output`: Array of output items (messages, tool calls, etc.)
- `usage`: Token usage statistics
- `status`: Processing status (`"completed"`, `"failed"`, etc.)

## Next Steps

The next chapter covers the Embeddings API for generating vector
representations of text.
