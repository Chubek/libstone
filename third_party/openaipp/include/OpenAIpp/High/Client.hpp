/// @file OpenAIpp/High/Client.hpp
/// @brief Typed client methods over the raw endpoint layer.
#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include <OpenAIpp/High/Batches.hpp>
#include <OpenAIpp/High/Chat.hpp>
#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/High/Conversations.hpp>
#include <OpenAIpp/High/Embeddings.hpp>
#include <OpenAIpp/High/Files.hpp>
#include <OpenAIpp/High/Models.hpp>
#include <OpenAIpp/High/Responses.hpp>
#include <OpenAIpp/High/VectorStores.hpp>
#include <OpenAIpp/Low/Low.hpp>

namespace openapipp::high
{
namespace detail
{
inline core::json
parse_body (const std::string &body)
{
  return core::json_parse (body);
}

template <class T>
T
parse_body_as (const std::string &body)
{
  return T::from_json (parse_body (body));
}

template <class T>
core::Page<T>
parse_page (const std::string &body)
{
  return core::page_from_json<T> (parse_body (body));
}
} // namespace detail

/// @brief Legacy 0.1 wrapper around a JSON response body.
struct ResponseText
{
  std::string json;
};

/// @brief Typed Models API.
class ModelsApi
{
public:
  explicit ModelsApi (std::shared_ptr<low::HttpClient> client)
      : client_ (std::move (client))
  {
  }

  ModelPage
  list (core::QueryParams query = {}) const
  {
    return detail::parse_page<Model> (
        low::models_list (*client_, std::move (query)));
  }

  Model
  retrieve (std::string_view model) const
  {
    return detail::parse_body_as<Model> (
        low::models_retrieve (*client_, model));
  }

  DeletedObject
  del (std::string_view model) const
  {
    return DeletedObject::from_json (
        detail::parse_body (low::models_delete (*client_, model)));
  }

private:
  std::shared_ptr<low::HttpClient> client_;
};

/// @brief Typed Responses API.
class ResponsesApi
{
public:
  explicit ResponsesApi (std::shared_ptr<low::HttpClient> client)
      : client_ (std::move (client))
  {
  }

  Response
  create (const ResponseRequest &request) const
  {
    request.validate ();
    return detail::parse_body_as<Response> (low::responses_create (
        *client_, core::json_dump (request.to_json ())));
  }

  Response
  retrieve (std::string_view response_id, core::QueryParams query = {}) const
  {
    return detail::parse_body_as<Response> (
        low::responses_retrieve (*client_, response_id, std::move (query)));
  }

  DeletedObject
  del (std::string_view response_id) const
  {
    return DeletedObject::from_json (
        detail::parse_body (low::responses_delete (*client_, response_id)));
  }

  Response
  cancel (std::string_view response_id) const
  {
    return detail::parse_body_as<Response> (
        low::responses_cancel (*client_, response_id));
  }

  InputItemPage
  input_items (std::string_view response_id,
               const PageRequest &page = {}) const
  {
    return InputItemPage::from_json (
        detail::parse_body (low::responses_input_items_list (
            *client_, response_id, page.to_query ())));
  }

private:
  std::shared_ptr<low::HttpClient> client_;
};

/// @brief Typed Chat Completions API.
class ChatApi
{
public:
  explicit ChatApi (std::shared_ptr<low::HttpClient> client)
      : client_ (std::move (client))
  {
  }

  ChatCompletion
  create (const ChatCompletionRequest &request) const
  {
    request.validate ();
    return detail::parse_body_as<ChatCompletion> (
        low::chat_completions_create (
            *client_, core::json_dump (request.to_json ())));
  }

  ChatCompletion
  retrieve (std::string_view completion_id) const
  {
    return detail::parse_body_as<ChatCompletion> (
        low::chat_completions_retrieve (*client_, completion_id));
  }

  ChatCompletion
  update (std::string_view completion_id, const core::json &body) const
  {
    return detail::parse_body_as<ChatCompletion> (
        low::chat_completions_update (*client_, completion_id,
                                      core::json_dump (body)));
  }

  DeletedObject
  del (std::string_view completion_id) const
  {
    return DeletedObject::from_json (detail::parse_body (
        low::chat_completions_delete (*client_, completion_id)));
  }

  core::Page<ChatCompletion>
  list (const PageRequest &page = {}) const
  {
    return detail::parse_page<ChatCompletion> (
        low::chat_completions_list (*client_, page.to_query ()));
  }

