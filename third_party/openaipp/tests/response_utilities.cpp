#include <OpenAIpp/High/High.hpp>

#include <cassert>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace
{
using namespace openapipp;
using core::json;

struct Mock : http::Transport
{
  std::vector<http::HttpRequest> requests;
  http::HttpResponse response;

  http::HttpResponse
  send (const http::HttpRequest &request,
        const core::CancellationToken &) override
  {
    requests.push_back (request);
    return response;
  }
};

json
check_post (const http::HttpRequest &request, std::string_view path)
{
  assert (request.method == http::HttpMethod::post);
  assert (request.path == path);
  assert (request.query.empty ());
  assert (http::header_value (request.headers, "OpenAI-Beta").empty ());
  assert (request.body.content_type == "application/json");
  return json::parse (std::get<std::string> (request.body.value));
}
} // namespace

int
main ()
{
  auto mock = std::make_shared<Mock> ();
  core::ClientConfig config;
  config.api_key = "mock-key";
  low::HttpClient client (config, mock);

  mock->response.status = 200;
  mock->response.body
      = R"({"object":"response.input_tokens","input_tokens":5000000000})";
  assert (high::responses_input_tokens (client) == 5000000000LL);
  assert (check_post (mock->requests.back (), "/responses/input_tokens")
          == json::object ());

  high::ResponseInputTokensRequest count;
  count.input = "Count these tokens";
  count.parallel_tool_calls = false;
  count.tool_choice = high::FunctionToolChoice{ "lookup" };
  assert (high::responses_input_tokens (client, count) == 5000000000LL);
  const json count_body
      = { { "input", "Count these tokens" },
          { "parallel_tool_calls", false },
          { "tool_choice", { { "type", "function" }, { "name", "lookup" } } } };
  assert (check_post (mock->requests.back (), "/responses/input_tokens")
          == count_body);

  high::ResponseCompactionRequest compact;
  const auto requests_before_validation = mock->requests.size ();
  try
    {
      (void) high::responses_compact (client, compact);
      assert (false);
    }
  catch (const core::Error &error)
    {
      assert (error.code () == core::ErrorCode::invalid_argument);
    }
  assert (mock->requests.size () == requests_before_validation);

  compact.model = "mock";
  assert (compact.to_json () == json ({ { "model", "mock" } }));
  compact.input = "Compact this text";
  compact.safety_identifier = nullptr;
  mock->response.body = R"({
    "id":"resp_mock","object":"response.compaction","created_at":2147483648,
    "safety_identifier":null,"service_tier":"default",
    "output":[
      {"type":"message","id":"msg_mock","role":"user","content":"test","new_field":true},
      {"type":"compaction","id":"cmp_mock","encrypted_content":"opaque"},
      {"type":"future_item","data":[1,{"nullable":null}]}
    ],
    "usage":{"input_tokens":42,"input_tokens_details":{"cached_tokens":3,"cache_write_tokens":7},
             "output_tokens":5,"output_tokens_details":{"reasoning_tokens":2},"total_tokens":47}
  })";
  const auto result = high::responses_compact (client, compact);
  const json compact_body = { { "model", "mock" },
                              { "input", "Compact this text" },
                              { "safety_identifier", nullptr } };
  assert (check_post (mock->requests.back (), "/responses/compact")
          == compact_body);
  assert (result.id.value () == "resp_mock");
  assert (result.object == "response.compaction");
  assert (result.created_at == 2147483648LL);
  assert (!result.safety_identifier);
  assert (result.service_tier == "default");
  assert (result.usage.input_tokens == 42 && result.usage.output_tokens == 5
          && result.usage.total_tokens == 47);
  assert (result.usage.cached_tokens == 3 && result.usage.reasoning_tokens == 2);
  const auto output = json::parse (mock->response.body).at ("output");
  assert (result.output.size () == output.size ());
  for (std::size_t i = 0; i < result.output.size (); ++i)
    assert (std::get<high::RawItem> (result.output.at (i)).value == output.at (i));

  compact.input = result.output;
  compact.safety_identifier = "mock-safety";
  (void) high::responses_compact (client, compact);
  const auto reused = check_post (mock->requests.back (), "/responses/compact");
  assert (reused.at ("input") == output);
  assert (reused.at ("safety_identifier") == "mock-safety");

  count.input = result.output;
  mock->response.status = 400;
  mock->response.request_id = "req_mock";
  mock->response.body = R"({"error":{"type":"invalid_request_error","code":"invalid_input","message":"Cannot count this input"}})";
  try
    {
      (void) high::responses_input_tokens (client, count);
      assert (false);
    }
  catch (const core::ApiError &error)
    {
      assert (error.status () == 400 && error.request_id () == "req_mock");
      assert (error.api_type () == "invalid_request_error");
      assert (error.api_code () == "invalid_input");
      assert (error.api_message () == "Cannot count this input");
      assert (error.body () == mock->response.body);
    }
  assert (check_post (mock->requests.back (), "/responses/input_tokens")
              .at ("input")
          == output);
}
