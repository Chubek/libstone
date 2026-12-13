/// @file OpenAIpp/High/Chat.hpp
/// @brief Typed Chat Completions requests, responses and chunks.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/High/Responses.hpp>
#include <OpenAIpp/Types.hpp>

namespace openapipp::high
{
/// @brief Chat message roles.
enum class ChatRole
{
  system,
  developer,
  user,
  assistant,
  tool,
  function,
  unknown
};

inline std::string_view
to_string (ChatRole role)
{
  switch (role)
    {
    case ChatRole::system:
      return "system";
    case ChatRole::developer:
      return "developer";
    case ChatRole::user:
      return "user";
    case ChatRole::assistant:
      return "assistant";
    case ChatRole::tool:
      return "tool";
    case ChatRole::function:
      return "function";
    case ChatRole::unknown:
      return "unknown";
    }
  return "unknown";
}

inline ChatRole
chat_role_from_string (std::string_view value)
{
  if (value == "system")
    return ChatRole::system;
  if (value == "developer")
    return ChatRole::developer;
  if (value == "user")
    return ChatRole::user;
  if (value == "assistant")
    return ChatRole::assistant;
  if (value == "tool")
    return ChatRole::tool;
  if (value == "function")
    return ChatRole::function;
  return ChatRole::unknown;
}

/// @brief A typed or multimodal chat content part.
struct ChatContentPart
{
  std::string type;
  std::string text;
  std::string image_url;
  core::json raw;

  static ChatContentPart
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ChatContentPart part;
      part.type = source.value ("type", "");
      part.text = source.value ("text", "");
      if (source.contains ("image_url"))
        {
          const auto &image = source.at ("image_url");
          part.image_url
              = image.is_string () ? image.get<std::string> ()
                                   : image.value ("url", "");
        }
      part.raw = source;
      return part;
    });
  }
};

inline void
to_json (core::json &target, const ChatContentPart &part)
{
  target = part.raw.is_object () ? part.raw : core::json::object ();
  target["type"] = part.type;
  if (!part.text.empty () || target.contains ("text"))
    target["text"] = part.text;
  if (!part.image_url.empty ())
    {
      if (!target.contains ("image_url") || !target["image_url"].is_object ())
        target["image_url"] = core::json::object ();
      target["image_url"]["url"] = part.image_url;
    }
}

inline void
from_json (const core::json &source, ChatContentPart &part)
{
  part = ChatContentPart::from_json (source);
}

struct ChatFunction
{
  std::string name;
  std::string arguments;
};

struct ToolCall
{
  std::string id;
  std::string type = "function";
  ChatFunction function;
  core::json raw;

  static ToolCall
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ToolCall call;
      call.id = source.value ("id", "");
      call.type = source.value ("type", "function");
      if (source.contains ("function"))
        {
          const auto &function = source.at ("function");
          call.function.name = function.value ("name", "");
          call.function.arguments = function.value ("arguments", "{}");
        }
      call.raw = source;
      return call;
    });
  }
};

inline void
to_json (core::json &target, const ToolCall &call)
{
  target = call.raw.is_object () ? call.raw : core::json::object ();
  target["id"] = call.id;
  target["type"] = call.type;
  if (call.type == "function")
    {
      if (!target.contains ("function") || !target["function"].is_object ())
        target["function"] = core::json::object ();
      target["function"]["name"] = call.function.name;
      target["function"]["arguments"] = call.function.arguments;
    }
}

/// @brief A chat message. A monostate content means JSON null.
struct ChatMessage
{
  ChatRole role = ChatRole::user;
  std::variant<std::monostate, std::string, std::vector<ChatContentPart>>
      content;
  std::optional<std::string> name;
  std::optional<std::string> tool_call_id;
  std::vector<ToolCall> tool_calls;
  core::json raw;

  static ChatMessage
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ChatMessage message;
      message.role = chat_role_from_string (source.value ("role", "user"));
      const auto content = source.find ("content");
      if (content == source.end () || content->is_null ())
        message.content = std::monostate{};
      else if (content->is_string ())
        message.content = content->get<std::string> ();
      else if (content->is_array ())
        {
          std::vector<ChatContentPart> parts;
          for (const auto &item : *content)
            parts.push_back (ChatContentPart::from_json (item));
          message.content = std::move (parts);
        }
      if (source.contains ("name") && source.at ("name").is_string ())
        message.name = source.at ("name").get<std::string> ();
      if (source.contains ("tool_call_id")
          && source.at ("tool_call_id").is_string ())
        message.tool_call_id = source.at ("tool_call_id").get<std::string> ();
      if (source.contains ("tool_calls"))
        for (const auto &item : source.at ("tool_calls"))
          message.tool_calls.push_back (ToolCall::from_json (item));
      message.raw = source;
      return message;
    });
  }
};

