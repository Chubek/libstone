#include <OpenAIpp/High/Client.hpp>

#include <cassert>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace
{
using namespace openapipp;

struct Mock : http::Transport
{
  std::vector<http::HttpRequest> requests;
  std::vector<http::HttpResponse> scripted;

  http::HttpResponse
  send (const http::HttpRequest &request,
        const core::CancellationToken &) override
  {
    requests.push_back (request);
    return scripted.at (requests.size () - 1);
  }

  void
  add (std::string body, int status = 200, std::string request_id = {})
  {
    http::HttpResponse response;
    response.status = status;
    response.body = std::move (body);
    response.request_id = std::move (request_id);
    scripted.push_back (std::move (response));
  }
};

const high::ConversationItemOptions includes{
    { "reasoning.encrypted_content", "synthetic field/&=?" }
};
constexpr auto include_query = "include=reasoning.encrypted_content&include="
                               "synthetic%20field%2F%26%3D%3F";

void
create_items ()
{
  auto mock = std::make_shared<Mock> ();
  mock->add (R"({"object":"list","data":[],"has_more":false})");
  mock->add (R"({"object":"list","data":[],"has_more":false})");
  mock->add (R"({"error":{"message":"mock failure"}})", 400, "mock-request");
  const auto api = high::Client ({}, mock).conversations ();
  const high::InputItem item = high::ItemReference{ "item_1", {} };

  assert (api.items_create ("conv/1", { item }, includes).data.empty ());
  const auto &request = mock->requests.at (0);
  assert (request.method == http::HttpMethod::post);
  assert (request.path == "/conversations/conv%2F1/items");
  assert (core::append_query (request.path, request.query)
          == request.path + "?" + include_query);
  assert (request.body.content_type == "application/json");
  assert (core::json_parse (std::get<std::string> (request.body.value))
          == core::json_parse (
              R"({"items":[{"type":"item_reference","id":"item_1"}]})"));

  std::vector<high::InputItem> items (20, item);
  (void) api.items_create ("conv_1", items);
  const auto &max_request = mock->requests.at (1);
  assert (max_request.query.empty ());
  const auto max_body
      = core::json_parse (std::get<std::string> (max_request.body.value));
  assert (max_body.at ("items").size () == 20);
  items.push_back (item);
  try
    {
      (void) api.items_create ("conv_1", items);
      assert (false);
    }
  catch (const core::Error &error)
    {
      assert (error.code () == core::ErrorCode::invalid_argument);
    }
  assert (mock->requests.size () == 2);

  try
    {
      (void) api.items_create ("conv_1", { item }, includes);
      assert (false);
    }
  catch (const low::HttpError &error)
    {
      assert (error.http_status == 400);
      assert (error.request_id () == "mock-request");
      assert (error.response_body
              == R"({"error":{"message":"mock failure"}})");
    }
}

void
list_and_retrieve_items ()
{
  auto mock = std::make_shared<Mock> ();
  mock->add (
      R"({"object":"list","data":[{"type":"item_reference","id":"item/1"}],)"
      R"("has_more":true,"first_id":"item/1","last_id":"item/1"})");
  mock->add (R"({"object":"list","data":[],"has_more":false})");
  mock->add (R"({"type":"item_reference","id":"item/1"})");
  mock->add (R"({"type":"item_reference","id":"item/1"})");
  const auto api = high::Client ({}, mock).conversations ();

  const auto page = api.items_list ("conv/1", {});
  assert (mock->requests.at (0).query.empty ());
  assert (page.has_more && page.first_id == "item/1"
          && page.last_id == "item/1");
  assert (std::get<high::ItemReference> (page.data.at (0)).id == "item/1");
  high::PageRequest next;
  next.after = page.last_id;
  next.before = "unused";
  next.limit = 9;
  next.order = "asc";
  assert (!api.items_list ("conv/1", next, includes).has_more);
  const auto &list = mock->requests.at (1);
  assert (list.method == http::HttpMethod::get && list.body.empty ());
  const auto list_prefix
      = "/conversations/conv%2F1/items?after=item%2F1&limit=9&order=asc&";
  assert (core::append_query (list.path, list.query)
          == std::string (list_prefix) + include_query);

  const auto item = api.items_retrieve ("conv/1", "item/1", includes);
  assert (std::get<high::ItemReference> (item).id == "item/1");
  const auto &retrieve = mock->requests.at (2);
  assert (retrieve.method == http::HttpMethod::get && retrieve.body.empty ());
  assert (core::append_query (retrieve.path, retrieve.query)
          == std::string ("/conversations/conv%2F1/items/item%2F1?")
                 + include_query);
  (void) api.items_retrieve ("conv/1", "item/1");
  assert (mock->requests.at (3).query.empty ());
}

void
delete_item ()
{
  auto mock = std::make_shared<Mock> ();
  const std::string body
      = R"({"object":"conversation","id":"conv/1","created_at":123,)"
        R"("metadata":{"label":"synthetic"}})";
  mock->add (body);
  mock->add (body);
  const auto api = high::Client ({}, mock).conversations ();

  const high::Conversation conversation
      = api.items_delete ("conv/1", "item/1");
  const auto &request = mock->requests.at (0);
  assert (request.method == http::HttpMethod::del && request.body.empty ());
  assert (request.path == "/conversations/conv%2F1/items/item%2F1");
  assert (conversation.id.value () == "conv/1");
  assert (conversation.object == "conversation");
  assert (conversation.created_at == 123);
  assert (conversation.metadata.at ("label") == "synthetic");
  assert (conversation.raw == core::json_parse (body));

  const high::DeletedObject legacy = api.items_del ("conv/1", "item/1");
  assert (legacy.id == "conv/1" && !legacy.deleted);
  assert (legacy.raw == conversation.raw);
}
} // namespace

int
main ()
{
  create_items ();
  list_and_retrieve_items ();
  delete_item ();
}