  core::Page<ChatMessage>
  messages (std::string_view completion_id,
            const PageRequest &page = {}) const
  {
    return detail::parse_page<ChatMessage> (low::chat_completions_messages (
        *client_, completion_id, page.to_query ()));
  }

private:
  std::shared_ptr<low::HttpClient> client_;
};

/// @brief Typed Embeddings API.
class EmbeddingsApi
{
public:
  explicit EmbeddingsApi (std::shared_ptr<low::HttpClient> client)
      : client_ (std::move (client))
  {
  }

  EmbeddingResponse
  create (const EmbeddingRequest &request) const
  {
    request.validate ();
    return detail::parse_body_as<EmbeddingResponse> (
        low::embeddings_create (*client_,
                                core::json_dump (request.to_json ())));
  }

private:
  std::shared_ptr<low::HttpClient> client_;
};

/// @brief Typed Files API.
class FilesApi
{
public:
  explicit FilesApi (std::shared_ptr<low::HttpClient> client)
      : client_ (std::move (client))
  {
  }

  FilePage
  list (core::QueryParams query = {}) const
  {
    return detail::parse_page<FileObject> (
        low::files_list (*client_, std::move (query)));
  }

  FileObject
  upload (const FileUpload &upload) const
  {
    http::MultipartForm form;
    form.fields.push_back (
        { "purpose", std::string (to_string (upload.purpose)) });
    for (const auto &field : upload.extra_fields)
      form.fields.push_back ({ field.first, field.second });
    form.files.push_back ({ "file", upload.filename, upload.content,
                            upload.content_type });
    return detail::parse_body_as<FileObject> (
        low::files_upload (*client_, std::move (form)));
  }

  FileObject
  retrieve (std::string_view file_id) const
  {
    return detail::parse_body_as<FileObject> (
        low::files_retrieve (*client_, file_id));
  }

  std::string
  content (std::string_view file_id) const
  {
    return low::files_content (*client_, file_id);
  }

  DeletedObject
  del (std::string_view file_id) const
  {
    return DeletedObject::from_json (
        detail::parse_body (low::files_delete (*client_, file_id)));
  }

private:
  std::shared_ptr<low::HttpClient> client_;
};

/// @brief Typed Vector Stores API.
class VectorStoresApi
{
public:
  explicit VectorStoresApi (std::shared_ptr<low::HttpClient> client)
      : client_ (std::move (client))
  {
  }

  VectorStorePage
  list (const PageRequest &page = {}) const
  {
    return detail::parse_page<VectorStore> (
        low::vector_stores_list (*client_, page.to_query ()));
  }

  VectorStore
  create (const VectorStoreCreateRequest &request) const
  {
    return detail::parse_body_as<VectorStore> (low::vector_stores_create (
        *client_, core::json_dump (request.to_json ())));
  }

  VectorStore
  retrieve (std::string_view vector_store_id) const
  {
    return detail::parse_body_as<VectorStore> (
        low::vector_stores_retrieve (*client_, vector_store_id));
  }

  VectorStore
  modify (std::string_view vector_store_id, const core::json &body) const
  {
    return detail::parse_body_as<VectorStore> (low::vector_stores_modify (
        *client_, vector_store_id, core::json_dump (body)));
  }

  DeletedObject
  del (std::string_view vector_store_id) const
  {
    return DeletedObject::from_json (detail::parse_body (
        low::vector_stores_delete (*client_, vector_store_id)));
  }

  VectorStoreSearchResponse
  search (std::string_view vector_store_id,
          const VectorStoreSearchRequest &request) const
  {
    return VectorStoreSearchResponse::from_json (detail::parse_body (
        low::vector_stores_search (*client_, vector_store_id,
                                   core::json_dump (request.to_json ()))));
  }

  VectorStoreFilePage
  files_list (std::string_view vector_store_id,
              const PageRequest &page = {}) const
  {
    return detail::parse_page<VectorStoreFile> (
        low::vector_store_files_list (*client_, vector_store_id,
                                      page.to_query ()));
  }

  VectorStoreFile
  files_create (std::string_view vector_store_id,
                const core::json &body) const
  {
    return detail::parse_body_as<VectorStoreFile> (
        low::vector_store_files_create (*client_, vector_store_id,
                                        core::json_dump (body)));
  }

  VectorStoreFile
  files_retrieve (std::string_view vector_store_id,
                  std::string_view file_id) const
  {
    return detail::parse_body_as<VectorStoreFile> (
        low::vector_store_files_retrieve (*client_, vector_store_id, file_id));
  }

  VectorStoreFile
  files_update (std::string_view vector_store_id, std::string_view file_id,
                const core::json &body) const
  {
    return detail::parse_body_as<VectorStoreFile> (
        low::vector_store_files_update (*client_, vector_store_id, file_id,
                                        core::json_dump (body)));
  }