inline void
to_json (core::json &target, const ChatMessage &message)
{
  target = message.raw.is_object () ? message.raw : core::json::object ();
  if (message.role != ChatRole::unknown || !target.contains ("role"))
    target["role"] = std::string (to_string (message.role));
  if (std::holds_alternative<std::monostate> (message.content))
    target["content"] = nullptr;
  else if (std::holds_alternative<std::string> (message.content))
    target["content"] = std::get<std::string> (message.content);
  else
    {
      target["content"] = core::json::array ();
      for (const auto &part : std::get<std::vector<ChatContentPart>> (
               message.content))
        {
          core::json encoded;
          to_json (encoded, part);
          target["content"].push_back (std::move (encoded));
        }
    }
  if (message.name)
    target["name"] = *message.name;
  if (message.tool_call_id)
    target["tool_call_id"] = *message.tool_call_id;
  if (!message.tool_calls.empty ())
    {
      target["tool_calls"] = core::json::array ();
      for (const auto &call : message.tool_calls)
        target["tool_calls"].push_back (core::json (call));
    }
}

inline void
from_json (const core::json &source, ChatMessage &message)
{
  message = ChatMessage::from_json (source);
}

using StopSequence = std::variant<std::monostate, std::string, std::vector<std::string>>;

struct ChatCompletionRequest
{
  std::string model;
  std::vector<ChatMessage> messages;
  std::optional<double> temperature;
  std::optional<double> top_p;
  std::optional<int> n;
  std::optional<int> max_completion_tokens;
  std::optional<int> max_tokens;
  std::optional<bool> stream;
  std::optional<bool> store;
  StopSequence stop;
  std::vector<Tool> tools;
  std::optional<core::json> tool_choice;
  std::optional<core::json> response_format;
  std::optional<core::json> stream_options;
  std::optional<int> seed;
  std::optional<std::string> user;
  core::Metadata metadata;
  core::json extra = core::json::object ();

  void
  validate () const
  {
    if (model.empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "chat request requires a model");
    if (messages.empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "chat request requires at least one message");
    if (temperature && (*temperature < 0.0 || *temperature > 2.0))
      throw core::Error (core::ErrorCode::invalid_argument,
                         "temperature must be in [0, 2]");
    if (top_p && (*top_p < 0.0 || *top_p > 1.0))
      throw core::Error (core::ErrorCode::invalid_argument,
                         "top_p must be in [0, 1]");
  }

  [[nodiscard]] core::json
  to_json () const
  {
    if (model.empty ())
      throw core::JsonError ("chat request requires a model");
    core::json body = core::json::object ();
    body["model"] = model;
    body["messages"] = core::json::array ();
    for (const auto &message : messages)
      body["messages"].push_back (core::json (message));
    if (temperature)
      body["temperature"] = *temperature;
    if (top_p)
      body["top_p"] = *top_p;
    if (n)
      body["n"] = *n;
    if (max_completion_tokens)
      body["max_completion_tokens"] = *max_completion_tokens;
    if (max_tokens)
      body["max_tokens"] = *max_tokens;
    if (stream)
      body["stream"] = *stream;
    if (store)
      body["store"] = *store;
    if (std::holds_alternative<std::string> (stop))
      body["stop"] = std::get<std::string> (stop);
    else if (std::holds_alternative<std::vector<std::string>> (stop))
      body["stop"] = std::get<std::vector<std::string>> (stop);
    if (!tools.empty ())
      {
        body["tools"] = core::json::array ();
        for (const auto &tool : tools)
          {
            core::json encoded;
            if (const auto *function = std::get_if<FunctionTool> (&tool))
              {
                core::json definition = function->raw.is_object ()
                                            ? function->raw : core::json::object ();
                definition.erase ("type");
                definition["name"] = function->name;
                if (!function->description.empty ())
                  definition["description"] = function->description;
                definition["parameters"] = function->parameters;
                if (function->strict || (definition.contains ("strict")
                                         && !definition["strict"].is_null ()))
                  definition["strict"] = function->strict;
                encoded = { { "type", "function" }, { "function", definition } };
              }
            else
              high::to_json (encoded, tool);
            body["tools"].push_back (std::move (encoded));
          }
      }
    if (tool_choice)
      body["tool_choice"] = *tool_choice;
    if (response_format)
      body["response_format"] = *response_format;
    if (stream_options)
      body["stream_options"] = *stream_options;
    if (seed)
      body["seed"] = *seed;
    if (user)
      body["user"] = *user;
    if (!metadata.empty ())
      body["metadata"] = metadata;
    for (const auto &item : extra.items ())
      body[item.key ()] = item.value ();
    return body;
  }

