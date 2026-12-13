#include <OpenAIpp.hpp>

#include <cassert>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace openapipp;
using core::json;

struct Mock : http::Transport
{
  std::vector<http::HttpRequest> requests;
  std::vector<http::HttpResponse> scripted;
  bool fail_next = false;

  http::HttpResponse send (const http::HttpRequest &req,
                           const core::CancellationToken &) override
  {
    requests.push_back (req);
    if (std::exchange (fail_next, false))
      throw core::TransportError ("mock timeout", true);
    return scripted.at (requests.size () - 1);
  }

  void add (int status, std::string body)
  {
    http::HttpResponse response;
    response.status = status;
    response.body = std::move (body);
    scripted.push_back (std::move (response));
  }
};

void core_checks ()
{
  if (std::getenv ("OPENAI_BASE_URL"))
    {
      const auto cfg = core::from_env ();
      assert (cfg.base_url == "http://127.0.0.1:9/v1");
      assert (!cfg.verify_tls && cfg.timeout_seconds == 3 && cfg.retry.max_attempts == 1);
    }
  core::ClientConfig cfg;
  cfg.timeout_seconds = 0;
  try { cfg.validate (); assert (false); }
  catch (const core::ConfigError &) {}
  const auto url = core::parse_base_url ("http://[::1]:8080/v1");
  assert (url.ipv6 && url.port == 8080 && url.base_path == "/v1");
  assert (core::append_query ("/x", {{"a", "x &y"}}) == "/x?a=x%20%26y");
  assert (core::ModelId ("mock").value () == "mock");
  try { (void) core::json_parse ("{"); assert (false); }
  catch (const core::JsonError &) {}
}

void requests_and_retries ()
{
  auto m = std::make_shared<Mock> ();
  m->add (429, "{}");
  m->scripted.back ().headers = {{"Retry-After", "1"}};
  m->add (200, R"({"id":"a/b"})");
  auto cfg = core::ClientConfig{};
  cfg.api_key = "mock-key";
  std::vector<std::chrono::milliseconds> waits;
  auto retry = std::make_shared<http::RetryingTransport> (
      m, cfg.retry, [&] (auto delay) { waits.push_back (delay); }, [] { return 0.5; });
  high::Client client (cfg, retry);
  auto model = client.models ().retrieve ("a/b");
  assert (model.id.value () == "a/b");
  assert (waits.size () == 1 && waits[0] == std::chrono::seconds (1));
  assert (m->requests.back ().path == "/models/a%2Fb");
  assert (http::header_value (m->requests.back ().headers, "Authorization") == "Bearer mock-key");
  m->add (429, "{}");
  high::ResponseRequest req;
  req.model = "mock";
  req.input = std::string ("Test");
  req.store = false;
  req.extra["new_field"] = nullptr;
  const auto serialized = req.to_json ();
  assert (serialized.at ("store") == false && serialized.at ("new_field").is_null ());
  assert (!serialized.contains ("temperature"));
  try { (void) client.responses ().create (req); assert (false); }
  catch (const core::ApiError &error) { assert (error.status () == 429); }
  assert (m->requests.size () == 3);
  m->add (200, R"({"id":"resp","output":[{"type":"future","value":9}]})");
  auto response = client.responses ().create (req);
  assert (std::get<high::UnknownItem> (response.output.at (0)).raw.at ("value") == 9);
  m->fail_next = true;
  try { (void) client.responses ().create (req); assert (false); }
  catch (const low::HttpError &) {}
  assert (m->requests.size () == 5 && waits.size () == 1);
}