  DeletedObject
  files_del (std::string_view vector_store_id,
             std::string_view file_id) const
  {
    return DeletedObject::from_json (detail::parse_body (
        low::vector_store_files_delete (*client_, vector_store_id, file_id)));
  }

  std::string
  files_content (std::string_view vector_store_id,
                 std::string_view file_id) const
  {
    return low::vector_store_files_content (*client_, vector_store_id,
                                            file_id);
  }

  VectorStoreFileBatch
  file_batches_create (std::string_view vector_store_id,
                       const core::json &body) const
  {
    return detail::parse_body_as<VectorStoreFileBatch> (
        low::vector_store_file_batches_create (*client_, vector_store_id,
                                               core::json_dump (body)));
  }

  VectorStoreFileBatch
  file_batches_retrieve (std::string_view vector_store_id,
                         std::string_view batch_id) const
  {
    return detail::parse_body_as<VectorStoreFileBatch> (
        low::vector_store_file_batches_retrieve (*client_, vector_store_id,
                                                 batch_id));
  }

  VectorStoreFileBatch
  file_batches_cancel (std::string_view vector_store_id,
                       std::string_view batch_id) const
  {
    return detail::parse_body_as<VectorStoreFileBatch> (
        low::vector_store_file_batches_cancel (*client_, vector_store_id,
                                               batch_id));
  }

  VectorStoreFilePage
  file_batches_files (std::string_view vector_store_id,
                      std::string_view batch_id,
                      const PageRequest &page = {}) const
  {
    return detail::parse_page<VectorStoreFile> (
        low::vector_store_file_batches_list_files (
            *client_, vector_store_id, batch_id, page.to_query ()));
  }

private:
  std::shared_ptr<low::HttpClient> client_;
};

/// @brief Typed Batch API.
class BatchesApi
{
public:
  explicit BatchesApi (std::shared_ptr<low::HttpClient> client)
      : client_ (std::move (client))
  {
  }

  BatchPage
  list (const PageRequest &page = {}) const
  {
    return detail::parse_page<Batch> (
        low::batches_list (*client_, page.to_query ()));
  }

  Batch
  create (const BatchCreateRequest &request) const
  {
    request.validate ();
    return detail::parse_body_as<Batch> (
        low::batches_create (*client_, core::json_dump (request.to_json ())));
  }

  Batch
  retrieve (std::string_view batch_id) const
  {
    return detail::parse_body_as<Batch> (
        low::batches_retrieve (*client_, batch_id));
  }

  Batch
  cancel (std::string_view batch_id) const
  {
    return detail::parse_body_as<Batch> (
        low::batches_cancel (*client_, batch_id));
  }

private:
  std::shared_ptr<low::HttpClient> client_;
};

/// @brief Typed Conversations API.
class ConversationsApi
{
public:
  explicit ConversationsApi (std::shared_ptr<low::HttpClient> client)
      : client_ (std::move (client))
  {
  }

  Conversation
  create (const ConversationCreateRequest &request) const
  {
    return detail::parse_body_as<Conversation> (
        low::conversations_create (*client_,
                                   core::json_dump (request.to_json ())));
  }

  Conversation
  retrieve (std::string_view conversation_id) const
  {
    return detail::parse_body_as<Conversation> (
        low::conversations_retrieve (*client_, conversation_id));
  }

  Conversation
  update (std::string_view conversation_id,
          const ConversationUpdateRequest &request) const
  {
    return detail::parse_body_as<Conversation> (
        low::conversations_update (*client_, conversation_id,
                                   core::json_dump (request.to_json ())));
  }

  DeletedObject
  del (std::string_view conversation_id) const
  {
    return DeletedObject::from_json (detail::parse_body (
        low::conversations_delete (*client_, conversation_id)));
  }

  ConversationItemPage
  items_create (std::string_view conversation_id,
                const std::vector<InputItem> &items,
                const ConversationItemOptions &options = {}) const
  {
    if (items.size () > 20)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "at most 20 conversation items may be created at once");
    core::json body = { { "items", core::json::array () } };
    for (const auto &item : items)
      {
        core::json encoded;
        to_json (encoded, item);
        body["items"].push_back (std::move (encoded));
      }
    return detail::parse_body_as<ConversationItemPage> (
        low::conversations_items_create (*client_, conversation_id,
                                         core::json_dump (body),
                                         options.to_query ()));
  }