  static ChatCompletionRequest
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ChatCompletionRequest request;
      request.model = source.value ("model", "");
      if (source.contains ("messages"))
        for (const auto &item : source.at ("messages"))
          request.messages.push_back (ChatMessage::from_json (item));
      if (source.contains ("temperature"))
        request.temperature = source.at ("temperature").get<double> ();
      if (source.contains ("top_p"))
        request.top_p = source.at ("top_p").get<double> ();
      if (source.contains ("n"))
        request.n = source.at ("n").get<int> ();
      if (source.contains ("max_completion_tokens"))
        request.max_completion_tokens
            = source.at ("max_completion_tokens").get<int> ();
      if (source.contains ("max_tokens"))
        request.max_tokens = source.at ("max_tokens").get<int> ();
      if (source.contains ("stream") && !source.at ("stream").is_null ())
        request.stream = source.at ("stream").get<bool> ();
      if (source.contains ("store") && !source.at ("store").is_null ())
        request.store = source.at ("store").get<bool> ();
      if (source.contains ("stop"))
        {
          if (source.at ("stop").is_string ())
            request.stop = source.at ("stop").get<std::string> ();
          else if (source.at ("stop").is_array ())
            request.stop
                = source.at ("stop").get<std::vector<std::string>> ();
        }
      if (source.contains ("tools"))
        for (const auto &item : source.at ("tools"))
          {
            Tool tool;
            if (item.is_object () && item.value ("type", "") == "function"
                && item.contains ("function") && item.at ("function").is_object ())
              tool = FunctionTool::from_json (item.at ("function"));
            else
              high::from_json (item, tool);
            request.tools.push_back (std::move (tool));
          }
      if (source.contains ("tool_choice"))
        request.tool_choice = source.at ("tool_choice");
      if (source.contains ("response_format"))
        request.response_format = source.at ("response_format");
      if (source.contains ("stream_options"))
        request.stream_options = source.at ("stream_options");
      if (source.contains ("seed"))
        request.seed = source.at ("seed").get<int> ();
      if (source.contains ("user"))
        request.user = source.at ("user").get<std::string> ();
      if (source.contains ("metadata") && source.at ("metadata").is_object ())
        request.metadata = source.at ("metadata").get<core::Metadata> ();
      request.extra = source;
      for (const char *key :
           { "model", "messages", "temperature", "top_p", "n",
             "max_completion_tokens", "max_tokens", "stream", "store", "stop", "tools",
             "tool_choice", "response_format", "stream_options", "seed",
             "user", "metadata" })
        request.extra.erase (key);
      return request;
    });
  }
};

inline void
to_json (core::json &target, const ChatCompletionRequest &request)
{
  target = request.to_json ();
}

inline void
from_json (const core::json &source, ChatCompletionRequest &request)
{
  request = ChatCompletionRequest::from_json (source);
}

struct ChatChoice
{
  int index = 0;
  ChatMessage message;
  std::optional<std::string> finish_reason;
  core::json raw;

  static ChatChoice
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ChatChoice choice;
      choice.index = source.value ("index", 0);
      if (source.contains ("message"))
        choice.message = ChatMessage::from_json (source.at ("message"));
      if (source.contains ("finish_reason")
          && source.at ("finish_reason").is_string ())
        choice.finish_reason
            = source.at ("finish_reason").get<std::string> ();
      choice.raw = source;
      return choice;
    });
  }
};

struct ChatCompletion
{
  std::string id;
  std::string object;
  std::int64_t created = 0;
  std::string model;
  std::vector<ChatChoice> choices;
  std::optional<Usage> usage;
  std::optional<std::string> system_fingerprint;
  core::json raw;

  static ChatCompletion
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ChatCompletion completion;
      completion.id = source.value ("id", "");
      completion.object = source.value ("object", "chat.completion");
      completion.created = source.value ("created", std::int64_t{ 0 });
      completion.model = source.value ("model", "");
      if (source.contains ("choices"))
        for (const auto &item : source.at ("choices"))
          completion.choices.push_back (ChatChoice::from_json (item));
      if (source.contains ("usage") && source.at ("usage").is_object ())
        completion.usage = Usage::from_json (source.at ("usage"));
      if (source.contains ("system_fingerprint")
          && source.at ("system_fingerprint").is_string ())
        completion.system_fingerprint
            = source.at ("system_fingerprint").get<std::string> ();
      completion.raw = source;
      return completion;
    });
  }
};