void spec_regressions ()
{
  const auto source = json::parse (R"({"model":"mock","store":false,"messages":[{"role":"user","content":[{"type":"image_url","image_url":{"url":"https://example.com/image","detail":"high"}},{"type":"input_audio","input_audio":{"data":"AA==","format":"wav"}}]}],"tools":[{"type":"function","function":{"name":"lookup","strict":null,"parameters":{"type":"object"}}}]})");
  auto request = high::ChatCompletionRequest::from_json (source);
  assert (request.store && !*request.store);
  auto encoded = request.to_json ();
  assert (encoded["store"] == false);
  assert (encoded["tools"][0]["function"]["name"] == "lookup");
  assert (encoded["tools"][0]["function"]["strict"].is_null ());
  assert (encoded["messages"][0]["content"] == source["messages"][0]["content"]);
  high::FunctionTool function;
  function.name = "lookup";
  request.tools = { function };
  assert (request.to_json ()["tools"][0]["function"]["name"] == "lookup");
  json response_tool;
  high::to_json (response_tool, function);
  assert (response_tool["strict"] == false && response_tool["name"] == "lookup");
  auto nullable_tool = json::parse (R"({"type":"function","name":"f","description":null,"parameters":null,"strict":null,"async":true})");
  auto parsed = high::FunctionTool::from_json (nullable_tool);
  high::to_json (response_tool, parsed);
  assert (response_tool == nullable_tool);
  high::EmbeddingRequest embedding;
  embedding.model = "mock";
  embedding.input = std::vector<std::string>{};
  try { embedding.validate (); assert (false); } catch (const core::Error &) {}
  embedding.input = std::vector<std::vector<int>>{{1}, {}};
  try { embedding.validate (); assert (false); } catch (const core::Error &) {}
  embedding.input = std::string ("hello");
  embedding.dimensions = 0;
  try { embedding.validate (); assert (false); } catch (const core::Error &) {}
  embedding.dimensions = 1;
  embedding.validate ();
}

void retrieval_and_pagination ()
{
  auto m = std::make_shared<Mock> ();
  m->add (200, "event: response.completed\ndata: {\"type\":\"response.completed\",\"sequence_number\":8,\"response\":{\"id\":\"r\",\"status\":\"completed\",\"output\":[]}}\n\n");
  m->add (200, R"({"id":"r","output":[]})");
  high::Client client ({}, m);
  stream::ResponseStreamRetrieveOptions options;
  options.include = { "reasoning.encrypted_content", "message.output_text.logprobs" };
  options.starting_after = 7;
  options.include_obfuscation = false;
  int count = 0;
  auto result = stream::stream_response_retrieve (client, "r/a", [&] (const auto &event) {
    ++count;
    assert (event.sequence_number == 8 && event.type == "response.completed");
    assert (event.response && event.response->status == high::ResponseStatus::completed);
  }, options);
  assert (count == 1 && !result.done && result.termination == stream::StreamTermination::eof);
  const auto &req = m->requests.at (0);
  assert (req.method == http::HttpMethod::get && req.path == "/responses/r%2Fa");
  assert (req.body.empty ());
  assert (core::append_query (req.path, req.query) == "/responses/r%2Fa?stream=true&include=reasoning.encrypted_content&include=message.output_text.logprobs&starting_after=7&include_obfuscation=false");
  assert (http::header_value (req.headers, "Accept") == "text/event-stream");
  (void) client.responses ().retrieve ("r", {{"include", "reasoning.encrypted_content"}});
  assert (m->requests.at (1).query.at (0).value == "reasoning.encrypted_content");
  try { stream::stream_response_retrieve (client, "", [] (const auto &) {}); assert (false); }
  catch (const std::invalid_argument &) {}
  int calls = 0;
  auto collected = high::collect_pages ([&] (const high::PageRequest &page) {
    assert (page.limit == 17);
    core::Page<int> result;
    result.data = { ++calls };
    result.has_more = calls == 1;
    if (result.has_more) result.last_id = "cursor";
    if (calls == 2) assert (page.after == "cursor");
    return result;
  }, 17, 2);
  assert ((collected == std::vector<int>{1, 2}));
  try { (void) high::collect_pages ([&] (const auto &) { ++calls; return core::Page<int>{}; }, 17, 0); assert (false); }
  catch (const core::Error &) {}
  assert (calls == 2);
}

void streaming ()
{
  stream::SseParser parser;
  std::vector<stream::SseEvent> events;
  for (const char c : std::string (": ignored\r\nevent: test\r\ndata: one\r\ndata:two\r\nid: 7\r\nretry: 25\r\n\r\ndata: tail"))
    for (auto event : parser.feed (std::string_view (&c, 1)))
      events.push_back (std::move (event));
  assert (events.size () == 1 && events[0].event == "test" && events[0].data == "one\ntwo");
  assert (events[0].id == "7" && events[0].retry == 25);
  assert (parser.finish ()->data == "tail");
  try { stream::SseParser limited ({ 4, 20 }); (void) limited.feed ("data: 1234\n"); assert (false); }
  catch (const core::StreamError &) {}
  auto m = std::make_shared<Mock> ();
  m->add (200, "data: {\"choices\":[{\"delta\":{\"content\":\"hi\"}}]}\n\ndata: [DONE]\n\n");
  m->add (200, "event: broken\ndata: {\n\n");
  m->add (200, "data: {\"choices\":[]}\n\n");
  m->add (200, "data: {\"choices\":[]}\n\ndata: [DONE]\n\n");
  m->add (200, "data: [DONE]\n\n");
  m->add (200, "data: {\"choices\":[]}");
  m->add (200, "data: [DONE]");
  high::Client client ({}, m);
  high::ChatCompletionRequest request;
  request.model = "mock";
  request.messages.emplace_back ().content = std::string ("Hi");
  const auto summary = stream::stream_chat (client, request, [] (const auto &event) {
    assert (event.delta == "hi");
  });
  assert (summary.events == 1 && summary.done);
  assert (summary.termination == stream::StreamTermination::done_marker);
  try { stream::stream_chat (client, request, [] (const auto &) {}); assert (false); }
  catch (const core::StreamError &error) { assert (std::string_view (error.what ()).find ("broken") != std::string_view::npos); }
  auto eof = stream::stream_chat (client, request, [] (const auto &) {});
  assert (!eof.done && eof.termination == stream::StreamTermination::eof);
  auto stopped = stream::stream_chat (client, request, [] (const auto &) { return false; });
  assert (!stopped.done && stopped.termination == stream::StreamTermination::handler_stop);
  stream::StreamOptions options;
  options.stop_on_done = false;
  auto continued = stream::stream_chat (client, request, [] (const auto &) {}, options);
  assert (continued.done && continued.termination == stream::StreamTermination::eof);
  auto tail = stream::stream_chat (client, request, [] (const auto &) { return false; });
  assert (!tail.done && tail.termination == stream::StreamTermination::handler_stop);
  auto tail_done = stream::stream_chat (client, request, [] (const auto &) {});
  assert (tail_done.done && tail_done.termination == stream::StreamTermination::done_marker);
}

#if OPENAIPP_HAS_DSL
void pipeline ()
{
  namespace flow = openapipp::dsl;
  auto m = std::make_shared<Mock> ();
  m->add (200, R"({"id":"r1","output":[{"type":"function_call","name":"lookup","call_id":"c1"}]})");
  m->add (200, R"({"id":"r2","output":[{"type":"message","content":[{"type":"output_text","text":"done"}]}]})");
  high::Client client ({}, m);
  assert ((flow::request () | flow::validate ()).is_err ());
  auto spec = flow::request () | flow::model ("mock") | flow::input ("Hello");
  auto result = spec | flow::agentic (client, [] (const high::FunctionCall &call) {
    assert (call.name == "lookup");
    return json ("result");
  }) | flow::output_text ();
  assert (result.is_ok () && result.unwrap () == "done");
  assert (m->requests.size () == 2);
  const auto body = core::json_parse (std::get<std::string> (m->requests.back ().body.value));
  assert (body.at ("previous_response_id") == "r1" && body.at ("input").at (0).at ("call_id") == "c1");
}
#endif
} // namespace

int main ()
{
  core_checks ();
  requests_and_retries ();
  spec_regressions ();
  retrieval_and_pagination ();
  streaming ();
#if OPENAIPP_HAS_DSL
  pipeline ();
#endif
}