  /// @brief List items using the after cursor, limit and order from page.
  /// The before cursor is not supported by this endpoint.
  ConversationItemPage
  items_list (std::string_view conversation_id,
              const PageRequest &page = {},
              const ConversationItemOptions &options = {}) const
  {
    auto pagination = page;
    pagination.before.reset ();
    return detail::parse_body_as<ConversationItemPage> (
        low::conversations_items_list (
            *client_, conversation_id, options.to_query (pagination.to_query ())));
  }

  InputItem
  items_retrieve (std::string_view conversation_id,
                  std::string_view item_id,
                  const ConversationItemOptions &options = {}) const
  {
    const auto body = low::conversations_items_retrieve (
        *client_, conversation_id, item_id, options.to_query ());
    InputItem item;
    high::from_json (detail::parse_body (body), item);
    return item;
  }

  /// @brief Delete an item and return the updated conversation.
  Conversation
  items_delete (std::string_view conversation_id, std::string_view item_id) const
  {
    return detail::parse_body_as<Conversation> (
        low::conversations_items_delete (*client_, conversation_id, item_id));
  }

  /// @brief Legacy decoder; use items_delete for the conversation resource.
  /// A conversation resource omits the deleted flag, which decodes as false.
  DeletedObject
  items_del (std::string_view conversation_id,
             std::string_view item_id) const
  {
    return DeletedObject::from_json (detail::parse_body (
        low::conversations_items_delete (*client_, conversation_id, item_id)));
  }

private:
  std::shared_ptr<low::HttpClient> client_;
};

/// @brief High-level typed client for the OpenAI API.
class Client
{
public:
  explicit Client (core::ClientConfig config,
                   std::shared_ptr<http::Transport> transport = {})
      : low_ (std::make_shared<low::HttpClient> (std::move (config),
                                                 std::move (transport)))
  {
  }

  static Client
  from_env ()
  {
    return Client (core::from_env ());
  }

  [[nodiscard]] const core::ClientConfig &
  config () const noexcept
  {
    return low_->config ();
  }

  [[nodiscard]] low::HttpClient &
  low () noexcept
  {
    return *low_;
  }

  [[nodiscard]] const low::HttpClient &
  low () const noexcept
  {
    return *low_;
  }

  [[nodiscard]] http::Client &
  http ()
  {
    return low_->http ();
  }

  [[nodiscard]] ModelsApi models () const { return ModelsApi (low_); }
  [[nodiscard]] ResponsesApi responses () const { return ResponsesApi (low_); }
  [[nodiscard]] ChatApi chat () const { return ChatApi (low_); }
  [[nodiscard]] EmbeddingsApi embeddings () const
  {
    return EmbeddingsApi (low_);
  }
  [[nodiscard]] FilesApi files () const { return FilesApi (low_); }
  [[nodiscard]] VectorStoresApi vector_stores () const
  {
    return VectorStoresApi (low_);
  }
  [[nodiscard]] BatchesApi batches () const { return BatchesApi (low_); }
  [[nodiscard]] ConversationsApi conversations () const
  {
    return ConversationsApi (low_);
  }

  core::json
  get_json (std::string_view path, core::QueryParams query = {})
  {
    return low_->http ().request_json (http::HttpMethod::get,
                                       std::string (path), {},
                                       std::move (query));
  }

  core::json
  post_json (std::string_view path, const core::json &body)
  {
    return low_->http ().request_json (http::HttpMethod::post,
                                       std::string (path),
                                       http::Body::json_body (body));
  }

  std::string
  get_text (std::string_view path, core::QueryParams query = {})
  {
    return low_->http ().request_text (http::HttpMethod::get,
                                       std::string (path), {},
                                       std::move (query));
  }

  std::string
  get_bytes (std::string_view path, core::QueryParams query = {})
  {
    http::Headers headers{ { "Accept", "application/octet-stream" } };
    return low_->http ().request_text (http::HttpMethod::get,
                                       std::string (path), {},
                                       std::move (query),
                                       std::move (headers));
  }

  std::string
  models_list_json ()
  {
    return low::models_list (*low_);
  }

  ResponseText
  responses_create_json (std::string body_json)
  {
    return { low::responses_create (*low_, std::move (body_json)) };
  }

  ResponseText
  chat_completions_create_json (std::string body_json)
  {
    return { low::chat_completions_create (*low_, std::move (body_json)) };
  }

  ResponseText
  embeddings_create_json (std::string body_json)
  {
    return { low::embeddings_create (*low_, std::move (body_json)) };
  }

  std::string
  files_list_json ()
  {
    return low::files_list (*low_);
  }

  std::string
  files_delete_json (std::string_view file_id)
  {
    return low::files_delete (*low_, file_id);
  }

private:
  std::shared_ptr<low::HttpClient> low_;
};
} // namespace openapipp::high