inline void
to_json (core::json &target, const ChatCompletion &completion)
{
  target = { { "id", completion.id },
             { "object", completion.object },
             { "created", completion.created },
             { "model", completion.model } };
  target["choices"] = core::json::array ();
  for (const auto &choice : completion.choices)
    {
      core::json encoded = choice.raw;
      if (encoded.is_null ())
        encoded = core::json::object ();
      encoded["index"] = choice.index;
      encoded["message"] = core::json (choice.message);
      if (choice.finish_reason)
        encoded["finish_reason"] = *choice.finish_reason;
      target["choices"].push_back (std::move (encoded));
    }
  if (completion.usage)
    target["usage"] = *completion.usage;
}

inline void
from_json (const core::json &source, ChatCompletion &completion)
{
  completion = ChatCompletion::from_json (source);
}

struct ChunkChoice
{
  int index = 0;
  ChatMessage delta;
  std::optional<std::string> finish_reason;
  core::json raw;

  static ChunkChoice
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ChunkChoice choice;
      choice.index = source.value ("index", 0);
      if (source.contains ("delta"))
        choice.delta = ChatMessage::from_json (source.at ("delta"));
      if (source.contains ("finish_reason")
          && source.at ("finish_reason").is_string ())
        choice.finish_reason
            = source.at ("finish_reason").get<std::string> ();
      choice.raw = source;
      return choice;
    });
  }
};

struct ChatCompletionChunk
{
  std::string id;
  std::string object;
  std::int64_t created = 0;
  std::string model;
  std::vector<ChunkChoice> choices;
  std::optional<Usage> usage;
  core::json raw;

  static ChatCompletionChunk
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ChatCompletionChunk chunk;
      chunk.id = source.value ("id", "");
      chunk.object = source.value ("object", "chat.completion.chunk");
      chunk.created = source.value ("created", std::int64_t{ 0 });
      chunk.model = source.value ("model", "");
      if (source.contains ("choices"))
        for (const auto &item : source.at ("choices"))
          chunk.choices.push_back (ChunkChoice::from_json (item));
      if (source.contains ("usage") && source.at ("usage").is_object ())
        chunk.usage = Usage::from_json (source.at ("usage"));
      chunk.raw = source;
      return chunk;
    });
  }
};

inline void
to_json (core::json &target, const ChatCompletionChunk &chunk)
{
  target = { { "id", chunk.id },
             { "object", chunk.object },
             { "created", chunk.created },
             { "model", chunk.model } };
  target["choices"] = core::json::array ();
  for (const auto &choice : chunk.choices)
    {
      core::json encoded;
      encoded["index"] = choice.index;
      encoded["delta"] = core::json (choice.delta);
      if (choice.finish_reason)
        encoded["finish_reason"] = *choice.finish_reason;
      target["choices"].push_back (std::move (encoded));
    }
  if (chunk.usage)
    target["usage"] = *chunk.usage;
}

inline void
from_json (const core::json &source, ChatCompletionChunk &chunk)
{
  chunk = ChatCompletionChunk::from_json (source);
}

/// @brief A decoded Chat Completions stream event.
struct ChatStreamEvent
{
  std::string type;
  core::json raw;
  std::optional<ChatCompletionChunk> chunk;
  std::optional<std::string> delta;
  std::string event_name; ///< Name from the SSE envelope, if supplied.
};

inline ChatStreamEvent
decode_chat_stream_event (const core::json &data,
                          std::string_view event_name = {})
{
  return detail::decode ([&] {
    if (!data.is_object ())
      throw core::JsonError ("chat stream event must be an object");
    ChatStreamEvent event;
    event.type = data.value ("type", std::string (event_name));
    event.raw = data;
    if (data.contains ("choices"))
      {
        event.chunk = ChatCompletionChunk::from_json (data);
        if (!event.chunk->choices.empty ())
          {
            const auto &delta = event.chunk->choices.front ().delta;
            if (std::holds_alternative<std::string> (delta.content))
              event.delta = std::get<std::string> (delta.content);
          }
      }
    if (data.contains ("delta") && data.at ("delta").is_string ())
      event.delta = data.at ("delta").get<std::string> ();
    return event;
  });
}
} // namespace openapipp::high
